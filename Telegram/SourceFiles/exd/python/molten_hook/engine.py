"""MoltenHook core hook engine.

Provides priority-ordered hook chains, per-hook re-entrancy guards, timing
telemetry, error isolation, and automatic circuit-breakers with pure Python
stdlib dependencies.
"""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
import threading
import time
from typing import Any, Callable, Dict, List, Optional, Tuple


ENGINE_VERSION: str = "1.0.0"
VALID_KINDS = ("before", "after", "replace", "around", "command")
DEFAULT_MAX_ERRORS = 5
DEFAULT_MAX_REENTRANCY = 8


class HookPriority(IntEnum):
    """Execution priority for MoltenHook callbacks (higher runs outermost)."""

    LOW = -100
    NORMAL = 0
    HIGH = 100
    MONITOR = 1000


@dataclass
class HookRecord:
    """Telemetry and state snapshot for a registered hook."""

    hook_id: str
    plugin_id: str
    target: str
    kind: str
    priority: int
    enabled: bool = True
    calls: int = 0
    errors: int = 0
    total_ns: int = 0
    tripped: bool = False

    def to_dict(self) -> Dict[str, Any]:
        return {
            "hook_id": self.hook_id,
            "plugin_id": self.plugin_id,
            "target": self.target,
            "kind": self.kind,
            "priority": int(self.priority),
            "enabled": bool(self.enabled),
            "calls": int(self.calls),
            "errors": int(self.errors),
            "total_ns": int(self.total_ns),
            "tripped": bool(self.tripped),
        }


class _DeliberateThrow(BaseException):
    """Internal sentinel separating explicit hook throws from unexpected errors."""

    def __init__(self, throwable: BaseException):
        super().__init__(str(throwable))
        self.throwable = throwable


class Chain:
    """Invocation context passed through priority-ordered MoltenHook chains."""

    def __init__(
        self,
        *,
        target: str,
        args: Tuple[Any, ...],
        kwargs: Dict[str, Any],
        this_object: Any = None,
        proceed_fn: Optional[Callable[..., Any]] = None,
    ) -> None:
        self.target: str = target
        self.args: Tuple[Any, ...] = tuple(args)
        self.kwargs: Dict[str, Any] = dict(kwargs)
        self.this_object: Any = this_object
        self.result: Any = None
        self.throwable: Optional[BaseException] = None
        self.short_circuited: bool = False
        self._proceed_fn = proceed_fn
        self._proceeded: bool = False
        self._downstream_ns: int = 0

    def proceed(self, *args: Any, **kwargs: Any) -> Any:
        """Invoke the next hook in the chain or the underlying original callable."""
        if self._proceed_fn is None:
            raise RuntimeError(f"MoltenHook chain for {self.target!r} has no downstream target")
        call_args = args if args else self.args
        if kwargs:
            call_kwargs = dict(self.kwargs)
            call_kwargs.update(kwargs)
        else:
            call_kwargs = dict(self.kwargs)
        self._proceeded = True
        started = time.perf_counter_ns()
        try:
            value = self._proceed_fn(*call_args, **call_kwargs)
            self.result = value
            self.throwable = None
            return value
        except BaseException as exc:
            self.result = None
            self.throwable = exc
            raise
        finally:
            self._downstream_ns += max(0, time.perf_counter_ns() - started)

    def set_result(self, val: Any) -> None:
        """Override the return value and mark the chain as short-circuited."""
        self.result = val
        self.throwable = None
        self.short_circuited = True

    def set_throwable(self, exc: BaseException) -> None:
        """Override the invocation outcome with an exception and short-circuit."""
        self.result = None
        self.throwable = exc
        self.short_circuited = True


class UnhookHandle:
    """Handle returned by HookEngine.register() for detaching a single hook."""

    def __init__(
        self,
        engine: "HookEngine",
        hook_id: str,
        target: str,
        plugin_id: str,
        kind: str,
        priority: int,
    ) -> None:
        self._engine = engine
        self.hook_id = hook_id
        self.target = target
        self.plugin_id = plugin_id
        self.kind = kind
        self.priority = int(priority)
        self._active = True

    @property
    def is_active(self) -> bool:
        return self._active and self._engine._is_registered(self.target, self.hook_id)

    def unhook(self) -> bool:
        if not self._active:
            return False
        self._active = False
        return self._engine._remove_hook(self.target, self.hook_id)

    def close(self) -> bool:
        return self.unhook()

    def __enter__(self) -> "UnhookHandle":
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        self.unhook()

    def __repr__(self) -> str:
        return (
            f"UnhookHandle(hook_id={self.hook_id!r}, target={self.target!r}, "
            f"plugin_id={self.plugin_id!r}, active={self.is_active})"
        )


class _HookEntry:
    __slots__ = (
        "record",
        "callback",
        "sequence",
        "consecutive_errors",
        "last_error",
    )

    def __init__(
        self,
        record: HookRecord,
        callback: Callable[..., Any],
        sequence: int,
    ) -> None:
        self.record = record
        self.callback = callback
        self.sequence = sequence
        self.consecutive_errors = 0
        self.last_error: Optional[str] = None


class HookEngine:
    """Thread-safe hook dispatcher with priority chains and circuit-breakers."""

    def __init__(
        self,
        *,
        max_errors: int = DEFAULT_MAX_ERRORS,
        max_reentrancy: int = DEFAULT_MAX_REENTRANCY,
    ) -> None:
        self.max_errors = max(1, int(max_errors))
        self.max_reentrancy = max(1, int(max_reentrancy))
        self._lock = threading.RLock()
        self._targets: Dict[str, List[_HookEntry]] = {}
        self._by_id: Dict[str, _HookEntry] = {}
        self._sequence = 0
        self._local = threading.local()

    def _active_hooks_set(self) -> set:
        active = getattr(self._local, "active_hooks", None)
        if active is None:
            active = set()
            self._local.active_hooks = active
        return active

    def _depth_map(self) -> Dict[str, int]:
        depths = getattr(self._local, "depths", None)
        if depths is None:
            depths = {}
            self._local.depths = depths
        return depths

    def register(
        self,
        target: str,
        callback: Callable[..., Any],
        *,
        kind: str = "around",
        priority: int = HookPriority.NORMAL,
        plugin_id: str = "unknown",
    ) -> UnhookHandle:
        """Register a hook callback for the given target."""
        if not callable(callback):
            raise TypeError("Hook callback must be callable")
        norm_kind = str(kind or "around").lower()
        if norm_kind not in VALID_KINDS:
            raise ValueError(f"Unsupported hook kind {kind!r}; expected one of {VALID_KINDS}")
        norm_target = str(target)
        norm_plugin = str(plugin_id or "unknown")
        norm_priority = int(priority)

        with self._lock:
            self._sequence += 1
            seq = self._sequence
            hook_id = f"mh-{seq}"
            record = HookRecord(
                hook_id=hook_id,
                plugin_id=norm_plugin,
                target=norm_target,
                kind=norm_kind,
                priority=norm_priority,
                enabled=True,
                calls=0,
                errors=0,
                total_ns=0,
                tripped=False,
            )
            entry = _HookEntry(record=record, callback=callback, sequence=seq)
            bucket = self._targets.setdefault(norm_target, [])
            bucket.append(entry)
            # Match Android HookRecord ordering: higher priority outermost, FIFO on ties.
            bucket.sort(key=lambda item: (-item.record.priority, item.sequence))
            self._by_id[hook_id] = entry

        return UnhookHandle(
            engine=self,
            hook_id=hook_id,
            target=norm_target,
            plugin_id=norm_plugin,
            kind=norm_kind,
            priority=norm_priority,
        )

    def _is_registered(self, target: str, hook_id: str) -> bool:
        with self._lock:
            entry = self._by_id.get(hook_id)
            return entry is not None and entry.record.target == target

    def _remove_hook(self, target: str, hook_id: str) -> bool:
        with self._lock:
            entry = self._by_id.pop(hook_id, None)
            if entry is None:
                return False
            bucket = self._targets.get(target)
            if bucket is not None:
                self._targets[target] = [item for item in bucket if item.record.hook_id != hook_id]
                if not self._targets[target]:
                    self._targets.pop(target, None)
            return True

    def _record_success(self, entry: _HookEntry, elapsed_ns: int) -> None:
        with self._lock:
            entry.record.calls += 1
            entry.record.total_ns += max(0, elapsed_ns)
            entry.consecutive_errors = 0

    def _record_error(self, entry: _HookEntry, elapsed_ns: int, exc: BaseException) -> None:
        with self._lock:
            entry.record.calls += 1
            entry.record.errors += 1
            entry.record.total_ns += max(0, elapsed_ns)
            entry.consecutive_errors += 1
            entry.last_error = f"{type(exc).__name__}: {exc}"
            if entry.consecutive_errors >= self.max_errors:
                entry.record.tripped = True

    def _snapshot(self, target: str, active_ids: set) -> List[_HookEntry]:
        with self._lock:
            bucket = self._targets.get(target)
            if not bucket:
                return []
            return [
                entry
                for entry in bucket
                if entry.record.enabled
                and not entry.record.tripped
                and entry.record.hook_id not in active_ids
            ]

    def dispatch(
        self,
        target: str,
        original_fn: Callable[..., Any],
        *args: Any,
        this_object: Any = None,
        **kwargs: Any,
    ) -> Any:
        """Dispatch a target call through all active hooks with re-entrancy protection."""
        norm_target = str(target)
        depths = self._depth_map()
        current_depth = depths.get(norm_target, 0)
        if current_depth >= self.max_reentrancy:
            return original_fn(*args, **kwargs)

        active_ids = self._active_hooks_set()
        entries = self._snapshot(norm_target, active_ids)
        if not entries:
            return original_fn(*args, **kwargs)

        depths[norm_target] = current_depth + 1
        try:
            return self._run_index(
                norm_target,
                entries,
                0,
                original_fn,
                args,
                dict(kwargs),
                this_object,
                active_ids,
            )
        finally:
            if current_depth == 0:
                depths.pop(norm_target, None)
            else:
                depths[norm_target] = current_depth

    def _run_index(
        self,
        target: str,
        entries: List[_HookEntry],
        index: int,
        original_fn: Callable[..., Any],
        args: Tuple[Any, ...],
        kwargs: Dict[str, Any],
        this_object: Any,
        active_ids: set,
    ) -> Any:
        while index < len(entries):
            entry = entries[index]
            if (
                not entry.record.enabled
                or entry.record.tripped
                or entry.record.hook_id in active_ids
            ):
                index += 1
                continue
            break
        if index >= len(entries):
            return original_fn(*args, **kwargs)

        entry = entries[index]
        hook_id = entry.record.hook_id
        kind = entry.record.kind

        def proceed_fn(*next_args: Any, **next_kwargs: Any) -> Any:
            return self._run_index(
                target,
                entries,
                index + 1,
                original_fn,
                next_args,
                next_kwargs,
                this_object,
                active_ids,
            )

        chain = Chain(
            target=target,
            args=args,
            kwargs=kwargs,
            this_object=this_object,
            proceed_fn=proceed_fn,
        )

        if kind == "before":
            return self._run_before(entry, chain, active_ids)
        if kind == "after":
            return self._run_after(entry, chain, active_ids)
        if kind == "replace":
            return self._run_replace(entry, chain, active_ids)
        return self._run_around(entry, chain, active_ids)

    def _run_before(self, entry: _HookEntry, chain: Chain, active_ids: set) -> Any:
        hook_id = entry.record.hook_id
        active_ids.add(hook_id)
        started = time.perf_counter_ns()
        failed = False
        try:
            entry.callback(chain)
        except _DeliberateThrow as sentinel:
            self._record_success(entry, time.perf_counter_ns() - started)
            raise sentinel.throwable
        except BaseException as exc:
            if not isinstance(exc, Exception):
                self._record_error(entry, time.perf_counter_ns() - started, exc)
                raise
            failed = True
            self._record_error(entry, time.perf_counter_ns() - started, exc)
        else:
            self._record_success(entry, time.perf_counter_ns() - started)
        finally:
            active_ids.discard(hook_id)

        if not failed and chain.short_circuited:
            if chain.throwable is not None:
                raise chain.throwable
            return chain.result
        return chain.proceed()

    def _run_after(self, entry: _HookEntry, chain: Chain, active_ids: set) -> Any:
        saved_result: Any = None
        saved_throwable: Optional[BaseException] = None
        try:
            saved_result = chain.proceed()
        except BaseException as exc:
            saved_throwable = exc

        hook_id = entry.record.hook_id
        active_ids.add(hook_id)
        started = time.perf_counter_ns()
        try:
            entry.callback(chain)
        except _DeliberateThrow as sentinel:
            self._record_success(entry, time.perf_counter_ns() - started)
            raise sentinel.throwable
        except BaseException as exc:
            if not isinstance(exc, Exception):
                self._record_error(entry, time.perf_counter_ns() - started, exc)
                raise
            self._record_error(entry, time.perf_counter_ns() - started, exc)
            chain.result = saved_result
            chain.throwable = saved_throwable
            if saved_throwable is not None:
                raise saved_throwable
            return saved_result
        else:
            self._record_success(entry, time.perf_counter_ns() - started)
        finally:
            active_ids.discard(hook_id)

        if chain.throwable is not None:
            raise chain.throwable
        return chain.result

    def _run_replace(self, entry: _HookEntry, chain: Chain, active_ids: set) -> Any:
        hook_id = entry.record.hook_id
        active_ids.add(hook_id)
        started = time.perf_counter_ns()
        try:
            value = entry.callback(chain)
        except _DeliberateThrow as sentinel:
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_success(entry, elapsed)
            raise sentinel.throwable
        except BaseException as exc:
            if chain._proceeded and exc is chain.throwable:
                elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
                self._record_success(entry, elapsed)
                raise
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_error(entry, elapsed, exc)
            if not isinstance(exc, Exception):
                raise
            active_ids.discard(hook_id)
            if not chain._proceeded:
                return chain.proceed()
            if chain.throwable is not None:
                raise chain.throwable
            return chain.result
        else:
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_success(entry, elapsed)
        finally:
            active_ids.discard(hook_id)

        if chain.short_circuited:
            if chain.throwable is not None:
                raise chain.throwable
            return chain.result
        return value

    def _run_around(self, entry: _HookEntry, chain: Chain, active_ids: set) -> Any:
        hook_id = entry.record.hook_id
        active_ids.add(hook_id)
        started = time.perf_counter_ns()
        try:
            value = entry.callback(chain)
        except _DeliberateThrow as sentinel:
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_success(entry, elapsed)
            raise sentinel.throwable
        except BaseException as exc:
            if chain._proceeded and exc is chain.throwable:
                elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
                self._record_success(entry, elapsed)
                raise
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_error(entry, elapsed, exc)
            if not isinstance(exc, Exception):
                raise
            active_ids.discard(hook_id)
            if not chain._proceeded:
                return chain.proceed()
            if chain.throwable is not None:
                raise chain.throwable
            return chain.result
        else:
            elapsed = max(0, time.perf_counter_ns() - started - chain._downstream_ns)
            self._record_success(entry, elapsed)
        finally:
            active_ids.discard(hook_id)

        if chain.short_circuited:
            if chain.throwable is not None:
                raise chain.throwable
            return chain.result
        return value

    def unhook_plugin(self, plugin_id: str) -> int:
        """Detach every hook registered by the given plugin ID."""
        norm_plugin = str(plugin_id)
        removed = 0
        with self._lock:
            to_remove = [
                (entry.record.target, hook_id)
                for hook_id, entry in self._by_id.items()
                if entry.record.plugin_id == norm_plugin
            ]
            for target, hook_id in to_remove:
                self._by_id.pop(hook_id, None)
                bucket = self._targets.get(target)
                if bucket is not None:
                    self._targets[target] = [
                        item for item in bucket if item.record.hook_id != hook_id
                    ]
                    if not self._targets[target]:
                        self._targets.pop(target, None)
                removed += 1
        return removed

    def reset_breaker(
        self,
        plugin_id: Optional[str] = None,
        hook_id: Optional[str] = None,
    ) -> int:
        """Reset tripped circuit-breakers matching optional plugin_id / hook_id."""
        reset_count = 0
        with self._lock:
            for entry in self._by_id.values():
                if plugin_id is not None and entry.record.plugin_id != str(plugin_id):
                    continue
                if hook_id is not None and entry.record.hook_id != str(hook_id):
                    continue
                if entry.record.tripped or entry.consecutive_errors > 0:
                    if entry.record.tripped:
                        reset_count += 1
                    entry.record.tripped = False
                    entry.consecutive_errors = 0
                    entry.last_error = None
        return reset_count

    def has_hooks(self, target: str) -> bool:
        with self._lock:
            bucket = self._targets.get(str(target))
            return bool(bucket and any(e.record.enabled and not e.record.tripped for e in bucket))

    def get_hooks(self, target: Optional[str] = None) -> List[HookRecord]:
        with self._lock:
            if target is not None:
                bucket = self._targets.get(str(target), [])
                return [
                    HookRecord(**entry.record.to_dict())
                    for entry in bucket
                ]
            entries = sorted(self._by_id.values(), key=lambda item: item.sequence)
            return [HookRecord(**entry.record.to_dict()) for entry in entries]

    def stats(self) -> Dict[str, Any]:
        """Return a JSON-serializable snapshot of hook engine state and telemetry."""
        with self._lock:
            entries = sorted(self._by_id.values(), key=lambda item: item.sequence)
            total_hooks = len(entries)
            active_hooks = 0
            tripped_hooks = 0
            total_calls = 0
            total_errors = 0
            by_plugin: Dict[str, Dict[str, int]] = {}
            hooks: List[Dict[str, Any]] = []

            for entry in entries:
                rec = entry.record
                is_active = rec.enabled and not rec.tripped
                if is_active:
                    active_hooks += 1
                if rec.tripped:
                    tripped_hooks += 1
                total_calls += rec.calls
                total_errors += rec.errors

                bucket = by_plugin.setdefault(
                    rec.plugin_id,
                    {
                        "total_hooks": 0,
                        "active_hooks": 0,
                        "tripped_hooks": 0,
                        "calls": 0,
                        "errors": 0,
                    },
                )
                bucket["total_hooks"] += 1
                if is_active:
                    bucket["active_hooks"] += 1
                if rec.tripped:
                    bucket["tripped_hooks"] += 1
                bucket["calls"] += rec.calls
                bucket["errors"] += rec.errors
                hooks.append(rec.to_dict())

            return {
                "engine_version": ENGINE_VERSION,
                "total_hooks": total_hooks,
                "active_hooks": active_hooks,
                "tripped_hooks": tripped_hooks,
                "total_calls": total_calls,
                "total_errors": total_errors,
                "by_plugin": by_plugin,
                "hooks": hooks,
            }

    def clear(self) -> None:
        """Remove all registered hooks (primarily for isolated tests)."""
        with self._lock:
            self._targets.clear()
            self._by_id.clear()
            self._sequence = 0


_ENGINE_LOCK = threading.Lock()
_ENGINE_INSTANCE: Optional[HookEngine] = None


def get_engine() -> HookEngine:
    """Return the process-wide singleton HookEngine."""
    global _ENGINE_INSTANCE
    if _ENGINE_INSTANCE is None:
        with _ENGINE_LOCK:
            if _ENGINE_INSTANCE is None:
                _ENGINE_INSTANCE = HookEngine()
    return _ENGINE_INSTANCE

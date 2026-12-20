import gc
import json
import os
import threading
import time

active = False
clock = time.perf_counter_ns

_hooks = {}
_gc = {}
_gc_started = {}
_main_tid = os.getpid()


def _molten_hook():
    try:
        import molten_hook
        return molten_hook
    except Exception:
        return None


def record(stat_id, elapsed):
    entry = _hooks.get(stat_id)
    if entry is None:
        _hooks[stat_id] = [1, elapsed, elapsed]
        return
    entry[0] += 1
    entry[1] += elapsed
    if elapsed > entry[2]:
        entry[2] = elapsed


def _on_gc(phase, info):
    tid = threading.get_native_id()
    if phase == "start":
        _gc_started[tid] = clock()
        return
    started = _gc_started.pop(tid, None)
    if started is None:
        return
    elapsed = clock() - started
    key = (info.get("generation", -1), tid == _main_tid)
    entry = _gc.get(key)
    if entry is None:
        _gc[key] = [1, elapsed, elapsed]
        return
    entry[0] += 1
    entry[1] += elapsed
    if elapsed > entry[2]:
        entry[2] = elapsed


def start():
    global active
    _hooks.clear()
    _gc.clear()
    _gc_started.clear()
    try:
        if _on_gc not in gc.callbacks:
            gc.callbacks.append(_on_gc)
    except Exception:
        pass
    active = True


def stop():
    global active
    active = False
    try:
        gc.callbacks.remove(_on_gc)
    except Exception:
        pass


def engine_stats():
    mh = _molten_hook()
    if mh is None:
        return {
            "total_hooks": 0,
            "active_hooks": 0,
            "tripped_hooks": 0,
            "total_calls": 0,
            "total_errors": 0,
            "by_plugin": {},
            "hooks": [],
        }
    try:
        return dict(mh.get_engine().stats())
    except Exception:
        return {
            "total_hooks": 0,
            "active_hooks": 0,
            "tripped_hooks": 0,
            "total_calls": 0,
            "total_errors": 0,
            "by_plugin": {},
            "hooks": [],
        }


def snapshot():
    hooks = {str(key): list(value) for key, value in list(_hooks.items())}
    stats = engine_stats()
    for item in stats.get("hooks") or ():
        if not isinstance(item, dict):
            continue
        key = str(item.get("hook_id") or item.get("target") or "")
        if not key or key in hooks:
            continue
        calls = int(item.get("calls") or 0)
        total_ns = int(item.get("total_ns") or 0)
        max_ns = int(item.get("max_ns") or total_ns)
        hooks[key] = [calls, total_ns, max_ns]
    collections = [[generation, main, *value] for (generation, main), value in list(_gc.items())]
    summary = {
        "total_hooks": int(stats.get("total_hooks") or 0),
        "active_hooks": int(stats.get("active_hooks") or 0),
        "tripped_hooks": int(stats.get("tripped_hooks") or 0),
        "total_calls": int(stats.get("total_calls") or 0),
        "total_errors": int(stats.get("total_errors") or 0),
        "by_plugin": dict(stats.get("by_plugin") or {}),
    }
    return json.dumps({"hooks": hooks, "gc": collections, "molten_hook": summary})

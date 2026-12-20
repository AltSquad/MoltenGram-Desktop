from typing import Any


def _molten_hook():
    try:
        import molten_hook
        return molten_hook
    except Exception:
        return None


def _current_plugin_id() -> str:
    try:
        import extera_host
        return extera_host.current_plugin_id() or "unknown"
    except Exception:
        return "unknown"


def _current_plugin_instance():
    try:
        import extera_host
        pid = extera_host.current_plugin_id()
        record = extera_host._records.get(pid or "")
        return getattr(record, "instance", None)
    except Exception:
        return None


def _resolve_dotted(path: str) -> Any:
    import importlib
    parts = [p for p in str(path).split(".") if p]
    if not parts:
        return None
    for split in range(len(parts), 0, -1):
        mod_name = ".".join(parts[:split])
        try:
            obj = importlib.import_module(mod_name)
        except Exception:
            continue
        for attr in parts[split:]:
            obj = getattr(obj, attr, None)
            if obj is None:
                break
        if obj is not None:
            return obj
    return None


def _is_missing(obj: Any) -> bool:
    return obj is None or type(obj).__name__ == "Missing"


def find_class(class_name: str = None, **kwargs) -> Any:
    name = kwargs.get("name", class_name)
    text = str(name)
    import _compat
    import exd_java
    found = exd_java.lookup(text)
    if not _is_missing(found):
        return found
    mh = _molten_hook()
    if mh is not None:
        try:
            mapped = mh.translate_class(text)
        except Exception:
            mapped = None
        if mapped and mapped != text:
            found = exd_java.lookup(mapped)
            if not _is_missing(found):
                return found
            resolved = _resolve_dotted(mapped)
            if resolved is not None:
                return resolved
    return _compat.Missing(text)


def _as_class(obj):
    import exd_java
    if isinstance(obj, exd_java.JavaClassInfo) and isinstance(obj._class, type):
        return obj._class
    return obj


def _target_name(target: Any, method_name: str = None) -> str:
    if isinstance(target, str):
        base = target
    else:
        owner = getattr(target, "_cls", None)
        member = getattr(target, "_method", None) or method_name
        if owner is not None and member:
            base = "%s.%s" % (
                getattr(owner, "_java_name", None) or getattr(owner, "__name__", str(owner)),
                member,
            )
            return base
        base = (
            getattr(target, "_java_name", None)
            or getattr(target, "__qualname__", None)
            or getattr(target, "__name__", None)
            or repr(target)
        )
    if method_name:
        return "%s.%s" % (base, method_name)
    return base


def _priority_of(hook_obj: Any, explicit: Any = None) -> int:
    if explicit is not None and isinstance(explicit, int) and not isinstance(explicit, bool):
        return explicit
    value = getattr(hook_obj, "priority", None)
    if isinstance(value, int) and not isinstance(value, bool):
        return value
    return 0


def _pick_method(obj: Any, *names: str):
    for name in names:
        fn = getattr(obj, name, None)
        if not callable(fn):
            continue
        func = getattr(fn, "__func__", None)
        if func is not None and getattr(func, "__qualname__", "").split(".")[0] in (
            "XC_MethodHook",
            "MethodHook",
            "XposedHook",
            "BaseHook",
            "XC_MethodReplacement",
            "MethodReplacement",
        ):
            continue
        return fn
    return None


class _EngineParam:
    def __init__(self, chain):
        self._chain = chain
        self.method = chain.target
        self.thisObject = chain.this_object
        self.args = list(chain.args or ())
        self.returnEarly = bool(chain.short_circuited)
        self._result = chain.result
        self._throwable = chain.throwable

    def getResult(self):
        return self._result

    def setResult(self, value):
        self._result = value
        self._throwable = None
        self.returnEarly = True
        self._chain.set_result(value)

    def getThrowable(self):
        return self._throwable

    def hasThrowable(self):
        return self._throwable is not None

    def setThrowable(self, exc):
        self._throwable = exc
        self._result = None
        self.returnEarly = True
        self._chain.set_throwable(exc)

    def getArgs(self):
        return self.args

    def getThisObject(self):
        return self.thisObject


def _wrap_callback_for_engine(hook_or_fn: Any, kind: str = "around"):
    replace_fn = _pick_method(hook_or_fn, "replace_hooked_method", "replaceHookedMethod")
    before_fn = _pick_method(hook_or_fn, "before_hooked_method", "beforeHookedMethod")
    after_fn = _pick_method(hook_or_fn, "after_hooked_method", "afterHookedMethod")

    if replace_fn is not None or kind == "replace":
        fn = replace_fn if replace_fn is not None else hook_or_fn

        def _replace(chain):
            param = _EngineParam(chain)
            value = fn(param)
            if not param.returnEarly:
                param.setResult(value)
            if isinstance(param._throwable, BaseException):
                raise param._throwable
            return param._result

        return "replace", _replace

    if before_fn is not None or after_fn is not None:
        def _around(chain):
            param = _EngineParam(chain)
            if before_fn is not None:
                before_fn(param)
            if not param.returnEarly:
                try:
                    param._result = chain.proceed(*param.args)
                except Exception as exc:
                    param._throwable = exc
            if after_fn is not None:
                after_fn(param)
            if isinstance(param._throwable, BaseException):
                chain.set_throwable(param._throwable)
                raise param._throwable
            chain.set_result(param._result)
            return param._result

        return "around", _around

    if callable(hook_or_fn):
        return kind, hook_or_fn

    def _noop(chain):
        return chain.proceed()

    return kind, _noop


def _wrap_replacement_hook(replacement: Any, priority: int = None):
    if _pick_method(replacement, "replace_hooked_method", "replaceHookedMethod") is not None:
        return replacement
    if not callable(replacement):
        return replacement
    import base_plugin

    class _FnReplacement(base_plugin.MethodReplacement):
        def replace_hooked_method(self, param):
            return replacement(param)

    inst = _FnReplacement()
    if priority is not None:
        inst.priority = int(priority)
    return inst


def hook_method(target: Any = None, hook: Any = None, priority: Any = None, **kwargs) -> Any:
    target = kwargs.get("method", target)
    hook = kwargs.get("handler", hook)
    method_name = None
    if isinstance(target, str) and isinstance(hook, str):
        method_name = hook
        hook = priority if not isinstance(priority, int) else kwargs.get("callback")
        priority = kwargs.get("priority")
        return hook_all_methods(target, method_name, hook, priority=priority)
    if isinstance(hook, str) and "callback" in kwargs:
        method_name = hook
        hook = kwargs["callback"]
        return hook_all_methods(target, method_name, hook, priority=priority)

    prio = _priority_of(hook, priority)
    instance = _current_plugin_instance()
    if instance is not None and not isinstance(target, str):
        try:
            handle = instance.hook_method(target, hook, priority=prio)
            if handle is not None and str(handle) not in ("exd_unsupported", "exd_denied"):
                return handle
        except Exception:
            pass

    mh = _molten_hook()
    if mh is not None:
        kind, callback = _wrap_callback_for_engine(hook, kind=kwargs.get("kind", "around"))
        tname = _target_name(target, method_name)
        return mh.get_engine().register(
            tname,
            callback,
            kind=kind,
            priority=prio,
            plugin_id=_current_plugin_id(),
        )

    if instance is not None:
        return instance.hook_method(target, hook, priority=prio)
    return None


def hook_all_methods(clazz: Any = None, method_name: str = None, hook: Any = None,
                     priority: Any = None, **kwargs) -> list:
    clazz = kwargs.get("hook_class", kwargs.get("clazz", clazz))
    hook = kwargs.get("handler", kwargs.get("xposed_hook", hook))
    if isinstance(clazz, str):
        resolved = find_class(clazz)
        if not _is_missing(resolved):
            clazz = resolved

    prio = _priority_of(hook, priority)
    instance = _current_plugin_instance()
    if instance is not None and not isinstance(clazz, str):
        try:
            handles = list(instance.hook_all_methods(clazz, method_name, hook, priority=prio) or ())
            if handles and not all(str(h) in ("exd_unsupported", "exd_denied") for h in handles):
                return handles
        except Exception:
            pass

    mh = _molten_hook()
    if mh is not None:
        kind, callback = _wrap_callback_for_engine(hook, kind=kwargs.get("kind", "around"))
        tname = _target_name(clazz, method_name)
        handle = mh.get_engine().register(
            tname,
            callback,
            kind=kind,
            priority=prio,
            plugin_id=_current_plugin_id(),
        )
        return [handle]

    if instance is not None:
        return list(instance.hook_all_methods(clazz, method_name, hook, priority=prio) or ())
    return []


def replace_method(target: Any = None, replacement: Any = None, priority: Any = None, **kwargs) -> Any:
    target = kwargs.get("method", target)
    replacement = kwargs.get("handler", kwargs.get("callback", replacement))
    prio = _priority_of(replacement, priority)
    wrapped = _wrap_replacement_hook(replacement, prio if priority is not None else None)
    return hook_method(target, wrapped, priority=prio, kind="replace")


def unhook(handle: Any) -> bool:
    if handle is None:
        return False
    if isinstance(handle, (list, tuple, set)):
        ok = False
        for item in list(handle):
            ok = unhook(item) or ok
        return ok
    fn = getattr(handle, "unhook", None)
    if callable(fn):
        try:
            fn()
            return True
        except Exception:
            return False
    instance = _current_plugin_instance()
    if instance is not None:
        try:
            instance.unhook_method(handle)
            return True
        except Exception:
            pass
    try:
        import exd_xposed
        exd_xposed._unhook_id(str(handle))
        return True
    except Exception:
        return False


def get_private_field(obj: Any, field_name: str) -> Any:
    import exd_xposed
    try:
        return exd_xposed.get_field(obj, field_name)
    except Exception:
        return None


def set_private_field(obj: Any, field_name: str, new_value: Any) -> bool:
    import exd_xposed
    if obj is None:
        return False
    try:
        exd_xposed.set_field(obj, field_name, new_value)
        return True
    except Exception:
        return False


def get_static_private_field(clazz: Any, field_name: str) -> Any:
    if isinstance(clazz, str):
        clazz = find_class(clazz)
    return get_private_field(_as_class(clazz), field_name)


def set_static_private_field(clazz: Any, field_name: str, new_value: Any) -> bool:
    if isinstance(clazz, str):
        clazz = find_class(clazz)
    return set_private_field(_as_class(clazz), field_name, new_value)


def java_class(clazz: Any) -> Any:
    import exd_java
    if isinstance(clazz, str):
        name = clazz.strip()
        while name.endswith("[]"):
            name = name[:-2]
        found = find_class(name)
        if _is_missing(found):
            return None
        clazz = found
    if isinstance(clazz, exd_java.JavaClassInfo):
        return clazz
    if isinstance(clazz, type):
        return exd_java.JavaClassInfo(getattr(clazz, "_java_name", clazz.__name__), clazz)
    getter = getattr(clazz, "getClass", None)
    if callable(getter):
        try:
            return getter()
        except Exception:
            return None
    return None


def get_method(clazz: Any, method_name: str, *param_types: Any) -> Any:
    owner = java_class(clazz)
    if owner is None:
        return None
    method = owner.getDeclaredMethod(method_name, *param_types)
    if _is_missing(method):
        return None
    try:
        method.setAccessible(True)
    except Exception:
        pass
    return method


def get_constructor(clazz: Any, *param_types: Any) -> Any:
    owner = java_class(clazz)
    if owner is None:
        return None
    constructor = owner.getDeclaredConstructor(*param_types)
    if _is_missing(constructor):
        return None
    try:
        constructor.setAccessible(True)
    except Exception:
        pass
    return constructor


def get_field(clazz: Any, field_name: str = None, *args) -> Any:
    import exd_java
    owner = java_class(clazz) if isinstance(clazz, (str, type, exd_java.JavaClassInfo)) else None
    if owner is not None and field_name is not None and not args:
        field = owner.getDeclaredField(field_name)
        if not _is_missing(field):
            try:
                field.setAccessible(True)
            except Exception:
                pass
            return field
        return None
    return get_private_field(clazz, field_name)


set_field = set_private_field


def jarray(kind):
    import _compat
    return lambda values: _compat._jarray(kind, values)


def __getattr__(name):
    if name in ("JavaClass", "JavaObject"):
        import exd_java
        return exd_java.JavaClassInfo if name == "JavaClass" else exd_java.JavaObject
    if name in ("MethodHook", "MethodReplacement", "XposedHook", "HookResult", "HookStrategy"):
        import base_plugin
        return getattr(base_plugin, name)
    raise AttributeError(name)

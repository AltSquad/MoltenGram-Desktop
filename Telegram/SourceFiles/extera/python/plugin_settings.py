import json as _json
import os as _os
import sys as _sys
import threading as _threading

_lock = _threading.RLock()
_settings_cache = {}
_settings_dir = ""
_notifier = None


def _current_owner():
    host = _sys.modules.get("extera_host")
    if host is None:
        return ""
    fn = getattr(host, "owner_now", None)
    if fn is None:
        return ""
    try:
        return fn() or ""
    except Exception:
        return "<unknown>"


def _require_host(action):
    owner = _current_owner()
    if owner:
        raise PermissionError(f"exDesktop sandbox: plugin '{owner}' cannot call plugin_settings.{action}")


def _validate_plugin_id(plugin_id):
    if not isinstance(plugin_id, str) or not plugin_id:
        raise ValueError("invalid plugin_id")
    if "/" in plugin_id or "\\" in plugin_id or "\x00" in plugin_id or ".." in plugin_id:
        raise PermissionError("exDesktop sandbox: invalid plugin_id")
    if plugin_id.startswith("_") or plugin_id in (".", ".."):
        raise PermissionError("exDesktop sandbox: reserved settings identifier")
    return plugin_id


def _require_owner(plugin_id, action):
    _validate_plugin_id(plugin_id)
    owner = _current_owner()
    if owner and owner != plugin_id:
        raise PermissionError(f"exDesktop sandbox: plugin '{owner}' cannot access settings of '{plugin_id}' ({action})")


def configure(settings_dir):
    _require_host("configure")
    global _settings_dir
    _settings_dir = settings_dir


def set_notifier(fn):
    _require_host("set_notifier")
    global _notifier
    _notifier = fn


def _path(plugin_id):
    _validate_plugin_id(plugin_id)
    return _os.path.join(_settings_dir, plugin_id + ".json")


def _decode(raw, default=None):
    if raw is None:
        return default
    try:
        return _json.loads(raw)
    except (ValueError, TypeError):
        return default


_TRUE_WORDS = ("true", "1", "yes", "on")
_FALSE_WORDS = ("false", "0", "no", "off", "")


def coerce_value(value, default):
    if value is None or default is None:
        return value
    if isinstance(default, bool):
        if isinstance(value, bool):
            return value
        if isinstance(value, str):
            word = value.strip().lower()
            if word in _TRUE_WORDS:
                return True
            if word in _FALSE_WORDS:
                return False
            return default
        if isinstance(value, (int, float)):
            return bool(value)
        return default
    if isinstance(value, str) and isinstance(default, (int, float)):
        try:
            return type(default)(value.strip())
        except ValueError:
            return default
    return value


def decode_values(raw):
    data = _decode(raw, {})
    if not isinstance(data, dict):
        return {}
    return {key: _decode(value, value) if isinstance(value, str) else value
            for key, value in data.items()}


def encode_values(values):
    return {str(key): _json.dumps(value, ensure_ascii=False)
            for key, value in dict(values).items()}


def _load_plugin(plugin_id):
    data = {}
    try:
        with open(_path(plugin_id), encoding="utf-8") as handle:
            data = _json.load(handle)
    except Exception:
        data = {}
    if not isinstance(data, dict):
        data = {}
    _settings_cache[plugin_id] = data
    return data


def _cached(plugin_id):
    cached = _settings_cache.get(plugin_id)
    if cached is None:
        cached = _load_plugin(plugin_id)
    return cached


def get_setting(plugin_id, key, default=None):
    _require_owner(plugin_id, "get_setting")
    with _lock:
        return coerce_value(_cached(plugin_id).get(key, default), default)


def set_setting(plugin_id, key, value, reload_settings=False):
    _require_owner(plugin_id, "set_setting")
    with _lock:
        _cached(plugin_id)[key] = value
        _save_plugin(plugin_id)
    if reload_settings and _notifier is not None:
        try:
            _notifier(plugin_id)
        except Exception:
            pass


def get_settings(plugin_id):
    _require_owner(plugin_id, "get_settings")
    with _lock:
        return dict(_cached(plugin_id))


def remove_setting(plugin_id, key):
    _require_owner(plugin_id, "remove_setting")
    with _lock:
        if plugin_id in _settings_cache:
            _settings_cache[plugin_id].pop(key, None)
            _save_plugin(plugin_id)


def invalidate(plugin_id=None):
    if plugin_id is None:
        _require_host("invalidate")
    else:
        _require_owner(plugin_id, "invalidate")
    with _lock:
        if plugin_id is None:
            _settings_cache.clear()
        else:
            _settings_cache.pop(plugin_id, None)


def _save_plugin(plugin_id):
    _validate_plugin_id(plugin_id)
    with _lock:
        try:
            _os.makedirs(_settings_dir, exist_ok=True)
        except Exception:
            return
        values = _settings_cache.get(plugin_id)
        if values is None:
            return
        try:
            with open(_path(plugin_id), "w", encoding="utf-8") as handle:
                _json.dump(values, handle, ensure_ascii=False)
        except Exception:
            pass


def _save_settings_to_file():
    with _lock:
        for plugin_id in list(_settings_cache.keys()):
            _save_plugin(plugin_id)


def init(plugins_dir_path, all_shared_prefs=None):
    _require_host("init")
    base = str(plugins_dir_path or "")
    if base and not _settings_dir:
        configure(_os.path.join(_os.path.dirname(base.rstrip("/\\")), "plugin_settings"))
    if isinstance(all_shared_prefs, dict):
        with _lock:
            for plugin_id, values in all_shared_prefs.items():
                if isinstance(values, dict):
                    pid = str(plugin_id)
                    _validate_plugin_id(pid)
                    _settings_cache.setdefault(pid, {}).update(decode_values(values))
            _save_settings_to_file()


def clear_settings(plugin_id):
    _require_owner(plugin_id, "clear_settings")
    with _lock:
        _settings_cache[plugin_id] = {}
        try:
            _os.remove(_path(plugin_id))
        except OSError:
            pass


def get_all_settings(plugin_id):
    return get_settings(plugin_id)


def set_all_settings(plugin_id, settings):
    _require_owner(plugin_id, "set_all_settings")
    with _lock:
        _settings_cache[plugin_id] = dict(settings or {})
        _save_plugin(plugin_id)

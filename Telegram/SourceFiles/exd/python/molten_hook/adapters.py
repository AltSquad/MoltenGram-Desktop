"""Desktop runtime adapters for Android plugin classes and commands.

All imports of Desktop host modules are performed lazily so MoltenHook works
both inside the full MoltenGram-Desktop runtime and in standalone CLI/test
environments.
"""

from __future__ import annotations

from dataclasses import dataclass
import datetime
import importlib
import base64 as _stdlib_base64
import json
import os
import re
import sys
import threading
import time
import uuid as _stdlib_uuid
from typing import Any, Callable, Dict, List, Optional


_PREFS_LOCK = threading.RLock()
_PREFS_STORE: Dict[str, Dict[str, Any]] = {}


def _try_import(module_name: str) -> Any:
    try:
        return importlib.import_module(module_name)
    except Exception:
        return None


def _try_attr(module_name: str, attr: str) -> Any:
    mod = _try_import(module_name)
    if mod is None:
        return None
    return getattr(mod, attr, None)


def _lookup_java(fqn: str) -> Any:
    exd_java = _try_import("exd_java")
    if exd_java is None:
        return None
    lookup = getattr(exd_java, "lookup", None)
    if not callable(lookup):
        return None
    try:
        found = lookup(fqn)
        if found is None or type(found).__name__ == "Missing":
            return None
        return found
    except Exception:
        return None


def log_message(message: Any) -> None:
    fn = _try_attr("android_utils", "log")
    if callable(fn):
        try:
            fn(str(message))
            return
        except Exception:
            pass
    print(f"[MoltenHook] {message}", file=sys.stderr)


# ----------------------------------------------------------------------
# SharedPreferences adapter
# ----------------------------------------------------------------------

class _SharedPreferencesEditor:
    def __init__(self, prefs: "SharedPreferencesAdapter") -> None:
        self._prefs = prefs
        self._pending: Dict[str, Any] = {}
        self._removals: set = set()
        self._clear = False

    def putString(self, key: str, value: Any) -> "_SharedPreferencesEditor":
        self._removals.discard(key)
        self._pending[str(key)] = None if value is None else str(value)
        return self

    def putInt(self, key: str, value: int) -> "_SharedPreferencesEditor":
        self._removals.discard(key)
        self._pending[str(key)] = int(value)
        return self

    def putLong(self, key: str, value: int) -> "_SharedPreferencesEditor":
        return self.putInt(key, value)

    def putFloat(self, key: str, value: float) -> "_SharedPreferencesEditor":
        self._removals.discard(key)
        self._pending[str(key)] = float(value)
        return self

    def putBoolean(self, key: str, value: bool) -> "_SharedPreferencesEditor":
        self._removals.discard(key)
        self._pending[str(key)] = bool(value)
        return self

    def remove(self, key: str) -> "_SharedPreferencesEditor":
        k = str(key)
        self._pending.pop(k, None)
        self._removals.add(k)
        return self

    def clear(self) -> "_SharedPreferencesEditor":
        self._pending.clear()
        self._removals.clear()
        self._clear = True
        return self

    def apply(self) -> None:
        self.commit()

    def commit(self) -> bool:
        self._prefs._apply(self._clear, self._removals, self._pending)
        return True


class SharedPreferencesAdapter:
    """Desktop-safe SharedPreferences implementation backed by plugin_settings or memory."""

    def __init__(self, name: str = "default", mode: int = 0) -> None:
        self.name = str(name or "default")
        self.mode = int(mode or 0)
        with _PREFS_LOCK:
            self._data = _PREFS_STORE.setdefault(self.name, {})

    def _backend(self) -> Any:
        return _try_import("plugin_settings")

    def _get_raw(self, key: str, default: Any) -> Any:
        key = str(key)
        ps = self._backend()
        if ps is not None:
            getter = getattr(ps, "get_setting", None)
            if callable(getter):
                try:
                    return getter(f"prefs:{self.name}", key, default)
                except Exception:
                    pass
        with _PREFS_LOCK:
            return self._data.get(key, default)

    def _apply(self, clear: bool, removals: set, pending: Dict[str, Any]) -> None:
        with _PREFS_LOCK:
            if clear:
                self._data.clear()
            for key in removals:
                self._data.pop(key, None)
            self._data.update(pending)
        ps = self._backend()
        if ps is not None:
            setter = getattr(ps, "set_setting", None)
            if callable(setter):
                for key, value in pending.items():
                    try:
                        setter(f"prefs:{self.name}", key, value)
                    except Exception:
                        pass

    def getString(self, key: str, default: Any = None) -> Any:
        val = self._get_raw(key, default)
        return default if val is None else str(val)

    def getInt(self, key: str, default: int = 0) -> int:
        val = self._get_raw(key, default)
        return int(default if val is None else val)

    def getLong(self, key: str, default: int = 0) -> int:
        return self.getInt(key, default)

    def getFloat(self, key: str, default: float = 0.0) -> float:
        val = self._get_raw(key, default)
        return float(default if val is None else val)

    def getBoolean(self, key: str, default: bool = False) -> bool:
        val = self._get_raw(key, default)
        return bool(default if val is None else val)

    def contains(self, key: str) -> bool:
        sentinel = object()
        return self._get_raw(key, sentinel) is not sentinel

    def getAll(self) -> Dict[str, Any]:
        with _PREFS_LOCK:
            return dict(self._data)

    def edit(self) -> _SharedPreferencesEditor:
        return _SharedPreferencesEditor(self)


SharedPreferences = SharedPreferencesAdapter


def get_shared_preferences(name: str = "default", mode: int = 0) -> SharedPreferencesAdapter:
    return SharedPreferencesAdapter(name, mode)


# ----------------------------------------------------------------------
# Toast / Bulletin / AlertDialog adapters
# ----------------------------------------------------------------------

class _ToastInstance:
    def __init__(self, text: Any, duration: int = 0) -> None:
        self.text = str(text)
        self.duration = int(duration or 0)

    def show(self) -> None:
        helper = _try_attr("ui.bulletin", "BulletinHelper")
        if helper is not None:
            try:
                helper.show_simple(self.text, duration=self.duration or None)
                return
            except Exception:
                pass
        log_message(f"Toast: {self.text}")


class Toast:
    LENGTH_SHORT = 0
    LENGTH_LONG = 1

    @staticmethod
    def makeText(context: Any, text: Any, duration: int = 0) -> _ToastInstance:
        return _ToastInstance(text, duration)


def show_toast(context_or_text: Any, text: Any = None, duration: int = 0) -> _ToastInstance:
    payload = context_or_text if text is None else text
    instance = _ToastInstance(payload, duration)
    instance.show()
    return instance


def bulletin_info(message: Any, fragment: Any = None, *args: Any, **kwargs: Any) -> Any:
    helper = _try_attr("ui.bulletin", "BulletinHelper")
    if helper is not None:
        try:
            return helper.show_info(str(message), fragment, *args, **kwargs)
        except Exception:
            pass
    log_message(f"Info: {message}")
    return None


def bulletin_error(message: Any, fragment: Any = None, *args: Any, **kwargs: Any) -> Any:
    helper = _try_attr("ui.bulletin", "BulletinHelper")
    if helper is not None:
        try:
            return helper.show_error(str(message), fragment, *args, **kwargs)
        except Exception:
            pass
    log_message(f"Error: {message}")
    return None


def bulletin_success(message: Any, fragment: Any = None, *args: Any, **kwargs: Any) -> Any:
    helper = _try_attr("ui.bulletin", "BulletinHelper")
    if helper is not None:
        try:
            return helper.show_success(str(message), fragment, *args, **kwargs)
        except Exception:
            pass
    log_message(f"Success: {message}")
    return None


class _FallbackAlertDialogBuilder:
    def __init__(self, context: Any = None, *args: Any, **kwargs: Any) -> None:
        self.context = context
        self.title = ""
        self.message = ""
        self.items: List[str] = []
        self.buttons: Dict[str, Any] = {}
        self.shown = False

    def set_title(self, title: Any) -> "_FallbackAlertDialogBuilder":
        self.title = str(title or "")
        return self

    def set_message(self, message: Any) -> "_FallbackAlertDialogBuilder":
        self.message = str(message or "")
        return self

    def set_items(self, items: List[Any], listener: Any = None) -> "_FallbackAlertDialogBuilder":
        self.items = [str(x) for x in (items or ())]
        return self

    def set_positive_button(self, text: Any, listener: Any = None) -> "_FallbackAlertDialogBuilder":
        self.buttons["positive"] = (str(text or ""), listener)
        return self

    def set_negative_button(self, text: Any, listener: Any = None) -> "_FallbackAlertDialogBuilder":
        self.buttons["negative"] = (str(text or ""), listener)
        return self

    def create(self) -> "_FallbackAlertDialogBuilder":
        return self

    def show(self) -> "_FallbackAlertDialogBuilder":
        self.shown = True
        return self

    def dismiss(self) -> None:
        self.shown = False


def create_alert_dialog(context: Any = None, *args: Any, **kwargs: Any) -> Any:
    cls = _try_attr("ui.alert", "AlertDialogBuilder")
    if cls is not None:
        try:
            return cls(context, *args, **kwargs)
        except Exception:
            pass
    return _FallbackAlertDialogBuilder(context, *args, **kwargs)


# ----------------------------------------------------------------------
# Threading / Handler / Looper / AndroidUtilities / ApplicationLoader
# ----------------------------------------------------------------------

def run_on_ui_thread(func: Callable[..., Any], delay: int = 0) -> Any:
    if func is None:
        return None
    fn = _try_attr("android_utils", "run_on_ui_thread")
    if fn is not None:
        try:
            return fn(func, delay)
        except Exception:
            pass
    if delay and delay > 0:
        timer = threading.Timer(delay / 1000.0, func)
        timer.daemon = True
        timer.start()
        return timer
    return func()


def dp(value: Any) -> int:
    extera = _try_import("_extera")
    ui_metrics = getattr(extera, "ui_metrics", None) if extera is not None else None
    if callable(ui_metrics):
        try:
            raw = ui_metrics()
            data = json.loads(raw) if isinstance(raw, str) else raw
            if isinstance(data, dict):
                scale = float(data.get("dp") or data.get("density") or 1.0)
                if scale > 0:
                    return int(round(float(value) * scale))
        except Exception:
            pass
    fn = _try_attr("android_utils", "dp")
    if callable(fn):
        try:
            return int(fn(value))
        except Exception:
            pass
    return int(round(float(value)))


def dpf2(value: Any) -> float:
    extera = _try_import("_extera")
    ui_metrics = getattr(extera, "ui_metrics", None) if extera is not None else None
    if callable(ui_metrics):
        try:
            raw = ui_metrics()
            data = json.loads(raw) if isinstance(raw, str) else raw
            if isinstance(data, dict):
                scale = float(data.get("dp") or data.get("density") or 1.0)
                if scale > 0:
                    return float(value) * scale
        except Exception:
            pass
    return float(value)


def copy_to_clipboard(text: Any) -> bool:
    fn = _try_attr("android_utils", "copy_to_clipboard")
    if callable(fn):
        try:
            return bool(fn(text))
        except Exception:
            pass
    return False


class Looper:
    _MAIN = None

    @classmethod
    def getMainLooper(cls) -> "Looper":
        if cls._MAIN is None:
            cls._MAIN = cls()
        return cls._MAIN

    @classmethod
    def myLooper(cls) -> "Looper":
        return cls.getMainLooper()


class Handler:
    def __init__(self, looper: Any = None) -> None:
        self.looper = looper or Looper.getMainLooper()

    def post(self, runnable: Any) -> bool:
        fn = runnable.run if (not callable(runnable) and callable(getattr(runnable, "run", None))) else runnable
        run_on_ui_thread(fn, 0)
        return True

    def postDelayed(self, runnable: Any, delay_ms: int) -> bool:
        fn = runnable.run if (not callable(runnable) and callable(getattr(runnable, "run", None))) else runnable
        run_on_ui_thread(fn, int(delay_ms or 0))
        return True

    def removeCallbacksAndMessages(self, token: Any = None) -> None:
        return None


def post_handler(func: Callable[..., Any], delay_ms: int = 0) -> bool:
    return Handler().postDelayed(func, delay_ms)


class AndroidUtilities:
    @staticmethod
    def runOnUIThread(runnable: Any, delay: int = 0) -> Any:
        fn = runnable.run if (not callable(runnable) and callable(getattr(runnable, "run", None))) else runnable
        return run_on_ui_thread(fn, delay)

    @staticmethod
    def dp(value: Any) -> int:
        return dp(value)

    @staticmethod
    def dpf2(value: Any) -> float:
        return dpf2(value)

    @staticmethod
    def copyToClipboard(text: Any) -> bool:
        return copy_to_clipboard(text)

    @staticmethod
    def addToClipboard(text: Any) -> bool:
        return copy_to_clipboard(text)

    @staticmethod
    def showToast(text: Any) -> _ToastInstance:
        return show_toast(text)

    @staticmethod
    def getFilesDir() -> str:
        fn = _try_attr("file_utils", "get_files_dir")
        if callable(fn):
            try:
                return str(fn())
            except Exception:
                pass
        return os.getcwd()


class Context:
    CLIPBOARD_SERVICE = "clipboard"
    CONNECTIVITY_SERVICE = "connectivity"
    AUDIO_SERVICE = "audio"
    NOTIFICATION_SERVICE = "notification"
    POWER_SERVICE = "power"
    INPUT_METHOD_SERVICE = "input_method"
    ACTIVITY_SERVICE = "activity"
    MODE_PRIVATE = 0

    def __init__(self, name: str = "applicationContext") -> None:
        self.name = name

    def getSharedPreferences(self, name: str = "default", mode: int = 0) -> SharedPreferencesAdapter:
        return get_shared_preferences(name, mode)

    def getSystemService(self, name: str) -> Any:
        fn = _try_attr("exd_android", "get_system_service")
        if callable(fn):
            try:
                return fn(name)
            except Exception:
                pass
        return None

    def getFilesDir(self) -> str:
        return AndroidUtilities.getFilesDir()


class ApplicationLoader:
    applicationContext = Context("applicationContext")
    applicationHandler = Handler()


def get_context() -> Any:
    fn = _try_attr("android_utils", "get_context")
    if callable(fn):
        try:
            return fn()
        except Exception:
            pass
    return ApplicationLoader.applicationContext


# ----------------------------------------------------------------------
# Value wrappers (Bundle / Intent / Uri / Build / Log / Locale / Browser / Theme)
# ----------------------------------------------------------------------

class Bundle(dict):
    def getString(self, key: str, default: Any = None) -> Any:
        return self.get(key, default)

    def getInt(self, key: str, default: int = 0) -> int:
        return int(self.get(key, default))

    def getBoolean(self, key: str, default: bool = False) -> bool:
        return bool(self.get(key, default))

    def putString(self, key: str, value: Any) -> None:
        self[key] = None if value is None else str(value)

    def putInt(self, key: str, value: int) -> None:
        self[key] = int(value)

    def putBoolean(self, key: str, value: bool) -> None:
        self[key] = bool(value)


class Uri:
    def __init__(self, value: str) -> None:
        self._value = str(value)

    @classmethod
    def parse(cls, value: str) -> "Uri":
        return cls(value)

    def toString(self) -> str:
        return self._value

    def __str__(self) -> str:
        return self._value


class Intent:
    ACTION_VIEW = "android.intent.action.VIEW"
    ACTION_SEND = "android.intent.action.SEND"

    def __init__(self, action: Optional[str] = None, uri: Any = None) -> None:
        self.action = action
        self.data = uri
        self.extras: Dict[str, Any] = {}

    def getAction(self) -> Optional[str]:
        return self.action

    def getData(self) -> Any:
        return self.data

    def putExtra(self, key: str, value: Any) -> "Intent":
        self.extras[str(key)] = value
        return self

    def getStringExtra(self, key: str) -> Any:
        val = self.extras.get(str(key))
        return None if val is None else str(val)


class Build:
    class VERSION:
        SDK_INT = 34
        RELEASE = "14"

    MODEL = "Desktop"
    MANUFACTURER = "MoltenGram"
    BRAND = "MoltenGram"


class Log:
    @staticmethod
    def d(tag: str, message: Any) -> int:
        log_message(f"[{tag}] {message}")
        return 0

    @staticmethod
    def i(tag: str, message: Any) -> int:
        log_message(f"[{tag}] {message}")
        return 0

    @staticmethod
    def w(tag: str, message: Any) -> int:
        log_message(f"[{tag}] WARN: {message}")
        return 0

    @staticmethod
    def e(tag: str, message: Any, exc: Any = None) -> int:
        suffix = f": {exc}" if exc is not None else ""
        log_message(f"[{tag}] ERROR: {message}{suffix}")
        return 0


def log_d(tag: str, message: Any = "") -> int:
    return Log.d(str(tag), message)


class LocaleController:
    @staticmethod
    def getString(key: Any, res_id: Any = None, *args: Any) -> str:
        fallback: Optional[str] = None
        if args and isinstance(args[0], str):
            fallback = args[0]
        elif isinstance(key, int) and isinstance(res_id, str):
            fallback = res_id
        elif isinstance(key, str) and isinstance(res_id, str):
            fallback = res_id

        extera = _try_import("_extera")
        if extera is not None:
            lookup_key = str(key)
            for name in ("get_string", "locale_string", "tr"):
                fn = getattr(extera, name, None)
                if callable(fn):
                    try:
                        resolved = fn(lookup_key)
                        if isinstance(resolved, str) and resolved:
                            return resolved
                    except Exception:
                        pass
            compat_lc = _try_attr("_compat", "_LocaleController")
            if compat_lc is not None:
                getter = getattr(compat_lc, "getString", None)
                if callable(getter):
                    try:
                        resolved = getter(key, res_id, *args)
                        if isinstance(resolved, str) and resolved and resolved != lookup_key:
                            return resolved
                    except Exception:
                        pass

        if fallback is not None and fallback:
            return fallback
        if isinstance(key, str) and key:
            return key
        if isinstance(res_id, str) and res_id:
            return res_id
        return str(key if key is not None else "")

    @staticmethod
    def formatString(*args: Any) -> str:
        if not args:
            return ""
        pattern = LocaleController.getString(args[0], args[1] if len(args) > 1 else None)
        fmt_args = args[2:] if len(args) > 2 else (args[1:] if len(args) > 1 and not isinstance(args[1], int) else ())
        if not fmt_args:
            return pattern
        try:
            return pattern % fmt_args
        except Exception:
            return pattern

    @staticmethod
    def getInstance() -> "LocaleController":
        return LocaleController()


class MessageObject:
    def __init__(self, message: Any = None, **kwargs: Any) -> None:
        self.messageOwner = message
        self.messageText = kwargs.pop("messageText", "")
        for k, v in kwargs.items():
            setattr(self, k, v)


class Browser:
    @staticmethod
    def openUrl(context: Any, url: Any = None, *args: Any, **kwargs: Any) -> bool:
        target = str(context if url is None else url)
        extera = _try_import("_extera")
        open_fn = getattr(extera, "open_url", None) if extera is not None else None
        if callable(open_fn):
            try:
                open_fn(target)
                return True
            except Exception:
                pass
        log_message(f"Browser.openUrl: {target}")
        return True


class Theme:
    @staticmethod
    def getColor(key: Any, resources_provider: Any = None) -> int:
        fn = _try_attr("android_views", "theme_color")
        if callable(fn):
            try:
                return int(fn(key))
            except Exception:
                pass
        return 0


# ----------------------------------------------------------------------
# Lightweight pure-stdlib Android / Java adapters (lazy host fallback)
# ----------------------------------------------------------------------

_CLIPBOARD_LOCK = threading.Lock()
_CLIPBOARD_TEXT = ""


def _signed32(value: int) -> int:
    value &= 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


class Color:
    BLACK = _signed32(0xFF000000)
    DKGRAY = _signed32(0xFF444444)
    GRAY = _signed32(0xFF888888)
    LTGRAY = _signed32(0xFFCCCCCC)
    WHITE = _signed32(0xFFFFFFFF)
    RED = _signed32(0xFFFF0000)
    GREEN = _signed32(0xFF00FF00)
    BLUE = _signed32(0xFF0000FF)
    YELLOW = _signed32(0xFFFFFF00)
    CYAN = _signed32(0xFF00FFFF)
    MAGENTA = _signed32(0xFFFF00FF)
    TRANSPARENT = 0

    _NAMED = {
        "black": BLACK,
        "darkgray": DKGRAY,
        "darkgrey": DKGRAY,
        "gray": GRAY,
        "grey": GRAY,
        "lightgray": LTGRAY,
        "lightgrey": LTGRAY,
        "white": WHITE,
        "red": RED,
        "green": GREEN,
        "blue": BLUE,
        "yellow": YELLOW,
        "cyan": CYAN,
        "magenta": MAGENTA,
        "aqua": CYAN,
        "fuchsia": MAGENTA,
        "lime": GREEN,
        "maroon": _signed32(0xFF800000),
        "navy": _signed32(0xFF000080),
        "olive": _signed32(0xFF808000),
        "purple": _signed32(0xFF800080),
        "silver": LTGRAY,
        "teal": _signed32(0xFF008080),
        "transparent": TRANSPARENT,
    }

    @staticmethod
    def alpha(color: int) -> int:
        return (int(color) >> 24) & 0xFF

    @staticmethod
    def red(color: int) -> int:
        return (int(color) >> 16) & 0xFF

    @staticmethod
    def green(color: int) -> int:
        return (int(color) >> 8) & 0xFF

    @staticmethod
    def blue(color: int) -> int:
        return int(color) & 0xFF

    @staticmethod
    def rgb(r: int, g: int, b: int) -> int:
        return Color.argb(255, r, g, b)

    @staticmethod
    def argb(a: int, r: int, g: int, b: int) -> int:
        val = ((int(a) & 0xFF) << 24) | ((int(r) & 0xFF) << 16) | ((int(g) & 0xFF) << 8) | (int(b) & 0xFF)
        return _signed32(val)

    @staticmethod
    def parseColor(color_string: str) -> int:
        text = str(color_string or "").strip()
        if text.startswith("#"):
            raw = text[1:]
            if len(raw) == 3:
                raw = "FF" + "".join(ch * 2 for ch in raw)
            elif len(raw) == 4:
                raw = "".join(ch * 2 for ch in raw)
            elif len(raw) == 6:
                raw = "FF" + raw
            elif len(raw) != 8:
                raise ValueError(f"Unknown color: {color_string}")
            return _signed32(int(raw, 16))
        named = Color._NAMED.get(text.lower())
        if named is not None:
            return named
        raise ValueError(f"Unknown color: {color_string}")

    @staticmethod
    def luminance(color: int) -> float:
        def _lin(ch: int) -> float:
            c = ch / 255.0
            return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4

        return 0.2126 * _lin(Color.red(color)) + 0.7152 * _lin(Color.green(color)) + 0.0722 * _lin(Color.blue(color))

    @staticmethod
    def HSVToColor(alpha_or_hsv: Any, hsv: Any = None) -> int:
        import colorsys

        if hsv is None:
            alpha = 255
            h, s, v = alpha_or_hsv[0], alpha_or_hsv[1], alpha_or_hsv[2]
        else:
            alpha = int(alpha_or_hsv)
            h, s, v = hsv[0], hsv[1], hsv[2]
        r, g, b = colorsys.hsv_to_rgb((float(h) % 360.0) / 360.0, max(0.0, min(1.0, float(s))), max(0.0, min(1.0, float(v))))
        return Color.argb(alpha, int(round(r * 255)), int(round(g * 255)), int(round(b * 255)))

    @staticmethod
    def colorToHSV(color: int, hsv: Optional[List[float]] = None) -> List[float]:
        import colorsys

        h, s, v = colorsys.rgb_to_hsv(Color.red(color) / 255.0, Color.green(color) / 255.0, Color.blue(color) / 255.0)
        out = [h * 360.0, s, v]
        if isinstance(hsv, list) and len(hsv) >= 3:
            hsv[0], hsv[1], hsv[2] = out
            return hsv
        return out


class Base64:
    DEFAULT = 0
    NO_PADDING = 1
    NO_WRAP = 2
    CRLF = 4
    URL_SAFE = 8
    NO_CLOSE = 16

    @staticmethod
    def encode(data: Any, flags: int = 0) -> bytes:
        raw = data.encode("utf-8") if isinstance(data, str) else bytes(data)
        encoded = _stdlib_base64.urlsafe_b64encode(raw) if (flags & Base64.URL_SAFE) else _stdlib_base64.b64encode(raw)
        if flags & Base64.NO_PADDING:
            encoded = encoded.rstrip(b"=")
        if not (flags & Base64.NO_WRAP):
            sep = b"\r\n" if (flags & Base64.CRLF) else b"\n"
            chunks = [encoded[i:i + 76] for i in range(0, len(encoded), 76)]
            encoded = (sep.join(chunks) + sep) if chunks else b""
        return encoded

    @staticmethod
    def encodeToString(data: Any, flags: int = 0) -> str:
        return Base64.encode(data, flags).decode("ascii")

    @staticmethod
    def decode(data: Any, flags: int = 0) -> bytes:
        raw = data.encode("ascii") if isinstance(data, str) else bytes(data)
        cleaned = re.sub(rb"\s+", b"", raw)
        pad = (-len(cleaned)) % 4
        if pad:
            cleaned += b"=" * pad
        if flags & Base64.URL_SAFE:
            return _stdlib_base64.urlsafe_b64decode(cleaned)
        return _stdlib_base64.b64decode(cleaned)


class Matcher:
    def __init__(self, compiled: re.Pattern, text: str) -> None:
        self._compiled = compiled
        self._text = str(text)
        self._match: Optional[re.Match] = None
        self._pos = 0

    def matches(self) -> bool:
        self._match = self._compiled.fullmatch(self._text)
        return self._match is not None

    def lookingAt(self) -> bool:
        self._match = self._compiled.match(self._text)
        return self._match is not None

    def find(self, start: Optional[int] = None) -> bool:
        if start is not None:
            self._pos = int(start)
        self._match = self._compiled.search(self._text, self._pos)
        if self._match is None:
            return False
        self._pos = self._match.end() if self._match.end() > self._match.start() else self._match.end() + 1
        return True

    def reset(self, text: Optional[str] = None) -> "Matcher":
        if text is not None:
            self._text = str(text)
        self._match = None
        self._pos = 0
        return self

    def group(self, idx: Any = 0) -> Optional[str]:
        if self._match is None:
            raise ValueError("No match available")
        return self._match.group(idx)

    def groupCount(self) -> int:
        return self._compiled.groups

    def start(self, idx: Any = 0) -> int:
        if self._match is None:
            raise ValueError("No match available")
        return self._match.start(idx)

    def end(self, idx: Any = 0) -> int:
        if self._match is None:
            raise ValueError("No match available")
        return self._match.end(idx)

    def replaceAll(self, replacement: str) -> str:
        return self._compiled.sub(str(replacement), self._text)

    def replaceFirst(self, replacement: str) -> str:
        return self._compiled.sub(str(replacement), self._text, count=1)


class Pattern:
    UNIX_LINES = 1
    CASE_INSENSITIVE = 2
    COMMENTS = 4
    MULTILINE = 8
    LITERAL = 16
    DOTALL = 32
    UNICODE_CASE = 64

    def __init__(self, regex: str, flags: int = 0) -> None:
        self._pattern = str(regex)
        self._java_flags = int(flags or 0)
        py_flags = 0
        if self._java_flags & Pattern.CASE_INSENSITIVE:
            py_flags |= re.IGNORECASE
        if self._java_flags & Pattern.MULTILINE:
            py_flags |= re.MULTILINE
        if self._java_flags & Pattern.DOTALL:
            py_flags |= re.DOTALL
        if self._java_flags & Pattern.COMMENTS:
            py_flags |= re.VERBOSE
        source = re.escape(self._pattern) if (self._java_flags & Pattern.LITERAL) else self._pattern
        self._compiled = re.compile(source, py_flags)

    @classmethod
    def compile(cls, regex: str, flags: int = 0) -> "Pattern":
        return cls(regex, flags)

    @staticmethod
    def quote(text: str) -> str:
        return re.escape(str(text))

    @staticmethod
    def matches(regex: str, text: str) -> bool:
        return Pattern(regex).matcher(text).matches()

    def matcher(self, text: Any) -> Matcher:
        return Matcher(self._compiled, str(text))

    def split(self, text: Any, limit: int = 0) -> List[str]:
        maxsplit = max(0, int(limit) - 1) if limit and limit > 0 else 0
        return self._compiled.split(str(text), maxsplit=maxsplit)

    def pattern(self) -> str:
        return self._pattern

    def flags(self) -> int:
        return self._java_flags

    def __repr__(self) -> str:
        return f"Pattern({self._pattern!r})"


class UUID:
    def __init__(self, raw: Any) -> None:
        self._uuid = raw if isinstance(raw, _stdlib_uuid.UUID) else _stdlib_uuid.UUID(str(raw))

    @classmethod
    def randomUUID(cls) -> "UUID":
        return cls(_stdlib_uuid.uuid4())

    @classmethod
    def fromString(cls, value: str) -> "UUID":
        return cls(_stdlib_uuid.UUID(str(value)))

    @classmethod
    def nameUUIDFromBytes(cls, data: bytes) -> "UUID":
        return cls(_stdlib_uuid.uuid3(_stdlib_uuid.NAMESPACE_DNS, bytes(data).decode("latin1")))

    def getMostSignificantBits(self) -> int:
        val = (self._uuid.int >> 64) & ((1 << 64) - 1)
        return val - (1 << 64) if val >= (1 << 63) else val

    def getLeastSignificantBits(self) -> int:
        val = self._uuid.int & ((1 << 64) - 1)
        return val - (1 << 64) if val >= (1 << 63) else val

    def toString(self) -> str:
        return str(self._uuid)

    def equals(self, other: Any) -> bool:
        return isinstance(other, UUID) and self._uuid == other._uuid

    def hashCode(self) -> int:
        return hash(self._uuid)

    def __eq__(self, other: Any) -> bool:
        return self.equals(other)

    def __hash__(self) -> int:
        return hash(self._uuid)

    def __str__(self) -> str:
        return str(self._uuid)

    def __repr__(self) -> str:
        return f"UUID({str(self._uuid)!r})"


class SpannableStringBuilder:
    def __init__(self, text: Any = "") -> None:
        self._text = str(text) if text is not None else ""
        self._spans: List[Dict[str, Any]] = []

    def append(self, text: Any, what: Any = None, flags: int = 0) -> "SpannableStringBuilder":
        start = len(self._text)
        chunk = str(text) if text is not None else ""
        self._text += chunk
        if what is not None:
            self._spans.append({"what": what, "start": start, "end": len(self._text), "flags": int(flags)})
        return self

    def insert(self, where: int, text: Any) -> "SpannableStringBuilder":
        pos = max(0, min(len(self._text), int(where)))
        chunk = str(text) if text is not None else ""
        self._text = self._text[:pos] + chunk + self._text[pos:]
        shift = len(chunk)
        for sp in self._spans:
            if sp["start"] >= pos:
                sp["start"] += shift
            if sp["end"] >= pos:
                sp["end"] += shift
        return self

    def delete(self, start: int, end: int) -> "SpannableStringBuilder":
        return self.replace(start, end, "")

    def replace(self, start: int, end: int, text: Any) -> "SpannableStringBuilder":
        s = max(0, min(len(self._text), int(start)))
        e = max(s, min(len(self._text), int(end)))
        chunk = str(text) if text is not None else ""
        delta = len(chunk) - (e - s)
        self._text = self._text[:s] + chunk + self._text[e:]
        kept: List[Dict[str, Any]] = []
        for sp in self._spans:
            if sp["end"] <= s:
                kept.append(sp)
            elif sp["start"] >= e:
                sp["start"] += delta
                sp["end"] += delta
                kept.append(sp)
            else:
                new_s = min(sp["start"], s)
                new_e = max(new_s, sp["end"] + delta)
                if new_e > new_s:
                    sp["start"] = new_s
                    sp["end"] = new_e
                    kept.append(sp)
        self._spans = kept
        return self

    def clear(self) -> None:
        self._text = ""
        self._spans.clear()

    def setSpan(self, what: Any, start: int, end: int, flags: int = 0) -> None:
        self.removeSpan(what)
        self._spans.append({"what": what, "start": int(start), "end": int(end), "flags": int(flags)})

    def removeSpan(self, what: Any) -> None:
        self._spans = [sp for sp in self._spans if sp["what"] is not what]

    def getSpans(self, start: int, end: int, kind: Any = None) -> List[Any]:
        s, e = int(start), int(end)
        out: List[Any] = []
        for sp in self._spans:
            if sp["end"] < s or sp["start"] > e:
                continue
            if kind is None or isinstance(sp["what"], kind):
                out.append(sp["what"])
        return out

    def getSpanStart(self, what: Any) -> int:
        for sp in self._spans:
            if sp["what"] is what:
                return sp["start"]
        return -1

    def getSpanEnd(self, what: Any) -> int:
        for sp in self._spans:
            if sp["what"] is what:
                return sp["end"]
        return -1

    def length(self) -> int:
        return len(self._text)

    def charAt(self, index: int) -> str:
        return self._text[int(index)]

    def subSequence(self, start: int, end: int) -> str:
        return self._text[int(start):int(end)]

    def toString(self) -> str:
        return self._text

    def __len__(self) -> int:
        return len(self._text)

    def __str__(self) -> str:
        return self._text

    def __repr__(self) -> str:
        return f"SpannableStringBuilder({self._text!r})"


class TypedValue:
    COMPLEX_UNIT_PX = 0
    COMPLEX_UNIT_DIP = 1
    COMPLEX_UNIT_SP = 2
    COMPLEX_UNIT_PT = 3
    COMPLEX_UNIT_IN = 4
    COMPLEX_UNIT_MM = 5

    @staticmethod
    def applyDimension(unit: int, value: float, metrics: Any = None) -> float:
        val = float(value)
        density = float(getattr(metrics, "density", 1.0) or 1.0) if metrics is not None else dpf2(1.0)
        scaled = float(getattr(metrics, "scaledDensity", density) or density) if metrics is not None else density
        xdpi = float(getattr(metrics, "xdpi", 160.0 * density) or (160.0 * density)) if metrics is not None else (160.0 * density)
        if unit == TypedValue.COMPLEX_UNIT_PX:
            return val
        if unit == TypedValue.COMPLEX_UNIT_DIP:
            return val * density
        if unit == TypedValue.COMPLEX_UNIT_SP:
            return val * scaled
        if unit == TypedValue.COMPLEX_UNIT_PT:
            return val * xdpi * (1.0 / 72.0)
        if unit == TypedValue.COMPLEX_UNIT_IN:
            return val * xdpi
        if unit == TypedValue.COMPLEX_UNIT_MM:
            return val * xdpi * (1.0 / 25.4)
        return 0.0


class Gravity:
    NO_GRAVITY = 0
    AXIS_SPECIFIED = 0x0001
    AXIS_PULL_BEFORE = 0x0002
    AXIS_PULL_AFTER = 0x0004
    AXIS_CLIP = 0x0008
    TOP = 0x30
    BOTTOM = 0x50
    LEFT = 0x03
    RIGHT = 0x05
    CENTER_VERTICAL = 0x10
    FILL_VERTICAL = 0x70
    CENTER_HORIZONTAL = 0x01
    FILL_HORIZONTAL = 0x07
    CENTER = 0x11
    FILL = 0x77
    CLIP_VERTICAL = 0x80
    CLIP_HORIZONTAL = 0x08
    START = 0x00800003
    END = 0x00800005
    HORIZONTAL_GRAVITY_MASK = 0x07
    VERTICAL_GRAVITY_MASK = 0x70


class Rect:
    def __init__(self, left: Any = 0, top: int = 0, right: int = 0, bottom: int = 0) -> None:
        if isinstance(left, Rect):
            self.left, self.top, self.right, self.bottom = left.left, left.top, left.right, left.bottom
        else:
            self.left = int(left)
            self.top = int(top)
            self.right = int(right)
            self.bottom = int(bottom)

    def set(self, left: Any, top: int = 0, right: int = 0, bottom: int = 0) -> None:
        if isinstance(left, Rect):
            self.left, self.top, self.right, self.bottom = left.left, left.top, left.right, left.bottom
        else:
            self.left, self.top, self.right, self.bottom = int(left), int(top), int(right), int(bottom)

    def setEmpty(self) -> None:
        self.left = self.top = self.right = self.bottom = 0

    def isEmpty(self) -> bool:
        return self.left >= self.right or self.top >= self.bottom

    def width(self) -> int:
        return self.right - self.left

    def height(self) -> int:
        return self.bottom - self.top

    def centerX(self) -> int:
        return (self.left + self.right) >> 1

    def centerY(self) -> int:
        return (self.top + self.bottom) >> 1

    def exactCenterX(self) -> float:
        return (self.left + self.right) * 0.5

    def exactCenterY(self) -> float:
        return (self.top + self.bottom) * 0.5

    def offset(self, dx: int, dy: int) -> None:
        self.left += int(dx)
        self.right += int(dx)
        self.top += int(dy)
        self.bottom += int(dy)

    def inset(self, dx: int, dy: int) -> None:
        self.left += int(dx)
        self.top += int(dy)
        self.right -= int(dx)
        self.bottom -= int(dy)

    def contains(self, x: Any, y: int = 0, right: Optional[int] = None, bottom: Optional[int] = None) -> bool:
        if isinstance(x, Rect):
            return self.left <= x.left and self.top <= x.top and self.right >= x.right and self.bottom >= x.bottom
        if right is not None and bottom is not None:
            return self.left <= int(x) and self.top <= int(y) and self.right >= int(right) and self.bottom >= int(bottom)
        return self.left <= int(x) < self.right and self.top <= int(y) < self.bottom

    def intersects(self, left: Any, top: int = 0, right: int = 0, bottom: int = 0) -> bool:
        if isinstance(left, Rect):
            return self.left < left.right and left.left < self.right and self.top < left.bottom and left.top < self.bottom
        return self.left < right and left < self.right and self.top < bottom and top < self.bottom

    def union(self, left: Any, top: int = 0, right: int = 0, bottom: int = 0) -> None:
        if isinstance(left, Rect):
            if left.isEmpty():
                return
            l, t, r, b = left.left, left.top, left.right, left.bottom
        else:
            if left >= right or top >= bottom:
                return
            l, t, r, b = int(left), int(top), int(right), int(bottom)
        if self.isEmpty():
            self.set(l, t, r, b)
        else:
            self.left = min(self.left, l)
            self.top = min(self.top, t)
            self.right = max(self.right, r)
            self.bottom = max(self.bottom, b)

    def equals(self, other: Any) -> bool:
        return isinstance(other, Rect) and (self.left, self.top, self.right, self.bottom) == (other.left, other.top, other.right, other.bottom)

    def __eq__(self, other: Any) -> bool:
        return self.equals(other)

    def __repr__(self) -> str:
        return f"Rect({self.left}, {self.top}, {self.right}, {self.bottom})"


class RectF:
    def __init__(self, left: Any = 0.0, top: float = 0.0, right: float = 0.0, bottom: float = 0.0) -> None:
        if isinstance(left, (Rect, RectF)):
            self.left, self.top, self.right, self.bottom = float(left.left), float(left.top), float(left.right), float(left.bottom)
        else:
            self.left = float(left)
            self.top = float(top)
            self.right = float(right)
            self.bottom = float(bottom)

    def set(self, left: Any, top: float = 0.0, right: float = 0.0, bottom: float = 0.0) -> None:
        if isinstance(left, (Rect, RectF)):
            self.left, self.top, self.right, self.bottom = float(left.left), float(left.top), float(left.right), float(left.bottom)
        else:
            self.left, self.top, self.right, self.bottom = float(left), float(top), float(right), float(bottom)

    def setEmpty(self) -> None:
        self.left = self.top = self.right = self.bottom = 0.0

    def isEmpty(self) -> bool:
        return self.left >= self.right or self.top >= self.bottom

    def width(self) -> float:
        return self.right - self.left

    def height(self) -> float:
        return self.bottom - self.top

    def centerX(self) -> float:
        return (self.left + self.right) * 0.5

    def centerY(self) -> float:
        return (self.top + self.bottom) * 0.5

    def offset(self, dx: float, dy: float) -> None:
        self.left += float(dx)
        self.right += float(dx)
        self.top += float(dy)
        self.bottom += float(dy)

    def inset(self, dx: float, dy: float) -> None:
        self.left += float(dx)
        self.top += float(dy)
        self.right -= float(dx)
        self.bottom -= float(dy)

    def contains(self, x: Any, y: float = 0.0, right: Optional[float] = None, bottom: Optional[float] = None) -> bool:
        if isinstance(x, (Rect, RectF)):
            return self.left <= x.left and self.top <= x.top and self.right >= x.right and self.bottom >= x.bottom
        if right is not None and bottom is not None:
            return self.left <= float(x) and self.top <= float(y) and self.right >= float(right) and self.bottom >= float(bottom)
        return self.left <= float(x) < self.right and self.top <= float(y) < self.bottom

    def equals(self, other: Any) -> bool:
        return isinstance(other, RectF) and (self.left, self.top, self.right, self.bottom) == (other.left, other.top, other.right, other.bottom)

    def __eq__(self, other: Any) -> bool:
        return self.equals(other)

    def __repr__(self) -> str:
        return f"RectF({self.left}, {self.top}, {self.right}, {self.bottom})"


class _SimpleClipItem:
    def __init__(self, text: str) -> None:
        self._text = str(text)

    def getText(self) -> str:
        return self._text

    def toString(self) -> str:
        return self._text


class _SimpleClipData:
    def __init__(self, text: str) -> None:
        self._items = [_SimpleClipItem(text)]

    def getItemCount(self) -> int:
        return len(self._items)

    def getItemAt(self, index: int) -> _SimpleClipItem:
        return self._items[int(index)]

    @classmethod
    def newPlainText(cls, label: Any, text: Any) -> "_SimpleClipData":
        return cls(str(text))


class ClipboardManager:
    def _extract_text(self, clip: Any) -> str:
        if clip is None:
            return ""
        if isinstance(clip, str):
            return clip
        getter = getattr(clip, "getItemAt", None)
        if callable(getter):
            try:
                item = getter(0)
                get_text = getattr(item, "getText", None)
                if callable(get_text):
                    return str(get_text() or "")
            except Exception:
                pass
        return str(clip)

    def setPrimaryClip(self, clip: Any) -> None:
        global _CLIPBOARD_TEXT
        text = self._extract_text(clip)
        with _CLIPBOARD_LOCK:
            _CLIPBOARD_TEXT = text
        copy_to_clipboard(text)

    def getPrimaryClip(self) -> Optional[_SimpleClipData]:
        text = self.getText()
        return _SimpleClipData(text) if text else None

    def hasPrimaryClip(self) -> bool:
        return bool(self.getText())

    def setText(self, text: Any) -> None:
        self.setPrimaryClip(str(text))

    def getText(self) -> str:
        extera = _try_import("_extera")
        paste = getattr(extera, "paste", None) if extera is not None else None
        if callable(paste):
            try:
                val = paste()
                if val is not None:
                    return str(val)
            except Exception:
                pass
        with _CLIPBOARD_LOCK:
            return _CLIPBOARD_TEXT


def _wrap_json_value(val: Any) -> Any:
    if isinstance(val, dict):
        return JSONObject(val)
    if isinstance(val, list):
        return JSONArray(val)
    return val


def _unwrap_json_value(val: Any) -> Any:
    if isinstance(val, JSONObject):
        return val._data
    if isinstance(val, JSONArray):
        return val._data
    if isinstance(val, dict):
        return {str(k): _unwrap_json_value(v) for k, v in val.items()}
    if isinstance(val, list):
        return [_unwrap_json_value(v) for v in val]
    return val


class JSONObject:
    NULL = None

    def __init__(self, source: Any = None) -> None:
        if source is None:
            self._data: Dict[str, Any] = {}
        elif isinstance(source, JSONObject):
            self._data = dict(source._data)
        elif isinstance(source, dict):
            self._data = {str(k): _unwrap_json_value(v) for k, v in source.items()}
        elif isinstance(source, (str, bytes)):
            parsed = json.loads(source)
            if not isinstance(parsed, dict):
                raise ValueError("JSONObject requires a JSON object")
            self._data = parsed
        else:
            raise TypeError(f"Unsupported JSONObject source: {type(source).__name__}")

    def has(self, key: str) -> bool:
        return str(key) in self._data

    def isNull(self, key: str) -> bool:
        k = str(key)
        return k not in self._data or self._data[k] is None

    def get(self, key: str) -> Any:
        k = str(key)
        if k not in self._data:
            raise KeyError(f"No value for {k}")
        return _wrap_json_value(self._data[k])

    def opt(self, key: str, default: Any = None) -> Any:
        k = str(key)
        return _wrap_json_value(self._data[k]) if k in self._data else default

    def getString(self, key: str) -> str:
        val = self.get(key)
        if val is None:
            raise ValueError(f"Null value for {key}")
        return str(val)

    def optString(self, key: str, default: str = "") -> str:
        val = self._data.get(str(key))
        return default if val is None else str(val)

    def getInt(self, key: str) -> int:
        return int(self.get(key))

    def optInt(self, key: str, default: int = 0) -> int:
        try:
            val = self._data.get(str(key))
            return default if val is None else int(val)
        except Exception:
            return default

    def getLong(self, key: str) -> int:
        return self.getInt(key)

    def optLong(self, key: str, default: int = 0) -> int:
        return self.optInt(key, default)

    def getDouble(self, key: str) -> float:
        return float(self.get(key))

    def optDouble(self, key: str, default: float = float("nan")) -> float:
        try:
            val = self._data.get(str(key))
            return default if val is None else float(val)
        except Exception:
            return default

    def getBoolean(self, key: str) -> bool:
        val = self.get(key)
        if isinstance(val, bool):
            return val
        if isinstance(val, str):
            low = val.lower()
            if low == "true":
                return True
            if low == "false":
                return False
        raise ValueError(f"Value for {key} is not a boolean")

    def optBoolean(self, key: str, default: bool = False) -> bool:
        try:
            return self.getBoolean(key)
        except Exception:
            return default

    def getJSONObject(self, key: str) -> "JSONObject":
        val = self.get(key)
        if not isinstance(val, JSONObject):
            raise TypeError(f"Value for {key} is not a JSONObject")
        return val

    def optJSONObject(self, key: str) -> Optional["JSONObject"]:
        val = self._data.get(str(key))
        return JSONObject(val) if isinstance(val, dict) else None

    def getJSONArray(self, key: str) -> "JSONArray":
        val = self.get(key)
        if not isinstance(val, JSONArray):
            raise TypeError(f"Value for {key} is not a JSONArray")
        return val

    def optJSONArray(self, key: str) -> Optional["JSONArray"]:
        val = self._data.get(str(key))
        return JSONArray(val) if isinstance(val, list) else None

    def put(self, key: str, value: Any) -> "JSONObject":
        if value is None:
            self._data.pop(str(key), None)
        else:
            self._data[str(key)] = _unwrap_json_value(value)
        return self

    def remove(self, key: str) -> Any:
        return _wrap_json_value(self._data.pop(str(key), None))

    def keys(self) -> Any:
        return iter(list(self._data.keys()))

    def names(self) -> Optional["JSONArray"]:
        return JSONArray(list(self._data.keys())) if self._data else None

    def length(self) -> int:
        return len(self._data)

    def toString(self, indent: Optional[int] = None) -> str:
        if indent is None:
            return json.dumps(self._data, separators=(",", ":"), ensure_ascii=False)
        return json.dumps(self._data, indent=int(indent), ensure_ascii=False)

    def __len__(self) -> int:
        return len(self._data)

    def __str__(self) -> str:
        return self.toString()

    def __repr__(self) -> str:
        return f"JSONObject({self.toString()})"


class JSONArray:
    def __init__(self, source: Any = None) -> None:
        if source is None:
            self._data: List[Any] = []
        elif isinstance(source, JSONArray):
            self._data = list(source._data)
        elif isinstance(source, (list, tuple)):
            self._data = [_unwrap_json_value(v) for v in source]
        elif isinstance(source, (str, bytes)):
            parsed = json.loads(source)
            if not isinstance(parsed, list):
                raise ValueError("JSONArray requires a JSON array")
            self._data = parsed
        else:
            raise TypeError(f"Unsupported JSONArray source: {type(source).__name__}")

    def length(self) -> int:
        return len(self._data)

    def isNull(self, index: int) -> bool:
        idx = int(index)
        return idx < 0 or idx >= len(self._data) or self._data[idx] is None

    def get(self, index: int) -> Any:
        return _wrap_json_value(self._data[int(index)])

    def opt(self, index: int, default: Any = None) -> Any:
        idx = int(index)
        return _wrap_json_value(self._data[idx]) if 0 <= idx < len(self._data) else default

    def getString(self, index: int) -> str:
        val = self.get(index)
        if val is None:
            raise ValueError(f"Null value at {index}")
        return str(val)

    def optString(self, index: int, default: str = "") -> str:
        val = self.opt(index)
        return default if val is None else str(val)

    def getInt(self, index: int) -> int:
        return int(self.get(index))

    def optInt(self, index: int, default: int = 0) -> int:
        try:
            val = self.opt(index)
            return default if val is None else int(val)
        except Exception:
            return default

    def getDouble(self, index: int) -> float:
        return float(self.get(index))

    def optDouble(self, index: int, default: float = float("nan")) -> float:
        try:
            val = self.opt(index)
            return default if val is None else float(val)
        except Exception:
            return default

    def getBoolean(self, index: int) -> bool:
        val = self.get(index)
        if isinstance(val, bool):
            return val
        raise ValueError(f"Value at {index} is not a boolean")

    def optBoolean(self, index: int, default: bool = False) -> bool:
        try:
            return self.getBoolean(index)
        except Exception:
            return default

    def getJSONObject(self, index: int) -> JSONObject:
        val = self.get(index)
        if not isinstance(val, JSONObject):
            raise TypeError(f"Value at {index} is not a JSONObject")
        return val

    def optJSONObject(self, index: int) -> Optional[JSONObject]:
        val = self.opt(index)
        return val if isinstance(val, JSONObject) else None

    def getJSONArray(self, index: int) -> "JSONArray":
        val = self.get(index)
        if not isinstance(val, JSONArray):
            raise TypeError(f"Value at {index} is not a JSONArray")
        return val

    def optJSONArray(self, index: int) -> Optional["JSONArray"]:
        val = self.opt(index)
        return val if isinstance(val, JSONArray) else None

    def put(self, index_or_value: Any, value: Any = ...) -> "JSONArray":
        if value is ...:
            self._data.append(_unwrap_json_value(index_or_value))
        else:
            idx = int(index_or_value)
            while len(self._data) <= idx:
                self._data.append(None)
            self._data[idx] = _unwrap_json_value(value)
        return self

    def remove(self, index: int) -> Any:
        idx = int(index)
        return _wrap_json_value(self._data.pop(idx)) if 0 <= idx < len(self._data) else None

    def toString(self, indent: Optional[int] = None) -> str:
        if indent is None:
            return json.dumps(self._data, separators=(",", ":"), ensure_ascii=False)
        return json.dumps(self._data, indent=int(indent), ensure_ascii=False)

    def __len__(self) -> int:
        return len(self._data)

    def __iter__(self) -> Any:
        for item in self._data:
            yield _wrap_json_value(item)

    def __str__(self) -> str:
        return self.toString()

    def __repr__(self) -> str:
        return f"JSONArray({self.toString()})"


class ArrayList(list):
    def __init__(self, items: Any = None) -> None:
        if items is None or isinstance(items, int):
            super().__init__()
        else:
            super().__init__(items)

    def add(self, index_or_item: Any, item: Any = ...) -> bool:
        if item is ...:
            self.append(index_or_item)
        else:
            self.insert(int(index_or_item), item)
        return True

    def addAll(self, items: Any) -> bool:
        if not items:
            return False
        self.extend(items)
        return True

    def get(self, index: int) -> Any:
        return self[int(index)]

    def set(self, index: int, value: Any) -> Any:
        idx = int(index)
        prev = self[idx]
        self[idx] = value
        return prev

    def remove(self, item_or_index: Any) -> Any:
        if isinstance(item_or_index, int) and not isinstance(item_or_index, bool) and 0 <= item_or_index < len(self):
            return self.pop(item_or_index)
        try:
            super().remove(item_or_index)
            return True
        except ValueError:
            return False

    def size(self) -> int:
        return len(self)

    def isEmpty(self) -> bool:
        return len(self) == 0

    def contains(self, item: Any) -> bool:
        return item in self

    def indexOf(self, item: Any) -> int:
        try:
            return self.index(item)
        except ValueError:
            return -1

    def lastIndexOf(self, item: Any) -> int:
        for idx in range(len(self) - 1, -1, -1):
            if self[idx] == item:
                return idx
        return -1

    def subList(self, start: int, end: int) -> "ArrayList":
        return ArrayList(self[int(start):int(end)])

    def toArray(self, dest: Any = None) -> List[Any]:
        return list(self)

    def clone(self) -> "ArrayList":
        return ArrayList(self)

    def iterator(self) -> Any:
        return iter(self)


class HashMap(dict):
    def __init__(self, mapping: Any = None, **kwargs: Any) -> None:
        if mapping is None or isinstance(mapping, int):
            super().__init__(**kwargs)
        else:
            super().__init__(mapping, **kwargs)

    def put(self, key: Any, value: Any) -> Any:
        prev = self.get(key)
        self[key] = value
        return prev

    def putAll(self, other: Any) -> None:
        if other:
            self.update(other)

    def putIfAbsent(self, key: Any, value: Any) -> Any:
        if key not in self or self[key] is None:
            prev = self.get(key)
            self[key] = value
            return prev
        return self[key]

    def getOrDefault(self, key: Any, default: Any = None) -> Any:
        return self.get(key, default)

    def containsKey(self, key: Any) -> bool:
        return key in self

    def containsValue(self, value: Any) -> bool:
        return value in self.values()

    def remove(self, key: Any) -> Any:
        return self.pop(key, None)

    def replace(self, key: Any, value: Any) -> Any:
        if key in self:
            prev = self[key]
            self[key] = value
            return prev
        return None

    def size(self) -> int:
        return len(self)

    def isEmpty(self) -> bool:
        return len(self) == 0

    def keySet(self) -> "HashSet":
        return HashSet(self.keys())

    def entrySet(self) -> List[Any]:
        return list(self.items())

    def clone(self) -> "HashMap":
        return HashMap(self)


class LinkedHashMap(HashMap):
    """Insertion-ordered map (Python 3.7+ dict preserves insertion order)."""

    def keySet(self) -> List[Any]:
        return list(self.keys())

    def clone(self) -> "LinkedHashMap":
        return LinkedHashMap(self)


class HashSet(set):
    def __init__(self, items: Any = None) -> None:
        if items is None or isinstance(items, int):
            super().__init__()
        else:
            super().__init__(items)

    def add(self, item: Any) -> bool:
        present = item in self
        super().add(item)
        return not present

    def addAll(self, items: Any) -> bool:
        before = len(self)
        if items:
            self.update(items)
        return len(self) > before

    def remove(self, item: Any) -> bool:
        if item in self:
            self.discard(item)
            return True
        return False

    def contains(self, item: Any) -> bool:
        return item in self

    def size(self) -> int:
        return len(self)

    def isEmpty(self) -> bool:
        return len(self) == 0

    def toArray(self) -> List[Any]:
        return list(self)

    def clone(self) -> "HashSet":
        return HashSet(self)


class Locale:
    US: "Locale"
    UK: "Locale"
    ENGLISH: "Locale"
    ROOT: "Locale"

    def __init__(self, language: str = "en", country: str = "", variant: str = "") -> None:
        self._language = str(language or "").lower()
        self._country = str(country or "").upper()
        self._variant = str(variant or "")

    @classmethod
    def getDefault(cls) -> "Locale":
        exd_java = _try_import("exd_java")
        if exd_java is not None:
            lang_fn = getattr(exd_java, "language", None)
            if callable(lang_fn):
                try:
                    code = str(lang_fn() or "en")
                    return cls(code)
                except Exception:
                    pass
        return cls("en", "US")

    def getLanguage(self) -> str:
        return self._language

    def getCountry(self) -> str:
        return self._country

    def getVariant(self) -> str:
        return self._variant

    def getDisplayName(self) -> str:
        return self.toLanguageTag()

    def toLanguageTag(self) -> str:
        return f"{self._language}-{self._country}" if self._country else self._language

    def toString(self) -> str:
        parts = [p for p in (self._language, self._country, self._variant) if p]
        return "_".join(parts)

    def __str__(self) -> str:
        return self.toString()

    def __repr__(self) -> str:
        return f"Locale({self._language!r}, {self._country!r})"


Locale.US = Locale("en", "US")
Locale.UK = Locale("en", "GB")
Locale.ENGLISH = Locale("en")
Locale.ROOT = Locale("")


_JAVA_DATE_TOKENS = (
    ("yyyy", "%Y"),
    ("yy", "%y"),
    ("MMMM", "%B"),
    ("MMM", "%b"),
    ("MM", "%m"),
    ("M", "%m"),
    ("dd", "%d"),
    ("d", "%d"),
    ("HH", "%H"),
    ("H", "%H"),
    ("hh", "%I"),
    ("h", "%I"),
    ("mm", "%M"),
    ("ss", "%S"),
    ("SSS", "%f"),
    ("EEEE", "%A"),
    ("EEE", "%a"),
    ("a", "%p"),
    ("Z", "%z"),
)


def _java_date_to_strftime(pattern: str) -> str:
    out: List[str] = []
    idx = 0
    length = len(pattern)
    while idx < length:
        ch = pattern[idx]
        if ch == "'":
            idx += 1
            if idx < length and pattern[idx] == "'":
                out.append("'")
                idx += 1
                continue
            while idx < length and pattern[idx] != "'":
                out.append(pattern[idx].replace("%", "%%"))
                idx += 1
            idx += 1
            continue
        matched = False
        for token, fmt in _JAVA_DATE_TOKENS:
            if pattern.startswith(token, idx):
                out.append(fmt)
                idx += len(token)
                matched = True
                break
        if not matched:
            out.append(ch.replace("%", "%%"))
            idx += 1
    return "".join(out)


class SimpleDateFormat:
    def __init__(self, pattern: str = "yyyy-MM-dd HH:mm:ss", locale: Any = None) -> None:
        self._pattern = str(pattern)
        self._strftime = _java_date_to_strftime(self._pattern)
        self._locale = locale or Locale.getDefault()
        self._tz: Any = None

    def applyPattern(self, pattern: str) -> None:
        self._pattern = str(pattern)
        self._strftime = _java_date_to_strftime(self._pattern)

    def toPattern(self) -> str:
        return self._pattern

    def setTimeZone(self, tz: Any) -> None:
        self._tz = tz

    def getTimeZone(self) -> Any:
        return self._tz

    def _to_datetime(self, value: Any) -> datetime.datetime:
        if isinstance(value, datetime.datetime):
            return value
        if isinstance(value, (int, float)):
            return datetime.datetime.fromtimestamp(float(value) / 1000.0 if abs(value) > 1e11 else float(value))
        get_time = getattr(value, "getTime", None)
        if callable(get_time):
            ms = float(get_time())
            return datetime.datetime.fromtimestamp(ms / 1000.0)
        raise TypeError(f"Unsupported date value: {type(value).__name__}")

    def format(self, value: Any) -> str:
        dt = self._to_datetime(value)
        result = dt.strftime(self._strftime)
        if "SSS" in self._pattern:
            result = result.replace(f"{dt.microsecond:06d}", f"{dt.microsecond // 1000:03d}", 1)
        return result

    def parse(self, text: str) -> datetime.datetime:
        parse_fmt = self._strftime.replace("%f", "%f")
        return datetime.datetime.strptime(str(text), parse_fmt)


def resolve_class_adapter(fqn: str, fallback: Any = None) -> Any:
    """Return real exd_java host class if available, else the supplied Desktop adapter."""
    found = _lookup_java(str(fqn))
    if found is not None:
        return found
    return fallback


# ----------------------------------------------------------------------
# TLRPC / Client / Hook / Path / Menu adapters
# ----------------------------------------------------------------------

class _TLProxyObject:
    def __init__(self, constructor_name: str, **kwargs: Any) -> None:
        self._constructor_name = constructor_name
        for k, v in kwargs.items():
            setattr(self, k, v)

    def __repr__(self) -> str:
        attrs = {k: v for k, v in self.__dict__.items() if not k.startswith("_")}
        return f"TLRPC.{self._constructor_name}({attrs})"


class _TLRPCNamespace:
    """Lazy TLRPC namespace backed by Desktop tl_runtime."""

    def __getattr__(self, name: str) -> Any:
        tl = _try_import("tl_runtime")
        if tl is not None:
            lookup = getattr(tl, "lookup", None)
            if callable(lookup):
                try:
                    found = lookup(name)
                    if found is not None:
                        return found
                except Exception:
                    pass
            if hasattr(tl, name):
                return getattr(tl, name)
        return lambda **kwargs: _TLProxyObject(name, **kwargs)


TLRPC = _TLRPCNamespace()


def make_tl_object(name: str, **kwargs: Any) -> Any:
    short = name.rsplit(".", 1)[-1].rsplit("$", 1)[-1]
    factory = getattr(TLRPC, short)
    return factory(**kwargs)


def send_message(params: Any, *args: Any, **kwargs: Any) -> Any:
    fn = _try_attr("client_utils", "send_message")
    if callable(fn):
        try:
            return fn(params, *args, **kwargs)
        except Exception:
            pass
    return {"dispatched": "send_message", "params": params}


def send_text(peer: Any, text: str = "", *args: Any, **kwargs: Any) -> Any:
    fn = _try_attr("client_utils", "send_text")
    if callable(fn):
        try:
            return fn(peer, text, *args, **kwargs)
        except Exception:
            pass
    return {"dispatched": "send_text", "peer": peer, "text": text}


def edit_message(message_obj: Any, text: Any = None, *args: Any, **kwargs: Any) -> Any:
    fn = _try_attr("client_utils", "edit_message")
    if callable(fn):
        try:
            return fn(message_obj, text, *args, **kwargs)
        except Exception:
            pass
    return None


def send_request(request: Any, callback: Any = None, *args: Any, **kwargs: Any) -> Any:
    fn = _try_attr("client_utils", "send_request")
    if callable(fn):
        try:
            return fn(request, callback, *args, **kwargs)
        except Exception:
            pass
    return 0


def run_on_queue(fn: Callable[..., Any], queue_name: str = "pluginsQueue", delay: int = 0, **kwargs: Any) -> Any:
    host_fn = _try_attr("client_utils", "run_on_queue")
    if callable(host_fn):
        try:
            return host_fn(fn, queue_name, delay, **kwargs)
        except Exception:
            pass
    if delay:
        time.sleep(delay / 1000.0)
    return fn()


def get_messages_controller(account: Any = None) -> Any:
    fn = _try_attr("client_utils", "get_messages_controller")
    return fn(account) if callable(fn) else None


def get_connections_manager(account: Any = None) -> Any:
    fn = _try_attr("client_utils", "get_connections_manager")
    return fn(account) if callable(fn) else None


def get_user_config(account: Any = None) -> Any:
    fn = _try_attr("client_utils", "get_user_config")
    return fn(account) if callable(fn) else None


def get_account_instance(account: Any = None) -> Any:
    fn = _try_attr("client_utils", "get_account_instance")
    return fn(account) if callable(fn) else None


def get_current_dialog_id() -> int:
    fn = _try_attr("client_utils", "get_current_dialog_id")
    if callable(fn):
        try:
            return int(fn())
        except Exception:
            pass
    return 0


def find_class(class_name: str, *args: Any, **kwargs: Any) -> Any:
    fn = _try_attr("hook_utils", "find_class")
    if callable(fn):
        try:
            return fn(class_name, *args, **kwargs)
        except Exception:
            pass
    return _lookup_java(str(class_name))


def get_field(obj: Any, field_name: str) -> Any:
    fn = _try_attr("hook_utils", "get_field")
    if callable(fn):
        try:
            return fn(obj, field_name)
        except Exception:
            pass
    return getattr(obj, field_name, None)


def set_field(obj: Any, field_name: str, value: Any) -> bool:
    fn = _try_attr("hook_utils", "set_field")
    if callable(fn):
        try:
            return bool(fn(obj, field_name, value))
        except Exception:
            pass
    try:
        setattr(obj, field_name, value)
        return True
    except Exception:
        return False


def map_android_path(path: str, plugin_id: str = "default") -> str:
    fn = _try_attr("exd_runtime", "map_path")
    if callable(fn):
        try:
            return str(fn(plugin_id, path))
        except Exception:
            pass
    text = str(path).replace("\\", "/")
    for prefix in (
        "/storage/emulated/0/Android/data/",
        "/storage/emulated/0/",
        "/storage/self/primary/",
        "/data/user/0/",
        "/data/data/",
        "/mnt/sdcard/",
        "/sdcard/",
    ):
        if text.lower().startswith(prefix.lower()):
            rel = text[len(prefix):].lstrip("/")
            return os.path.join(".molten_data", str(plugin_id), "android", *rel.split("/"))
    return str(path)


@dataclass
class _FallbackMenuItemData:
    menu_type: Any
    text: str
    on_click: Any
    item_id: Optional[str] = None
    icon: Optional[str] = None
    subtext: Optional[str] = None
    condition: Optional[str] = None
    priority: int = 0


def make_menu_item(*args: Any, **kwargs: Any) -> Any:
    cls = _try_attr("base_plugin", "MenuItemData")
    if cls is not None:
        try:
            return cls(*args, **kwargs)
        except Exception:
            pass
    return _FallbackMenuItemData(*args, **kwargs)


class _UnsupportedSymbol:
    """Safe placeholder returned when an Android-only API is referenced on Desktop."""

    def __init__(self, symbol: str) -> None:
        self._symbol = symbol

    def __call__(self, *args: Any, **kwargs: Any) -> Any:
        log_message(f"Unsupported Android symbol called on Desktop: {self._symbol}")
        return None

    def __getattr__(self, item: str) -> Any:
        if item.startswith("__") and item.endswith("__"):
            raise AttributeError(item)
        return _UnsupportedSymbol(f"{self._symbol}.{item}")

    def __bool__(self) -> bool:
        return False

    def __repr__(self) -> str:
        return f"<UnsupportedAndroidSymbol {self._symbol!r}>"


def unsupported_symbol(symbol: str) -> _UnsupportedSymbol:
    return _UnsupportedSymbol(symbol)


def unsupported_call(symbol: str, *args: Any, **kwargs: Any) -> None:
    log_message(f"Unsupported Android command ignored on Desktop: {symbol}")
    return None


def resolve_adapter(name: str) -> Optional[Callable[..., Any]]:
    return _ADAPTERS.get(name)


_ADAPTERS: Dict[str, Callable[..., Any]] = {
    "get_shared_preferences": get_shared_preferences,
    "show_toast": show_toast,
    "bulletin_info": bulletin_info,
    "bulletin_error": bulletin_error,
    "bulletin_success": bulletin_success,
    "create_alert_dialog": create_alert_dialog,
    "run_on_ui_thread": run_on_ui_thread,
    "post_handler": post_handler,
    "dp": dp,
    "dpf2": dpf2,
    "copy_to_clipboard": copy_to_clipboard,
    "get_context": get_context,
    "log": log_message,
    "log_d": log_d,
    "make_tl_object": make_tl_object,
    "send_message": send_message,
    "send_text": send_text,
    "edit_message": edit_message,
    "send_request": send_request,
    "run_on_queue": run_on_queue,
    "get_messages_controller": get_messages_controller,
    "get_connections_manager": get_connections_manager,
    "get_user_config": get_user_config,
    "get_account_instance": get_account_instance,
    "get_current_dialog_id": get_current_dialog_id,
    "find_class": find_class,
    "get_field": get_field,
    "set_field": set_field,
    "map_android_path": map_android_path,
    "make_menu_item": make_menu_item,
    "open_url": Browser.openUrl,
    "get_string": LocaleController.getString,
    "unsupported_call": unsupported_call,
    "Color": Color,
    "Base64": Base64,
    "Pattern": Pattern,
    "Matcher": Matcher,
    "UUID": UUID,
    "SpannableStringBuilder": SpannableStringBuilder,
    "TypedValue": TypedValue,
    "Gravity": Gravity,
    "Rect": Rect,
    "RectF": RectF,
    "ClipboardManager": ClipboardManager,
    "JSONObject": JSONObject,
    "JSONArray": JSONArray,
    "ArrayList": ArrayList,
    "HashMap": HashMap,
    "HashSet": HashSet,
    "LinkedHashMap": LinkedHashMap,
    "Locale": Locale,
    "SimpleDateFormat": SimpleDateFormat,
}

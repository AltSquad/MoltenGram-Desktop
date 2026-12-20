"""Desktop runtime adapters for Android plugin classes and commands.

All imports of Desktop host modules are performed lazily so MoltenHook works
both inside the full MoltenGram-Desktop runtime and in standalone CLI/test
environments.
"""

from __future__ import annotations

from dataclasses import dataclass
import importlib
import os
import sys
import threading
import time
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
    fn = _try_attr("android_utils", "dp")
    if callable(fn):
        try:
            return int(fn(value))
        except Exception:
            pass
    return int(value)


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
    def getString(key: Any, res_id: Any = None) -> str:
        return str(key)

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
    def openUrl(context: Any, url: Any, *args: Any, **kwargs: Any) -> bool:
        log_message(f"Browser.openUrl: {url}")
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
    "unsupported_call": unsupported_call,
}

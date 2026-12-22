from typing import Any, Callable, Optional
import threading

import _extera


def _icon_name(icon: Any) -> str:
    if isinstance(icon, str):
        return icon.strip().lower()
    return ""


def _show(
    text: str,
    subtitle: str = "",
    button_text: str = "",
    duration: Optional[int] = None,
    icon: str = "",
    on_click: Optional[Callable[[], Any]] = None,
) -> None:
    text_s = str(text or "")
    subtitle_s = str(subtitle or "")
    button_s = str(button_text or "")
    icon_s = str(icon or "")
    duration_ms = max(0, int(duration or 0))
    native_ex = getattr(_extera, "toast_ex", None)
    if callable(native_ex):
        callback_id = ""
        if callable(on_click):
            try:
                import extera_host
                callback_id = extera_host.register_toast_callback(
                    on_click,
                    duration_ms=duration_ms,
                )
            except Exception:
                callback_id = ""
        native_ex(text_s, subtitle_s, button_s, duration_ms, icon_s, callback_id)
        return
    combined = text_s + (": " + subtitle_s if subtitle_s else "")
    _extera.toast(combined)


class BulletinHelper:
    DURATION_SHORT = 1500
    DURATION_LONG = 2750
    DURATION_PROLONG = 5000

    @staticmethod
    def show_info(message: str, fragment: Any = None, *args,
                  duration: Optional[int] = None, **kwargs):
        _show(
            text=str(message),
            subtitle=str(kwargs.get("subtitle") or ""),
            button_text=str(kwargs.get("button_text") or ""),
            duration=duration,
            icon=_icon_name(kwargs.get("icon")) or "info",
            on_click=kwargs.get("on_click"),
        )

    @staticmethod
    def show_error(message: str, fragment: Any = None, *args,
                   duration: Optional[int] = None, **kwargs):
        _show(
            text=str(message),
            subtitle=str(kwargs.get("subtitle") or ""),
            button_text=str(kwargs.get("button_text") or ""),
            duration=duration,
            icon=_icon_name(kwargs.get("icon")) or "error",
            on_click=kwargs.get("on_click"),
        )

    @staticmethod
    def show_success(message: str, fragment: Any = None, *args,
                     duration: Optional[int] = None, **kwargs):
        _show(
            text=str(message),
            subtitle=str(kwargs.get("subtitle") or ""),
            button_text=str(kwargs.get("button_text") or ""),
            duration=duration,
            icon=_icon_name(kwargs.get("icon")) or "success",
            on_click=kwargs.get("on_click"),
        )

    @staticmethod
    def show_simple(text: str, icon: Any = None, fragment: Any = None,
                    duration: Optional[int] = None, *args, **kwargs):
        _show(
            text=str(text),
            subtitle=str(kwargs.get("subtitle") or ""),
            button_text=str(kwargs.get("button_text") or ""),
            duration=duration,
            icon=_icon_name(icon),
            on_click=kwargs.get("on_click"),
        )

    @staticmethod
    def show_two_line(title: str, subtitle: str, icon: Any = None,
                      fragment: Any = None, duration: Optional[int] = None,
                      *args, **kwargs):
        _show(
            text=str(title),
            subtitle=str(subtitle or ""),
            button_text=str(kwargs.get("button_text") or ""),
            duration=duration,
            icon=_icon_name(icon),
            on_click=kwargs.get("on_click"),
        )

    @staticmethod
    def show_with_button(text: str, icon: Any = None, button_text: str = "",
                         on_click: Optional[Callable] = None, fragment: Any = None,
                         duration: Optional[int] = None, *args, **kwargs):
        _show(
            text=str(text),
            subtitle=str(kwargs.get("subtitle") or ""),
            button_text=str(button_text or ""),
            duration=duration,
            icon=_icon_name(icon),
            on_click=on_click,
        )

    @staticmethod
    def show_undo(text: str, on_undo: Optional[Callable] = None,
                  on_action: Optional[Callable] = None, subtitle: Optional[str] = None,
                  fragment: Any = None, *args, duration: Optional[int] = None, **kwargs):
        duration_ms = int(duration) if duration else BulletinHelper.DURATION_PROLONG
        button_text = str(kwargs.get("button_text") or ("Undo" if callable(on_undo) else ""))
        state_lock = threading.Lock()
        undone = [False]
        timer_ref = [None]
        owner = ""
        try:
            import extera_host
            owner = extera_host.owner_now()
        except Exception:
            owner = ""

        def handle_undo():
            with state_lock:
                if undone[0]:
                    return
                undone[0] = True
                timer = timer_ref[0]
                timer_ref[0] = None
            if timer is not None:
                timer.cancel()
            if callable(on_undo):
                from android_utils import safe_call
                safe_call(on_undo)

        if callable(on_action):
            def run_action():
                with state_lock:
                    if undone[0]:
                        return
                    timer_ref[0] = None
                try:
                    import extera_host
                    if owner and owner != "<unknown>" and owner not in extera_host._records:
                        return
                    from android_utils import run_on_ui_thread, safe_call

                    def invoke():
                        with extera_host.owner_scope(owner):
                            safe_call(on_action)

                    run_on_ui_thread(invoke)
                except Exception:
                    from android_utils import run_on_ui_thread, safe_call
                    run_on_ui_thread(lambda: safe_call(on_action))

            timer = threading.Timer(max(0.5, duration_ms / 1000.0), run_action)
            timer.daemon = True
            timer_ref[0] = timer
            timer.start()

        _show(
            text=str(text),
            subtitle=str(subtitle or ""),
            button_text=button_text,
            duration=duration_ms,
            icon=_icon_name(kwargs.get("icon")) or "info",
            on_click=handle_undo if callable(on_undo) else None,
        )

    @staticmethod
    def show_copied_to_clipboard(fragment: Any = None, *args,
                                 duration: Optional[int] = None, **kwargs):
        _show(text="Copied to clipboard", duration=duration, icon="copy")

    @staticmethod
    def show_link_copied(fragment: Any = None, *args,
                         duration: Optional[int] = None, **kwargs):
        _show(text="Link copied to clipboard", duration=duration, icon="copy")

    @staticmethod
    def show_file_saved_to_gallery(fragment: Any = None, *args,
                                   duration: Optional[int] = None, **kwargs):
        _show(text="Saved to gallery", duration=duration, icon="saved")

    @staticmethod
    def show_file_saved_to_downloads(file_type: str = "DOCUMENT", amount: int = 1,
                                     fragment: Any = None, *args,
                                     duration: Optional[int] = None, **kwargs):
        count = int(amount or 1)
        kind = str(file_type or "DOCUMENT").strip().lower()
        if count > 1:
            message = f"Saved {count} files to downloads"
        elif kind and kind != "document":
            message = f"Saved {kind} to downloads"
        else:
            message = "Saved to downloads"
        _show(text=message, duration=duration, icon="saved")


from android_utils import R

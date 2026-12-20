"""Deterministic Android-to-Desktop command and class registry for MoltenHook."""

from __future__ import annotations

from dataclasses import dataclass
import threading
from typing import Dict, List, Optional, Tuple


@dataclass(frozen=True)
class CommandMapping:
    """A single mapping rule from an Android symbol to a Desktop target."""

    android_symbol: str
    desktop_target: str
    kind: str = "class"
    status: str = "mapped"
    adapter: str = ""
    note: str = ""


@dataclass(frozen=True)
class _PrefixRule:
    android_prefix: str
    desktop_prefix: str
    kind: str
    status: str
    adapter: str
    note: str


class CommandRegistry:
    """Maps Android Telegram / Xposed / SDK symbols onto Desktop SDK targets."""

    def __init__(self) -> None:
        self._exact: Dict[str, CommandMapping] = {}
        self._prefixes: List[_PrefixRule] = []
        self._prefixes_sorted = True

    def register(
        self,
        android_symbol: str,
        desktop_target: str,
        *,
        kind: str = "class",
        status: str = "mapped",
        adapter: str = "",
        note: str = "",
    ) -> None:
        self._exact[android_symbol] = CommandMapping(
            android_symbol=android_symbol,
            desktop_target=desktop_target,
            kind=kind,
            status=status,
            adapter=adapter,
            note=note,
        )

    def register_prefix(
        self,
        android_prefix: str,
        desktop_prefix: str,
        *,
        kind: str = "class",
        status: str = "adapted",
        adapter: str = "",
        note: str = "",
    ) -> None:
        self._prefixes.append(
            _PrefixRule(
                android_prefix=android_prefix,
                desktop_prefix=desktop_prefix,
                kind=kind,
                status=status,
                adapter=adapter,
                note=note,
            )
        )
        self._prefixes_sorted = False

    def _ensure_sorted(self) -> None:
        if not self._prefixes_sorted:
            self._prefixes.sort(key=lambda rule: (-len(rule.android_prefix), rule.android_prefix))
            self._prefixes_sorted = True

    def resolve(self, android_symbol: str) -> Optional[CommandMapping]:
        """Resolve an exact symbol or the longest matching namespace prefix."""
        if not android_symbol:
            return None
        key = str(android_symbol).strip()
        if not key:
            return None
        exact = self._exact.get(key)
        if exact is not None:
            return exact

        self._ensure_sorted()
        for rule in self._prefixes:
            if key.startswith(rule.android_prefix):
                suffix = key[len(rule.android_prefix):]
                target = rule.desktop_prefix
                if suffix:
                    if target.endswith(".") or target.endswith("/"):
                        target = target + suffix
                    elif rule.desktop_prefix == "tl_runtime" and rule.android_prefix.endswith("TLRPC."):
                        target = f"tl_runtime.{suffix}"
                    elif rule.status == "unsupported":
                        target = rule.desktop_prefix
                    else:
                        target = f"{target}.{suffix}"
                return CommandMapping(
                    android_symbol=key,
                    desktop_target=target,
                    kind=rule.kind,
                    status=rule.status,
                    adapter=rule.adapter,
                    note=rule.note,
                )
        return None

    def resolve_class(self, android_class: str) -> Optional[str]:
        """Return the mapped Desktop target for an Android class name, or None."""
        mapping = self.resolve(android_class)
        if mapping is None or mapping.status == "unsupported":
            return None
        return mapping.desktop_target

    def all_mappings(self) -> List[CommandMapping]:
        return [self._exact[k] for k in sorted(self._exact)]

    def prefix_rules(self) -> List[Tuple[str, str, str, str]]:
        self._ensure_sorted()
        return [
            (r.android_prefix, r.desktop_prefix, r.kind, r.status)
            for r in self._prefixes
        ]

    def summary(self) -> Dict[str, object]:
        by_status: Dict[str, int] = {"mapped": 0, "adapted": 0, "unsupported": 0}
        by_namespace: Dict[str, int] = {}
        for m in self._exact.values():
            by_status[m.status] = by_status.get(m.status, 0) + 1
            ns = ".".join(m.android_symbol.split(".")[:2]) if "." in m.android_symbol else m.android_symbol
            by_namespace[ns] = by_namespace.get(ns, 0) + 1
        return {
            "exact_count": len(self._exact),
            "prefix_count": len(self._prefixes),
            "by_status": by_status,
            "by_namespace": dict(sorted(by_namespace.items())),
        }


def _populate_default_registry(reg: CommandRegistry) -> None:
    # ------------------------------------------------------------------
    # org.telegram.messenger.*
    # ------------------------------------------------------------------
    reg.register(
        "org.telegram.messenger.MessagesController",
        "tgnet_bridge.MessagesController",
        kind="class",
        status="mapped",
        adapter="get_messages_controller",
    )
    reg.register(
        "org.telegram.messenger.UserConfig",
        "tgnet_bridge.UserConfig",
        kind="class",
        status="mapped",
        adapter="get_user_config",
    )
    reg.register(
        "org.telegram.messenger.SendMessagesHelper",
        "exd_android.SendMessagesHelper",
        kind="class",
        status="mapped",
        adapter="send_message",
    )
    reg.register(
        "org.telegram.messenger.SendMessagesHelper$SendMessageParams",
        "exd_android.SendMessageParams",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.NotificationCenter",
        "exd_android.NotificationCenter",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.NotificationCenter$NotificationCenterDelegate",
        "exd_android.NotificationCenterDelegate",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.FileLoader",
        "exd_android.FileLoader",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.DispatchQueue",
        "client_utils.run_on_queue",
        kind="class",
        status="adapted",
        adapter="run_on_queue",
        note="DispatchQueue mapped to Desktop plugin dispatch queue.",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities",
        "molten_hook.adapters.AndroidUtilities",
        kind="class",
        status="adapted",
        adapter="run_on_ui_thread",
        note="Bridges runOnUIThread, dp, clipboard, and files dir helpers.",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.runOnUIThread",
        "android_utils.run_on_ui_thread",
        kind="command",
        status="mapped",
        adapter="run_on_ui_thread",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.dp",
        "android_utils.dp",
        kind="command",
        status="mapped",
        adapter="dp",
    )
    reg.register(
        "org.telegram.messenger.ApplicationLoader",
        "molten_hook.adapters.ApplicationLoader",
        kind="class",
        status="adapted",
        note="Provides applicationContext and handler bridge on Desktop.",
    )
    reg.register(
        "org.telegram.messenger.LocaleController",
        "molten_hook.adapters.LocaleController",
        kind="class",
        status="adapted",
        note="Provides string lookup and locale helpers on Desktop.",
    )
    reg.register(
        "org.telegram.messenger.MessageObject",
        "molten_hook.adapters.MessageObject",
        kind="class",
        status="adapted",
        note="Wraps message payload fields used by chat hooks.",
    )
    reg.register(
        "org.telegram.messenger.AccountInstance",
        "client_utils.get_account_instance",
        kind="class",
        status="mapped",
        adapter="get_account_instance",
    )
    reg.register(
        "org.telegram.messenger.MediaController",
        "client_utils.get_media_controller",
        kind="class",
        status="adapted",
        note="Routes media controller queries through Desktop client_utils.",
    )
    reg.register(
        "org.telegram.messenger.NotificationsController",
        "client_utils.get_notifications_controller",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.ContactsController",
        "client_utils.get_contacts_controller",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.MessagesStorage",
        "client_utils.get_messages_storage",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.MediaDataController",
        "client_utils.get_media_data_controller",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.DownloadController",
        "client_utils.get_download_controller",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.LocationController",
        "client_utils.get_location_controller",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.SecretChatHelper",
        "client_utils.get_secret_chat_helper",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.Utilities",
        "molten_hook.adapters.AndroidUtilities",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.browser.Browser",
        "molten_hook.adapters.Browser",
        kind="class",
        status="adapted",
    )
    reg.register_prefix(
        "org.telegram.messenger.",
        "molten_hook.adapters",
        kind="class",
        status="adapted",
        note="Resolved lazily through Desktop compatibility shims.",
    )

    # ------------------------------------------------------------------
    # org.telegram.tgnet.* and TLRPC
    # ------------------------------------------------------------------
    reg.register(
        "org.telegram.tgnet.ConnectionsManager",
        "tgnet_bridge.ConnectionsManager",
        kind="class",
        status="mapped",
        adapter="get_connections_manager",
    )
    reg.register(
        "org.telegram.tgnet.RequestDelegate",
        "tgnet_bridge.RequestDelegate",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.tgnet.TLObject",
        "tl_runtime.TLObject",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.tgnet.TLRPC",
        "molten_hook.adapters.TLRPC",
        kind="class",
        status="adapted",
        adapter="make_tl_object",
        note="Dynamic TL constructor namespace backed by tl_runtime.",
    )
    reg.register(
        "org.telegram.tgnet.TLRPC.TL_error",
        "tl_runtime.TL_error",
        kind="class",
        status="mapped",
    )
    reg.register_prefix(
        "org.telegram.tgnet.TLRPC.",
        "tl_runtime.",
        kind="class",
        status="adapted",
        adapter="make_tl_object",
        note="TL constructor resolved via Desktop tl_runtime.",
    )
    reg.register_prefix(
        "org.telegram.tgnet.TLRPC$",
        "tl_runtime.",
        kind="class",
        status="adapted",
        adapter="make_tl_object",
        note="TL constructor resolved via Desktop tl_runtime.",
    )
    reg.register_prefix(
        "org.telegram.tgnet.",
        "tgnet_bridge.",
        kind="class",
        status="adapted",
    )

    # ------------------------------------------------------------------
    # org.telegram.ui.*
    # ------------------------------------------------------------------
    reg.register("org.telegram.ui.ChatActivity", "tgnet_bridge.ChatActivity", kind="class", status="mapped")
    reg.register("org.telegram.ui.ProfileActivity", "tgnet_bridge.ProfileActivity", kind="class", status="mapped")
    reg.register("org.telegram.ui.DialogsActivity", "tgnet_bridge.DialogsActivity", kind="class", status="mapped")
    reg.register("org.telegram.ui.Components.AudioPlayerAlert", "exd_player.AudioPlayerAlert", kind="class", status="mapped")
    reg.register("org.telegram.ui.Components.TranscribeButton", "exd_player.TranscribeButton", kind="class", status="mapped")
    reg.register("org.telegram.ui.Components.EditTextCaption", "exd_player.EditTextCaption", kind="class", status="mapped")
    reg.register("org.telegram.ui.Components.ChatActivityEnterView", "exd_player.ChatActivityEnterView", kind="class", status="mapped")
    reg.register("org.telegram.ui.Cells.DialogCell", "exd_player.DialogCell", kind="class", status="mapped")
    reg.register("org.telegram.ui.Cells.TextDetailCell", "exd_profile.TextDetailCell", kind="class", status="mapped")
    reg.register("org.telegram.ui.ActionBar.ActionBarMenuItem", "exd_player.ActionBarMenuItem", kind="class", status="mapped")
    reg.register("org.telegram.ui.ActionBar.ActionBarMenuSubItem", "exd_player.ActionBarMenuSubItem", kind="class", status="mapped")
    reg.register("org.telegram.ui.ActionBar.AlertDialog", "ui.alert.AlertDialogBuilder", kind="class", status="adapted", adapter="create_alert_dialog")
    reg.register("org.telegram.ui.ActionBar.AlertDialog$Builder", "ui.alert.AlertDialogBuilder", kind="class", status="adapted", adapter="create_alert_dialog")
    reg.register("org.telegram.ui.ActionBar.BottomSheet", "android_views.BottomSheet", kind="class", status="mapped")
    reg.register("org.telegram.ui.ActionBar.BaseFragment", "tgnet_bridge.current_fragment", kind="class", status="adapted")
    reg.register("org.telegram.ui.ActionBar.Theme", "molten_hook.adapters.Theme", kind="class", status="adapted")
    reg.register("org.telegram.ui.Components.BulletinFactory", "ui.bulletin.BulletinHelper", kind="class", status="adapted", adapter="bulletin_info")
    reg.register("org.telegram.ui.Components.LayoutHelper", "android_views.LayoutHelper", kind="class", status="mapped")
    reg.register("org.telegram.ui.GroupCreateActivity", "exd_pickers.GroupCreateActivity", kind="class", status="mapped")
    reg.register("org.telegram.ui.LaunchActivity", "exd_context.Window", kind="class", status="adapted")
    reg.register_prefix(
        "org.telegram.ui.",
        "android_views",
        kind="class",
        status="adapted",
        note="UI class adapted to Desktop view/window compatibility layer.",
    )

    # ------------------------------------------------------------------
    # com.exteragram.* (Android plugin host input namespace)
    # ------------------------------------------------------------------
    reg.register("com.exteragram.messenger.ExteraConfig", "exd_android.ExteraConfig", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.Plugin", "exd_android.Plugin", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.PluginsController", "exd_android.PluginsController", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.PythonPluginsEngine", "exd_android.PythonPluginsEngine", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.BasePlugin", "base_plugin.BasePlugin", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.hooks.HookFilter", "exd_xposed.HookFilter", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.xposed.PyMethodHook", "exd_xposed.PyMethodHook", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.xposed.PyMethodReplacement", "exd_xposed.PyMethodReplacement", kind="class", status="mapped")
    reg.register("com.exteragram.messenger.plugins.ui.components.InstallPluginBottomSheet", "exd_android.InstallPluginBottomSheet", kind="class", status="mapped")
    reg.register("com.exteragram.hook.ExteraHook", "molten_hook.engine.get_engine", kind="class", status="adapted", note="Android hook entry mapped to MoltenHook engine.")
    reg.register_prefix("com.exteragram.hook.", "molten_hook.engine", kind="class", status="adapted")
    reg.register_prefix("com.exteragram.messenger.plugins.", "base_plugin", kind="class", status="adapted")
    reg.register_prefix("com.exteragram.", "exd_android", kind="class", status="adapted")

    # ------------------------------------------------------------------
    # app.exteraless.* (Android plugin runtime input namespace)
    # ------------------------------------------------------------------
    reg.register("app.exteraless.plugins.Plugin", "exd_android.Plugin", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.PluginsController", "exd_android.PluginsController", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.PythonPluginsEngine", "exd_android.PythonPluginsEngine", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.BasePlugin", "base_plugin.BasePlugin", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.PyMethodHook", "exd_xposed.PyMethodHook", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.PyMethodReplacement", "exd_xposed.PyMethodReplacement", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.HookFilter", "exd_xposed.HookFilter", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.ui.components.PluginInstallBottomSheet", "exd_android.InstallPluginBottomSheet", kind="class", status="adapted")
    reg.register_prefix("app.exteraless.plugins.", "base_plugin", kind="class", status="adapted")
    reg.register_prefix("app.exteraless.", "exd_android", kind="class", status="adapted")

    # ------------------------------------------------------------------
    # de.robv.android.xposed.*
    # ------------------------------------------------------------------
    reg.register("de.robv.android.xposed.XposedBridge", "exd_xposed.XposedBridge", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XposedHelpers", "exd_xposed.XposedHelpers", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XC_MethodHook", "exd_xposed.XC_MethodHook", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XC_MethodReplacement", "exd_xposed.XC_MethodReplacement", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XC_MethodHook$MethodHookParam", "exd_xposed.MethodHookParam", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XC_MethodHook$Unhook", "exd_xposed.Unhook", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XposedHelpers.findClass", "hook_utils.find_class", kind="command", status="mapped", adapter="find_class")
    reg.register("de.robv.android.xposed.XposedHelpers.findAndHookMethod", "exd_xposed.XposedHelpers.findAndHookMethod", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XposedBridge.hookMethod", "exd_xposed.XposedBridge.hookMethod", kind="hook", status="mapped")
    reg.register("de.robv.android.xposed.XposedBridge.hookAllMethods", "exd_xposed.XposedBridge.hookAllMethods", kind="hook", status="mapped")
    reg.register_prefix("de.robv.android.xposed.", "exd_xposed.", kind="hook", status="mapped")

    # ------------------------------------------------------------------
    # android.* and androidx.*
    # ------------------------------------------------------------------
    reg.register("android.content.ClipData", "exd_android.ClipData", kind="class", status="mapped")
    reg.register("android.content.ClipboardManager", "exd_android.ClipboardManager", kind="class", status="mapped")
    reg.register("android.content.DialogInterface", "exd_android.DialogInterface", kind="class", status="mapped")
    reg.register("android.content.SharedPreferences", "molten_hook.adapters.SharedPreferences", kind="class", status="adapted", adapter="get_shared_preferences")
    reg.register("android.content.Context", "molten_hook.adapters.Context", kind="class", status="adapted", adapter="get_context")
    reg.register("android.content.Intent", "molten_hook.adapters.Intent", kind="class", status="adapted")
    reg.register("android.content.ContentResolver", "exd_picker.ContentResolver", kind="class", status="mapped")
    reg.register("android.content.pm.PackageManager", "exd_context.PackageManager", kind="class", status="mapped")
    reg.register("android.content.pm.PackageInfo", "exd_context.PackageInfo", kind="class", status="mapped")
    reg.register("android.content.pm.ApplicationInfo", "exd_context.ApplicationInfo", kind="class", status="mapped")
    reg.register("android.content.res.Configuration", "exd_context.Configuration", kind="class", status="mapped")
    reg.register("android.content.res.Resources", "exd_context.Resources", kind="class", status="mapped")
    reg.register("android.net.Uri", "molten_hook.adapters.Uri", kind="class", status="adapted")
    reg.register("android.net.ConnectivityManager", "exd_context.ConnectivityManager", kind="class", status="mapped")
    reg.register("android.net.NetworkInfo", "exd_context.NetworkInfo", kind="class", status="mapped")
    reg.register("android.media.AudioManager", "exd_context.AudioManager", kind="class", status="mapped")
    reg.register("android.app.ActivityManager", "exd_context.ActivityManager", kind="class", status="mapped")
    reg.register("android.app.NotificationManager", "exd_context.NotificationManager", kind="class", status="mapped")
    reg.register("android.app.AlertDialog", "ui.alert.AlertDialogBuilder", kind="class", status="adapted", adapter="create_alert_dialog")
    reg.register("android.app.AlertDialog$Builder", "ui.alert.AlertDialogBuilder", kind="class", status="adapted", adapter="create_alert_dialog")
    reg.register("android.os.PowerManager", "exd_context.PowerManager", kind="class", status="mapped")
    reg.register("android.os.Handler", "molten_hook.adapters.Handler", kind="class", status="adapted", adapter="post_handler")
    reg.register("android.os.Looper", "molten_hook.adapters.Looper", kind="class", status="adapted")
    reg.register("android.os.Bundle", "molten_hook.adapters.Bundle", kind="class", status="adapted")
    reg.register("android.os.Build", "molten_hook.adapters.Build", kind="class", status="adapted")
    reg.register("android.os.Vibrator", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Device vibrator hardware is not available on Desktop.")
    reg.register("android.util.DisplayMetrics", "exd_context.DisplayMetrics", kind="class", status="mapped")
    reg.register("android.util.Log", "molten_hook.adapters.Log", kind="class", status="adapted", adapter="log_d")
    reg.register("android.text.InputType", "exd_android.InputType", kind="class", status="mapped")
    reg.register("android.graphics.BitmapFactory", "exd_android.BitmapFactory", kind="class", status="mapped")
    reg.register("android.graphics.PorterDuff", "exd_android.PorterDuff", kind="class", status="mapped")
    reg.register("android.graphics.PorterDuffColorFilter", "exd_android.PorterDuffColorFilter", kind="class", status="mapped")
    reg.register("android.graphics.PorterDuffXfermode", "exd_android.PorterDuffXfermode", kind="class", status="mapped")
    reg.register("android.graphics.Point", "exd_context.Point", kind="class", status="mapped")
    reg.register("android.graphics.Bitmap", "android_views.Bitmap", kind="class", status="mapped")
    reg.register("android.graphics.Canvas", "android_views.Canvas", kind="class", status="mapped")
    reg.register("android.graphics.Paint", "android_views.Paint", kind="class", status="mapped")
    reg.register("android.graphics.RectF", "android_views.RectF", kind="class", status="mapped")
    reg.register("android.graphics.Typeface", "android_views.Typeface", kind="class", status="mapped")
    reg.register("android.graphics.drawable.ColorDrawable", "android_views.ColorDrawable", kind="class", status="mapped")
    reg.register("android.graphics.drawable.GradientDrawable", "android_views.GradientDrawable", kind="class", status="mapped")
    reg.register("android.graphics.drawable.BitmapDrawable", "android_views.BitmapDrawable", kind="class", status="mapped")
    reg.register("android.graphics.drawable.LayerDrawable", "android_views.LayerDrawable", kind="class", status="mapped")
    reg.register("android.view.Display", "exd_context.Display", kind="class", status="mapped")
    reg.register("android.view.Window", "exd_context.Window", kind="class", status="mapped")
    reg.register("android.view.WindowManager", "exd_context.WindowManager", kind="class", status="mapped")
    reg.register("android.view.WindowManager$LayoutParams", "exd_context.WindowManagerLayoutParams", kind="class", status="mapped")
    reg.register("android.view.Gravity", "android_views.Gravity", kind="class", status="mapped")
    reg.register("android.view.View", "android_views.View", kind="class", status="mapped")
    reg.register("android.view.ViewGroup", "android_views.ViewGroup", kind="class", status="mapped")
    reg.register("android.view.inputmethod.InputMethodManager", "exd_context.InputMethodManager", kind="class", status="mapped")
    reg.register("android.widget.Toast", "molten_hook.adapters.Toast", kind="class", status="adapted", adapter="show_toast")
    reg.register("android.widget.Toast.makeText", "molten_hook.adapters.show_toast", kind="command", status="adapted", adapter="show_toast")
    reg.register("android.widget.LinearLayout", "android_views.LinearLayout", kind="class", status="mapped")
    reg.register("android.widget.FrameLayout", "android_views.FrameLayout", kind="class", status="mapped")
    reg.register("android.widget.ScrollView", "android_views.ScrollView", kind="class", status="mapped")
    reg.register("android.widget.TextView", "android_views.TextView", kind="class", status="mapped")
    reg.register("android.widget.EditText", "android_views.EditText", kind="class", status="mapped")
    reg.register("android.widget.Button", "android_views.Button", kind="class", status="mapped")
    reg.register("android.widget.CheckBox", "android_views.CheckBox", kind="class", status="mapped")
    reg.register("android.widget.Switch", "android_views.Switch", kind="class", status="mapped")
    reg.register("android.widget.SeekBar", "android_views.SeekBar", kind="class", status="mapped")
    reg.register("android.widget.ProgressBar", "android_views.ProgressBar", kind="class", status="mapped")
    reg.register("android.widget.ImageView", "android_views.ImageView", kind="class", status="mapped")
    reg.register("android.webkit.WebView", "exd_webview.WebView", kind="class", status="mapped")
    reg.register("android.webkit.WebSettings", "exd_webview.WebSettings", kind="class", status="mapped")
    reg.register("android.webkit.ValueCallback", "exd_webview.ValueCallback", kind="class", status="mapped")
    reg.register("android.R", "exd_android.R", kind="class", status="mapped")
    reg.register_prefix("android.hardware.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android hardware APIs are unavailable on Desktop.")
    reg.register_prefix("android.telephony.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android telephony APIs are unavailable on Desktop.")
    reg.register_prefix("android.bluetooth.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android Bluetooth APIs are unavailable on Desktop.")
    reg.register_prefix("androidx.camera.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="CameraX is unavailable on Desktop.")
    reg.register_prefix("android.widget.", "android_views.", kind="class", status="adapted")
    reg.register_prefix("android.view.", "android_views.", kind="class", status="adapted")
    reg.register_prefix("android.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("dalvik.system.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Dalvik DEX class loaders are not natively supported on Desktop.")

    # ------------------------------------------------------------------
    # client_utils.*
    # ------------------------------------------------------------------
    for name in (
        "send_message",
        "send_text",
        "send_photo",
        "send_video",
        "send_document",
        "send_audio",
        "send_media",
        "edit_message",
        "send_request",
        "run_on_queue",
        "run_on_queue_named",
        "get_messages_controller",
        "get_contacts_controller",
        "get_media_data_controller",
        "get_connections_manager",
        "get_location_controller",
        "get_notifications_controller",
        "get_messages_storage",
        "get_send_messages_helper",
        "get_file_loader",
        "get_secret_chat_helper",
        "get_download_controller",
        "get_notifications_settings",
        "get_notification_center",
        "get_media_controller",
        "get_user_config",
        "get_locale_controller",
        "get_account_instance",
        "get_last_fragment",
        "get_current_fragment",
        "get_current_dialog_id",
        "get_selected_account",
        "get_client",
        "show_error_bulletin",
        "show_info_bulletin",
        "RequestCallback",
        "AccountClient",
        "NotificationCenterDelegate",
    ):
        adapter = name if name in (
            "send_message",
            "send_text",
            "edit_message",
            "send_request",
            "run_on_queue",
            "get_messages_controller",
            "get_connections_manager",
            "get_user_config",
            "get_account_instance",
            "get_current_dialog_id",
        ) else ""
        reg.register(f"client_utils.{name}", f"client_utils.{name}", kind="command", status="mapped", adapter=adapter)
    reg.register_prefix("client_utils.", "client_utils.", kind="command", status="mapped")

    # ------------------------------------------------------------------
    # hook_utils.*
    # ------------------------------------------------------------------
    for name in (
        "find_class",
        "get_private_field",
        "set_private_field",
        "get_static_private_field",
        "set_static_private_field",
        "get_method",
        "get_constructor",
        "get_field",
        "set_field",
        "java_class",
        "jarray",
    ):
        adapter = name if name in ("find_class", "get_field", "set_field") else ""
        reg.register(f"hook_utils.{name}", f"hook_utils.{name}", kind="hook", status="mapped", adapter=adapter)
    reg.register_prefix("hook_utils.", "hook_utils.", kind="hook", status="mapped")

    # ------------------------------------------------------------------
    # android_utils.*
    # ------------------------------------------------------------------
    for name in (
        "log",
        "run_on_ui_thread",
        "safe_call",
        "copy_to_clipboard",
        "get_context",
        "get_activity",
        "dp",
        "R",
        "OnClickListener",
        "OnLongClickListener",
        "OnTouchListener",
        "OnKeyListener",
        "OnSeekBarChangeListener",
    ):
        adapter = name if name in ("log", "run_on_ui_thread", "copy_to_clipboard", "get_context", "dp") else ""
        reg.register(f"android_utils.{name}", f"android_utils.{name}", kind="command", status="mapped", adapter=adapter)
    reg.register_prefix("android_utils.", "android_utils.", kind="command", status="adapted")

    # ------------------------------------------------------------------
    # ui.bulletin.* / ui.alert.* / ui.settings.*
    # ------------------------------------------------------------------
    reg.register("ui.bulletin.BulletinHelper", "ui.bulletin.BulletinHelper", kind="command", status="mapped", adapter="bulletin_info")
    for bname in (
        "show_info",
        "show_error",
        "show_success",
        "show_simple",
        "show_two_line",
        "show_with_button",
        "show_undo",
        "show_copied_to_clipboard",
        "show_link_copied",
        "show_file_saved_to_gallery",
        "show_file_saved_to_downloads",
    ):
        adapter = (
            "bulletin_error"
            if "error" in bname
            else "bulletin_success"
            if "success" in bname
            else "bulletin_info"
        )
        reg.register(
            f"ui.bulletin.BulletinHelper.{bname}",
            f"ui.bulletin.BulletinHelper.{bname}",
            kind="command",
            status="mapped",
            adapter=adapter,
        )
    reg.register_prefix("ui.bulletin.", "ui.bulletin.", kind="command", status="mapped")

    reg.register("ui.alert.AlertDialogBuilder", "ui.alert.AlertDialogBuilder", kind="command", status="mapped", adapter="create_alert_dialog")
    reg.register_prefix("ui.alert.", "ui.alert.", kind="command", status="mapped")

    for sname in (
        "Header",
        "Divider",
        "Switch",
        "Selector",
        "Input",
        "Text",
        "EditText",
        "Slider",
        "Custom",
        "SimpleSettingFactory",
        "PluginItemFactory",
    ):
        reg.register(f"ui.settings.{sname}", f"ui.settings.{sname}", kind="command", status="mapped")
    reg.register_prefix("ui.settings.", "ui.settings.", kind="command", status="mapped")

    # ------------------------------------------------------------------
    # Android filesystem roots
    # ------------------------------------------------------------------
    for path_prefix in (
        "/storage/emulated/0/Android/data/",
        "/storage/emulated/0/",
        "/storage/self/primary/",
        "/data/user/0/",
        "/data/data/",
        "/mnt/sdcard/",
        "/sdcard/",
    ):
        reg.register_prefix(
            path_prefix,
            "exd_runtime.map_path",
            kind="path",
            status="adapted",
            adapter="map_android_path",
            note="Android filesystem path mapped into Desktop plugin data directory.",
        )

    # ------------------------------------------------------------------
    # High-level convenience aliases
    # ------------------------------------------------------------------
    reg.register("base_plugin.MenuItemData", "base_plugin.MenuItemData", kind="command", status="mapped", adapter="make_menu_item")
    reg.register("SharedPreferences", "molten_hook.adapters.SharedPreferences", kind="class", status="adapted", adapter="get_shared_preferences")
    reg.register("getSharedPreferences", "molten_hook.adapters.get_shared_preferences", kind="command", status="adapted", adapter="get_shared_preferences")


_REG_LOCK = threading.Lock()
_REG_INSTANCE: Optional[CommandRegistry] = None


def get_registry() -> CommandRegistry:
    """Return the process-wide singleton CommandRegistry."""
    global _REG_INSTANCE
    if _REG_INSTANCE is None:
        with _REG_LOCK:
            if _REG_INSTANCE is None:
                reg = CommandRegistry()
                _populate_default_registry(reg)
                _REG_INSTANCE = reg
    return _REG_INSTANCE

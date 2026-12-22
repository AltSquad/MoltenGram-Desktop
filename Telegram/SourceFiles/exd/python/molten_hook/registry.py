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
        "org.telegram.messenger.AndroidUtilities.dpf2",
        "molten_hook.adapters.dpf2",
        kind="command",
        status="adapted",
        adapter="dpf2",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.copyToClipboard",
        "android_utils.copy_to_clipboard",
        kind="command",
        status="mapped",
        adapter="copy_to_clipboard",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.addToClipboard",
        "android_utils.copy_to_clipboard",
        kind="command",
        status="mapped",
        adapter="copy_to_clipboard",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.showToast",
        "molten_hook.adapters.show_toast",
        kind="command",
        status="adapted",
        adapter="show_toast",
    )
    reg.register(
        "org.telegram.messenger.AndroidUtilities.getFilesDir",
        "file_utils.get_files_dir",
        kind="command",
        status="mapped",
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
        "org.telegram.messenger.LocaleController.getString",
        "molten_hook.adapters.LocaleController.getString",
        kind="command",
        status="adapted",
        adapter="get_string",
    )
    reg.register(
        "org.telegram.messenger.LocaleController.getInstance",
        "molten_hook.adapters.LocaleController.getInstance",
        kind="command",
        status="adapted",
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
        "org.telegram.messenger.MediaController$CropState",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.MediaController$PhotoEntry",
        "exd_java.lookup",
        kind="class",
        status="adapted",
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
        "org.telegram.messenger.MessagesStorage$TopicKey",
        "exd_pickers.TopicKey",
        kind="class",
        status="mapped",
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
        "org.telegram.messenger.TranslateController",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.SharedConfig",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.SharedConfig$ProxyInfo",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.BuildConfig",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.BuildVars",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.ChatObject",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.UserObject",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.DialogObject",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.FileLog",
        "log_utils.get_logger",
        kind="class",
        status="adapted",
        adapter="log",
    )
    for _flm in ("d", "e", "w"):
        reg.register(
            f"org.telegram.messenger.FileLog.{_flm}",
            "android_utils.log",
            kind="command",
            status="mapped",
            adapter="log",
        )
    reg.register(
        "org.telegram.messenger.ImageLoader",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.ImageLocation",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.ImageReceiver",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.Emoji",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.CodeHighlighting",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.LiteMode",
        "exd_misc.LiteMode",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.VideoEditedInfo",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.LaunchActivity",
        "exd_context.Window",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.R",
        "exd_android.R",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.Utilities",
        "molten_hook.adapters.AndroidUtilities",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.Browser",
        "molten_hook.adapters.Browser",
        kind="class",
        status="adapted",
        adapter="open_url",
    )
    reg.register(
        "org.telegram.messenger.Browser.openUrl",
        "molten_hook.adapters.Browser.openUrl",
        kind="command",
        status="adapted",
        adapter="open_url",
    )
    reg.register(
        "org.telegram.messenger.browser.Browser",
        "molten_hook.adapters.Browser",
        kind="class",
        status="adapted",
        adapter="open_url",
    )
    reg.register(
        "org.telegram.messenger.browser.Browser.openUrl",
        "molten_hook.adapters.Browser.openUrl",
        kind="command",
        status="adapted",
        adapter="open_url",
    )
    reg.register(
        "org.telegram.messenger.browser.Browser$Progress",
        "exd_java.lookup",
        kind="class",
        status="adapted",
    )
    reg.register(
        "org.telegram.messenger.utils.ViewOutlineProviderImpl",
        "exd_misc.ViewOutlineProviderImpl",
        kind="class",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.MessagesController.getInstance",
        "client_utils.get_messages_controller",
        kind="command",
        status="mapped",
        adapter="get_messages_controller",
    )
    reg.register(
        "org.telegram.messenger.UserConfig.getInstance",
        "client_utils.get_user_config",
        kind="command",
        status="mapped",
        adapter="get_user_config",
    )
    reg.register(
        "org.telegram.messenger.NotificationCenter.getInstance",
        "client_utils.get_notification_center",
        kind="command",
        status="mapped",
    )
    reg.register(
        "org.telegram.messenger.SendMessagesHelper.prepareSendingText",
        "client_utils.send_text",
        kind="command",
        status="adapted",
        adapter="send_text",
    )
    reg.register(
        "org.telegram.messenger.SendMessagesHelper.sendMessage",
        "client_utils.send_message",
        kind="command",
        status="mapped",
        adapter="send_message",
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
        "org.telegram.tgnet.ConnectionsManager.getInstance",
        "client_utils.get_connections_manager",
        kind="command",
        status="mapped",
        adapter="get_connections_manager",
    )
    reg.register(
        "org.telegram.tgnet.ConnectionsManager.sendRequest",
        "client_utils.send_request",
        kind="command",
        status="mapped",
        adapter="send_request",
    )
    reg.register(
        "org.telegram.tgnet.SerializedData",
        "exd_java.lookup",
        kind="class",
        status="adapted",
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
    for _tl_ns in (
        "TL_account", "TL_bots", "TL_business", "TL_channels", "TL_chatlists",
        "TL_contacts", "TL_fragment", "TL_help", "TL_messages", "TL_payments",
        "TL_phone", "TL_photos", "TL_premium", "TL_smsjobs", "TL_stars",
        "TL_stats", "TL_stories", "TL_updates", "TL_upload", "TL_users",
    ):
        reg.register(
            f"org.telegram.tgnet.tl.{_tl_ns}",
            f"tgnet_bridge.{_tl_ns}",
            kind="class",
            status="mapped",
            adapter="make_tl_object",
        )
    reg.register_prefix(
        "org.telegram.tgnet.tl.",
        "tgnet_bridge.",
        kind="class",
        status="adapted",
        adapter="make_tl_object",
        note="TL namespace resolved via Desktop tl_runtime/tgnet_bridge.",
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
    reg.register("org.telegram.ui.ActionBar.Theme.getColor", "android_views.theme_color", kind="command", status="adapted")
    reg.register("org.telegram.ui.ActionBar.ActionBar", "exd_java.lookup", kind="class", status="adapted")
    reg.register("org.telegram.ui.ActionBar.ActionBarPopupWindow", "exd_java.lookup", kind="class", status="adapted")
    reg.register("org.telegram.ui.ActionBar.SimpleTextView", "exd_java.lookup", kind="class", status="adapted")
    reg.register("org.telegram.ui.ActionBar.Theme$ResourcesProvider", "exd_java.lookup", kind="class", status="adapted")
    reg.register("org.telegram.ui.Components.BulletinFactory", "ui.bulletin.BulletinHelper", kind="class", status="adapted", adapter="bulletin_info")
    reg.register("org.telegram.ui.Components.Bulletin", "ui.bulletin.BulletinHelper", kind="class", status="adapted", adapter="bulletin_info")
    reg.register("org.telegram.ui.Components.LayoutHelper", "android_views.LayoutHelper", kind="class", status="mapped")
    reg.register("org.telegram.ui.GroupCreateActivity", "exd_pickers.GroupCreateActivity", kind="class", status="mapped")
    reg.register("org.telegram.ui.GroupCreateActivity$GroupCreateActivityDelegate", "exd_pickers.GroupCreateActivityDelegate", kind="class", status="mapped")
    reg.register("org.telegram.ui.GroupCreateActivity$GroupCreateAdapter", "exd_pickers.GroupCreateAdapter", kind="class", status="mapped")
    reg.register("org.telegram.ui.DialogsActivity$DialogsActivityDelegate", "exd_pickers.DialogsActivityDelegate", kind="class", status="mapped")
    reg.register("org.telegram.ui.ProfileActivity$ListAdapter", "exd_profile.ListAdapter", kind="class", status="mapped")
    reg.register("org.telegram.ui.LaunchActivity", "exd_context.Window", kind="class", status="adapted")
    for _ui_cls in (
        "ArticleViewer", "ArticleViewer$WindowView", "CacheControlActivity",
        "ContentPreviewViewer$1", "MessageSendPreview", "PhotoViewer",
        "ProxyListActivity", "ProxyListActivity$TextDetailProxyCell",
        "SessionsActivity", "SettingsActivity", "TopicsFragment",
        "Adapters.DialogsSearchAdapter", "Adapters.MentionsAdapter",
        "Cells.ChatActionCell", "Cells.ChatMessageCell", "Cells.CheckBoxCell",
        "Cells.EditTextCell", "Cells.HeaderCell", "Cells.RadioColorCell",
        "Cells.TextCell", "Cells.TextCheckCell", "Cells.TextDetailSettingsCell",
        "Cells.TextSettingsCell", "Cells.UserCell",
        "Components.AlertsCreator", "Components.AnimatedEmojiDrawable",
        "Components.AnimatedEmojiSpan", "Components.AnimatedTextView",
        "Components.AvatarDrawable", "Components.BackupImageView",
        "Components.ChatAttachAlert", "Components.ChatAttachAlertPhotoLayout",
        "Components.ChatAttachAlertPhotoLayoutPreview", "Components.ChatAvatarContainer",
        "Components.CheckBox2", "Components.ColorPicker",
        "Components.ColorPicker$ColorPickerDelegate", "Components.ColoredImageSpan",
        "Components.CubicBezierInterpolator", "Components.EditTextBoldCursor",
        "Components.FilterTabsView", "Components.ItemOptions",
        "Components.LineProgressView", "Components.NumberPicker",
        "Components.Paint.ColorPickerBottomSheet", "Components.Premium.StarParticlesView",
        "Components.QuoteSpan", "Components.RLottieDrawable",
        "Components.RLottieImageView", "Components.RadialProgressView",
        "Components.Reactions.ReactionsLayoutInBubble",
        "Components.Reactions.ReactionsLayoutInBubble$VisibleReaction",
        "Components.ReactionsContainerLayout", "Components.RecyclerListView",
        "Components.RecyclerListView$OnItemClickListener",
        "Components.RecyclerListView$OnItemLongClickListener",
        "Components.ScaleStateListAnimator", "Components.SeekBarView",
        "Components.SeekBarView$SeekBarViewDelegate", "Components.ShareAlert",
        "Components.StickerImageView", "Components.StickersAlert",
        "Components.TextStyleSpan", "Components.TranslateAlert2",
        "Components.UItem", "Components.UItem$UItemFactory",
        "Components.URLSpanNoUnderline", "Components.URLSpanUserMention",
        "Components.UniversalAdapter", "Components.UniversalRecyclerView",
        "Components.voip.VoIPHelper",
        "Gifts.GiftSheet", "Stars.StarsController",
        "Stories.DarkThemeResourceProvider",
        "Stories.recorder.ButtonWithCounterView",
    ):
        reg.register(f"org.telegram.ui.{_ui_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("org.telegram.ui.Cells.TextCheckCell2", "exd_misc.TextCheckCell2", kind="class", status="mapped")
    reg.register_prefix("org.telegram.ui.ActionBar.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Adapters.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Cells.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Components.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Stories.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Gifts.", "android_views", kind="class", status="adapted")
    reg.register_prefix("org.telegram.ui.Stars.", "android_views", kind="class", status="adapted")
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
    for _ext_cls in (
        "plugins.AppEvent", "plugins.PluginsConstants",
        "plugins.models.CustomSetting", "plugins.models.CustomSetting$Factory",
        "plugins.models.HeaderSetting",
        "plugins.ui.PluginSettingsActivity", "plugins.ui.PluginsActivity",
        "plugins.ui.components.PluginCell",
        "plugins.ui.components.templates.UniversalFragment",
        "plugins.ui.components.templates.UniversalFragment$UniversalFragmentDelegate",
        "utils.AppUtils", "utils.ChatUtils", "utils.chats.ChatUtils",
        "proxy.ProxyController", "badges.BadgesController",
        "badges.source.ApiBadgeSource", "badges.source.BadgeInfo",
        "api.dto.BadgeDTO", "api.model.ProfileStatus",
        "nowplaying.NowPlayingController",
        "preferences.components.AltSeekbar",
        "pillstack.core.PillRegistry", "pillstack.core.PillRegistry$PillCreator",
        "pillstack.core.PillRegistry$PillInfo", "pillstack.core.PillStackConfig",
        "pillstack.ui.PillStackPreferencesActivity",
        "pillstack.ui.pills.BasePill",
        "pillstack.ui.pills.weather.WeatherPill",
    ):
        reg.register(f"com.exteragram.messenger.{_ext_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("com.exteragram.hook.ExteraHook", "molten_hook.engine.get_engine", kind="class", status="adapted", note="Android hook entry mapped to MoltenHook engine.")
    reg.register_prefix("com.exteragram.hook.", "molten_hook.engine", kind="class", status="adapted")
    reg.register_prefix("com.exteragram.messenger.plugins.", "base_plugin", kind="class", status="adapted")
    reg.register_prefix("com.exteragram.", "exd_android", kind="class", status="adapted")

    # ------------------------------------------------------------------
    # app.exteraless.* (Android plugin runtime input namespace)
    # ------------------------------------------------------------------
    reg.register("app.exteraless.ExteraConfig", "exd_android.ExteraConfig", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.Plugin", "exd_android.Plugin", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.PluginsController", "exd_android.PluginsController", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.PythonPluginsEngine", "exd_android.PythonPluginsEngine", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.BasePlugin", "base_plugin.BasePlugin", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.AppEvent", "base_plugin.AppEvent", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.PluginsConstants", "base_plugin.PluginsConstants", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.PyMethodHook", "exd_xposed.PyMethodHook", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.PyMethodReplacement", "exd_xposed.PyMethodReplacement", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.HookFilter", "exd_xposed.HookFilter", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.xposed.XposedHooks", "exd_xposed.XposedHelpers", kind="hook", status="adapted", note="Android hook helper mapped to Desktop exd_xposed.")
    reg.register("app.exteraless.plugins.hooks.HookFilter", "exd_xposed.HookFilter", kind="class", status="mapped")
    reg.register("app.exteraless.plugins.ui.components.PluginInstallBottomSheet", "exd_android.InstallPluginBottomSheet", kind="class", status="adapted")
    reg.register("app.exteraless.plugins.ui.PluginSettingsActivity", "exd_java.lookup", kind="class", status="adapted")
    reg.register("app.exteraless.plugins.ui.PluginsActivity", "exd_java.lookup", kind="class", status="adapted")
    reg.register("app.exteraless.utils.AppUtils", "exd_java.lookup", kind="class", status="adapted")
    reg.register("app.exteraless.utils.ChatUtils", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("app.exteraless.plugins.", "base_plugin", kind="class", status="adapted")
    reg.register_prefix("app.exteraless.", "exd_android", kind="class", status="adapted")

    # ------------------------------------------------------------------
    # elyx.* / elyxcore.* / elyx_runtime.*
    # ------------------------------------------------------------------
    for _ep in ("elyx", "elyxcore", "elyx_runtime"):
        for _esym in ("Assets", "Strings", "SettingsController", "LazyDict", "Asset", "ElyxPlugin", "ElyxEngine"):
            reg.register(f"{_ep}.{_esym}", f"exd_elyx.{_esym}", kind="class", status="mapped")
        reg.register(f"{_ep}.mvel_execute", "exd_elyx.mvel_execute", kind="command", status="mapped")
        reg.register_prefix(f"{_ep}.", "exd_elyx.", kind="class", status="adapted")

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
    reg.register("android.os.Build$VERSION", "molten_hook.adapters.Build.VERSION", kind="class", status="adapted")
    reg.register("android.os.Build$VERSION_CODES", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.Environment", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.HandlerThread", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.Process", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.StrictMode", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.StrictMode$ThreadPolicy", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.StrictMode$VmPolicy", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.SystemClock", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.os.Vibrator", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Device vibrator hardware is not available on Desktop.")
    reg.register("android.os.VibrationEffect", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Device vibrator hardware is not available on Desktop.")
    reg.register("android.content.SharedPreferences$Editor", "molten_hook.adapters.SharedPreferences", kind="class", status="adapted")
    reg.register("android.content.ClipDescription", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.content.ComponentName", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.content.ContentValues", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.content.IntentFilter", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.content.res.ColorStateList", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.net.NetworkCapabilities", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.net.Uri$Builder", "molten_hook.adapters.Uri", kind="class", status="adapted")
    reg.register("android.util.DisplayMetrics", "exd_context.DisplayMetrics", kind="class", status="mapped")
    reg.register("android.util.Log", "molten_hook.adapters.Log", kind="class", status="adapted", adapter="log_d")
    reg.register("android.util.Base64", "molten_hook.adapters.Base64", kind="class", status="adapted", adapter="Base64")
    reg.register("android.util.TypedValue", "molten_hook.adapters.TypedValue", kind="class", status="adapted", adapter="TypedValue")
    reg.register("android.util.LongSparseArray", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.util.SparseArray", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.text.InputType", "exd_android.InputType", kind="class", status="mapped")
    reg.register("android.text.SpannableStringBuilder", "molten_hook.adapters.SpannableStringBuilder", kind="class", status="adapted", adapter="SpannableStringBuilder")
    for _txt_cls in (
        "Editable", "Html", "InputFilter", "InputFilter$LengthFilter",
        "Layout", "Layout$Alignment", "Spannable", "SpannableString",
        "Spanned", "StaticLayout", "StaticLayout$Builder", "TextPaint",
        "TextUtils", "TextUtils$TruncateAt",
        "method.DigitsKeyListener", "method.LinkMovementMethod",
        "method.PasswordTransformationMethod",
        "style.AbsoluteSizeSpan", "style.BackgroundColorSpan",
        "style.CharacterStyle", "style.ClickableSpan",
        "style.ForegroundColorSpan", "style.ImageSpan",
        "style.RelativeSizeSpan", "style.ReplacementSpan",
        "style.StrikethroughSpan", "style.StyleSpan",
        "style.TypefaceSpan", "style.URLSpan", "style.UnderlineSpan",
        "util.Linkify",
    ):
        reg.register(f"android.text.{_txt_cls}", "exd_java.lookup", kind="class", status="adapted")
    for _anim_cls in (
        "Animator", "Animator$AnimatorListener", "AnimatorListenerAdapter",
        "AnimatorSet", "ArgbEvaluator", "LayoutTransition",
        "ObjectAnimator", "PropertyValuesHolder", "ValueAnimator",
        "ValueAnimator$AnimatorUpdateListener",
    ):
        reg.register(f"android.animation.{_anim_cls}", "exd_java.lookup", kind="class", status="adapted")
    for _app_cls in (
        "Activity", "ActivityManager$MemoryInfo", "AlarmManager", "Application",
        "Dialog", "KeyguardManager", "Notification", "Notification$Builder",
        "NotificationChannel", "PendingIntent", "ProgressDialog",
        "TimePickerDialog", "TimePickerDialog$OnTimeSetListener",
    ):
        reg.register(f"android.app.{_app_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.graphics.Color", "molten_hook.adapters.Color", kind="class", status="adapted", adapter="Color")
    reg.register("android.graphics.Rect", "molten_hook.adapters.Rect", kind="class", status="adapted", adapter="Rect")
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
    for _gfx_cls in (
        "BitmapShader", "ColorMatrix", "ColorMatrixColorFilter", "DashPathEffect",
        "ImageDecoder", "LinearGradient", "Matrix", "Path", "PixelFormat",
        "PointF", "RadialGradient", "RenderEffect", "Shader", "Shader$TileMode",
        "drawable.ClipDrawable", "drawable.InsetDrawable", "drawable.RippleDrawable",
        "drawable.ShapeDrawable", "drawable.StateListDrawable",
        "drawable.TransitionDrawable", "drawable.shapes.PathShape",
    ):
        reg.register(f"android.graphics.{_gfx_cls}", "exd_java.lookup", kind="class", status="adapted")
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
    reg.register("android.view.ViewGroup$LayoutParams", "android_views.LayoutParams", kind="class", status="mapped")
    reg.register("android.view.View$OnClickListener", "android_utils.OnClickListener", kind="class", status="adapted")
    reg.register("android.view.inputmethod.InputMethodManager", "exd_context.InputMethodManager", kind="class", status="mapped")
    for _vw_cls in (
        "Choreographer", "Choreographer$FrameCallback", "HapticFeedbackConstants",
        "KeyEvent", "MotionEvent", "Surface", "View$MeasureSpec",
        "ViewConfiguration", "ViewOutlineProvider", "ViewTreeObserver",
        "inputmethod.EditorInfo",
        "animation.AccelerateDecelerateInterpolator", "animation.AccelerateInterpolator",
        "animation.AlphaAnimation", "animation.Animation", "animation.LinearInterpolator",
        "animation.RotateAnimation", "animation.ScaleAnimation", "animation.TranslateAnimation",
    ):
        reg.register(f"android.view.{_vw_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.widget.Toast", "molten_hook.adapters.Toast", kind="class", status="adapted", adapter="show_toast")
    reg.register("android.widget.Toast.makeText", "molten_hook.adapters.show_toast", kind="command", status="adapted", adapter="show_toast")
    reg.register("android.widget.LinearLayout", "android_views.LinearLayout", kind="class", status="mapped")
    reg.register("android.widget.FrameLayout", "android_views.FrameLayout", kind="class", status="mapped")
    reg.register("android.widget.ScrollView", "android_views.ScrollView", kind="class", status="mapped")
    reg.register("android.widget.TextView", "android_views.TextView", kind="class", status="mapped")
    reg.register("android.widget.EditText", "android_views.EditText", kind="class", status="mapped")
    reg.register("android.widget.Button", "android_views.Button", kind="class", status="mapped")
    reg.register("android.widget.CompoundButton", "android_views.CompoundButton", kind="class", status="mapped")
    reg.register("android.widget.CheckBox", "android_views.CheckBox", kind="class", status="mapped")
    reg.register("android.widget.Switch", "android_views.Switch", kind="class", status="mapped")
    reg.register("android.widget.SeekBar", "android_views.SeekBar", kind="class", status="mapped")
    reg.register("android.widget.ProgressBar", "android_views.ProgressBar", kind="class", status="mapped")
    reg.register("android.widget.ImageView", "android_views.ImageView", kind="class", status="mapped")
    for _wd_cls in (
        "GridLayout", "HorizontalScrollView", "ImageButton", "ImageView$ScaleType",
        "NumberPicker", "PopupWindow", "PopupWindow$OnDismissListener",
        "RelativeLayout", "RelativeLayout$LayoutParams", "TableLayout", "TableRow",
        "LinearLayout$LayoutParams", "FrameLayout$LayoutParams",
    ):
        reg.register(f"android.widget.{_wd_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.webkit.WebView", "exd_webview.WebView", kind="class", status="mapped")
    reg.register("android.webkit.WebSettings", "exd_webview.WebSettings", kind="class", status="mapped")
    reg.register("android.webkit.ValueCallback", "exd_webview.ValueCallback", kind="class", status="mapped")
    reg.register("android.webkit.WebChromeClient", "exd_misc.WebChromeClient", kind="class", status="mapped")
    for _wk_cls in ("CookieManager", "MimeTypeMap", "WebResourceRequest", "WebStorage", "WebViewClient"):
        reg.register(f"android.webkit.{_wk_cls}", "exd_java.lookup", kind="class", status="adapted")
    reg.register("android.R", "exd_android.R", kind="class", status="mapped")
    reg.register("android.R$style", "exd_java.lookup", kind="class", status="adapted")
    # androidx.*
    for _ax_cls in (
        "appcompat.widget.AppCompatImageView",
        "collection.LongSparseArray",
        "core.app.NotificationCompat",
        "core.app.NotificationCompat$Builder",
        "core.app.NotificationManagerCompat",
        "core.content.ContextCompat",
        "core.content.FileProvider",
        "core.graphics.ColorUtils",
        "core.graphics.PathParser",
        "core.util.Consumer",
        "core.widget.NestedScrollView",
        "recyclerview.widget.GridLayoutManager",
        "recyclerview.widget.LinearLayoutManager",
        "recyclerview.widget.RecyclerView",
        "recyclerview.widget.RecyclerView$Adapter",
        "recyclerview.widget.RecyclerView$LayoutParams",
        "recyclerview.widget.RecyclerView$ViewHolder",
    ):
        reg.register(f"androidx.{_ax_cls}", "exd_java.lookup", kind="class", status="adapted")
    # Explicit unsupported hardware / ART / system APIs
    for _unsup_cls, _reason in (
        ("android.hardware.SensorManager", "Hardware sensors are not available on Desktop."),
        ("android.hardware.Camera", "Android Camera hardware API is not available on Desktop."),
        ("android.hardware.camera2.CameraManager", "Android Camera2 hardware API is not available on Desktop."),
        ("android.telephony.TelephonyManager", "Android telephony APIs are unavailable on Desktop."),
        ("android.bluetooth.BluetoothAdapter", "Android Bluetooth APIs are unavailable on Desktop."),
        ("android.nfc.NfcAdapter", "NFC hardware is not available on Desktop."),
        ("android.nfc.Tag", "NFC hardware is not available on Desktop."),
        ("android.location.LocationManager", "Android hardware GPS/location services are unavailable on Desktop."),
        ("android.location.LocationListener", "Android hardware GPS/location services are unavailable on Desktop."),
        ("android.location.FusedLocationProviderClient", "Android hardware GPS/location services are unavailable on Desktop."),
        ("android.location.Geocoder", "Android hardware GPS/location services are unavailable on Desktop."),
        ("dalvik.system.InMemoryDexClassLoader", "Dalvik DEX class loaders are not natively supported on Desktop."),
        ("dalvik.system.DexClassLoader", "Dalvik DEX class loaders are not natively supported on Desktop."),
        ("dalvik.system.PathClassLoader", "Dalvik DEX class loaders are not natively supported on Desktop."),
        ("dalvik.system.DexFile", "Dalvik DEX files are not natively supported on Desktop."),
    ):
        reg.register(_unsup_cls, "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note=_reason)
    reg.register_prefix("android.hardware.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android hardware APIs are unavailable on Desktop.")
    reg.register_prefix("android.telephony.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android telephony APIs are unavailable on Desktop.")
    reg.register_prefix("android.bluetooth.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android Bluetooth APIs are unavailable on Desktop.")
    reg.register_prefix("android.nfc.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android NFC hardware APIs are unavailable on Desktop.")
    reg.register_prefix("android.location.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Android hardware GPS/location APIs are unavailable on Desktop.")
    reg.register_prefix("androidx.camera.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="CameraX is unavailable on Desktop.")
    reg.register_prefix("androidx.core.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("androidx.recyclerview.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("androidx.appcompat.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("androidx.collection.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("android.content.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("android.graphics.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("android.text.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("android.os.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("android.animation.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("android.util.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("android.net.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("android.app.", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("android.widget.", "android_views.", kind="class", status="adapted")
    reg.register_prefix("android.view.", "android_views.", kind="class", status="adapted")
    reg.register_prefix("android.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register_prefix("dalvik.system.", "molten_hook.adapters.unsupported_call", kind="class", status="unsupported", adapter="unsupported_call", note="Dalvik DEX class loaders are not natively supported on Desktop.")

    # ------------------------------------------------------------------
    # org.json.* and high-frequency Java stdlib adapters
    # ------------------------------------------------------------------
    reg.register("org.json.JSONObject", "molten_hook.adapters.JSONObject", kind="class", status="adapted", adapter="JSONObject")
    reg.register("org.json.JSONArray", "molten_hook.adapters.JSONArray", kind="class", status="adapted", adapter="JSONArray")
    reg.register("org.json.JSONException", "exd_java.lookup", kind="class", status="adapted")
    reg.register_prefix("org.json.", "molten_hook.adapters", kind="class", status="adapted")
    reg.register("java.util.regex.Pattern", "molten_hook.adapters.Pattern", kind="class", status="adapted", adapter="Pattern")
    reg.register("java.util.regex.Matcher", "molten_hook.adapters.Matcher", kind="class", status="adapted", adapter="Matcher")
    reg.register("java.util.UUID", "molten_hook.adapters.UUID", kind="class", status="adapted", adapter="UUID")
    reg.register("java.util.ArrayList", "molten_hook.adapters.ArrayList", kind="class", status="adapted", adapter="ArrayList")
    reg.register("java.util.HashMap", "molten_hook.adapters.HashMap", kind="class", status="adapted", adapter="HashMap")
    reg.register("java.util.HashSet", "molten_hook.adapters.HashSet", kind="class", status="adapted", adapter="HashSet")
    reg.register("java.util.LinkedHashMap", "molten_hook.adapters.LinkedHashMap", kind="class", status="adapted", adapter="LinkedHashMap")
    reg.register("java.util.Locale", "molten_hook.adapters.Locale", kind="class", status="adapted", adapter="Locale")
    reg.register("java.text.SimpleDateFormat", "molten_hook.adapters.SimpleDateFormat", kind="class", status="adapted", adapter="SimpleDateFormat")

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
        "hook_method",
        "hook_all_methods",
        "hook_all_constructors",
        "replace_method",
        "unhook",
        "java_class",
        "jarray",
    ):
        adapter = name if name in ("find_class", "get_field", "set_field") else ""
        reg.register(f"hook_utils.{name}", f"hook_utils.{name}", kind="hook", status="mapped", adapter=adapter)
    reg.register_prefix("hook_utils.", "hook_utils.", kind="hook", status="mapped")

    # ------------------------------------------------------------------
    # file_utils.* / markdown_utils.* / intents.* / log_utils.* / text_formatting.*
    # ------------------------------------------------------------------
    for _fname in (
        "get_plugins_dir", "pick_file", "get_plugin_dir", "get_plugin_cache_dir",
        "get_files_dir", "get_plugin_data_dir", "get_cache_dir", "get_images_dir",
        "get_videos_dir", "get_audios_dir", "get_documents_dir", "ensure_dir_exists",
        "list_dir", "write_file", "read_file", "delete_file", "write_file_bytes",
        "read_file_bytes", "FilesController",
    ):
        reg.register(f"file_utils.{_fname}", f"file_utils.{_fname}", kind="command", status="mapped")
    reg.register_prefix("file_utils.", "file_utils.", kind="command", status="mapped")

    for _mname in ("ParsedMessage", "parse_markdown", "parse_html", "count_chars_until", "to_utf16_len"):
        reg.register(f"markdown_utils.{_mname}", f"markdown_utils.{_mname}", kind="command", status="mapped")
    reg.register_prefix("markdown_utils.", "markdown_utils.", kind="command", status="mapped")

    reg.register("intents.IntentsManager", "intents.IntentsManager", kind="class", status="mapped")
    reg.register_prefix("intents.", "intents.", kind="command", status="mapped")

    for _lname in ("LogLevel", "LogRecord", "Logger", "get_logger", "dump"):
        reg.register(f"log_utils.{_lname}", f"log_utils.{_lname}", kind="command", status="mapped")
    reg.register_prefix("log_utils.", "log_utils.", kind="command", status="mapped")

    for _tname in ("TLEntityType", "RawEntity", "parse_raw", "entity_to_dict", "parse_text"):
        reg.register(f"text_formatting.{_tname}", f"text_formatting.{_tname}", kind="command", status="mapped")
        reg.register(f"extera_utils.text_formatting.{_tname}", f"extera_utils.text_formatting.{_tname}", kind="command", status="mapped")
    reg.register_prefix("text_formatting.", "text_formatting.", kind="command", status="mapped")
    reg.register_prefix("extera_utils.", "extera_utils.", kind="command", status="adapted")

    # ------------------------------------------------------------------
    # Partial hook diagnostics (honest Desktop capability reporting)
    # ------------------------------------------------------------------
    reg.register(
        "base_plugin.BasePlugin.hook_call_site",
        "base_plugin.BasePlugin.hook_call_site",
        kind="hook",
        status="adapted",
        note="Approximated as callee after-hook on Desktop; in_method and occurrence are ignored.",
    )
    reg.register(
        "base_plugin.BasePlugin.hook_return_value",
        "base_plugin.BasePlugin.hook_return_value",
        kind="hook",
        status="adapted",
        note="Approximated as after-hook on target method on Desktop; occurrence is ignored.",
    )
    reg.register(
        "base_plugin.BasePlugin.hook_field_read",
        "molten_hook.adapters.unsupported_call",
        kind="hook",
        status="unsupported",
        adapter="unsupported_call",
        note="Bytecode field-read hooking is unavailable without ART/DEX runtime.",
    )
    reg.register(
        "base_plugin.BasePlugin.hook_field_write",
        "molten_hook.adapters.unsupported_call",
        kind="hook",
        status="unsupported",
        adapter="unsupported_call",
        note="Bytecode field-write hooking is unavailable without ART/DEX runtime.",
    )
    reg.register(
        "base_plugin.BasePlugin.hook_string_constant",
        "molten_hook.adapters.unsupported_call",
        kind="hook",
        status="unsupported",
        adapter="unsupported_call",
        note="Bytecode string-constant hooking is unavailable without ART/DEX runtime.",
    )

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

    reg.register("ui.webapp.show_html", "ui.webapp.show_html", kind="command", status="mapped")
    reg.register("ui.webapp.show_url", "ui.webapp.show_url", kind="command", status="mapped")
    reg.register_prefix("ui.webapp.", "ui.webapp.", kind="command", status="mapped")
    reg.register("ui.dialogs.show_alert", "ui.dialogs.show_alert", kind="command", status="mapped")
    reg.register("ui.dialogs.show_confirm", "ui.dialogs.show_confirm", kind="command", status="mapped")
    reg.register_prefix("ui.dialogs.", "ui.dialogs.", kind="command", status="mapped")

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

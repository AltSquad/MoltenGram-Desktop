"""Deterministic AST-based Android-to-Desktop plugin translator for MoltenHook."""

from __future__ import annotations

import ast
from dataclasses import dataclass, field
import os
import re
from typing import Any, Dict, List, Optional, Sequence, Tuple

from . import adapters
from .engine import get_engine
from .registry import CommandMapping, get_registry


@dataclass
class TranslationEntry:
    """Single recorded symbol, import, call, hook, or path translation."""

    lineno: int
    android_symbol: str
    desktop_target: str
    kind: str
    status: str  # "mapped" | "adapted" | "unsupported"
    note: str = ""

    def to_dict(self) -> Dict[str, Any]:
        return {
            "lineno": int(self.lineno),
            "android_symbol": self.android_symbol,
            "desktop_target": self.desktop_target,
            "kind": self.kind,
            "status": self.status,
            "note": self.note,
        }


@dataclass
class TranslationReport:
    """Full translation report returned by translate_source / translate_file."""

    plugin_path: str
    is_android: bool
    translated_count: int
    adapted_count: int
    unsupported_count: int
    entries: List[TranslationEntry] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)

    def to_dict(self) -> Dict[str, Any]:
        return {
            "plugin_path": self.plugin_path,
            "is_android": bool(self.is_android),
            "translated_count": int(self.translated_count),
            "adapted_count": int(self.adapted_count),
            "unsupported_count": int(self.unsupported_count),
            "entries": [entry.to_dict() for entry in self.entries],
            "warnings": list(self.warnings),
        }

    def format_text(self) -> str:
        lines = [
            f"MoltenHook Translation Report: {self.plugin_path}",
            f"  Android plugin detected: {'yes' if self.is_android else 'no'}",
            (
                f"  Mapped: {self.translated_count} | "
                f"Adapted: {self.adapted_count} | "
                f"Unsupported: {self.unsupported_count}"
            ),
        ]
        if self.entries:
            lines.append("  Entries:")
            for entry in self.entries:
                note_part = f" ({entry.note})" if entry.note else ""
                lines.append(
                    f"    L{entry.lineno} [{entry.status}] {entry.kind}: "
                    f"{entry.android_symbol} -> {entry.desktop_target}{note_part}"
                )
        if self.warnings:
            lines.append("  Warnings:")
            for warn in self.warnings:
                lines.append(f"    - {warn}")
        return "\n".join(lines)


_ANDROID_MODULE_PREFIXES = (
    "org.telegram.",
    "de.robv.android.xposed",
    "android.",
    "androidx.",
    "com.exteragram.",
    "app.exteraless.",
    "dalvik.",
    "java.",
    "javax.",
)

_ANDROID_SDK_MODULES = (
    "client_utils",
    "hook_utils",
    "android_utils",
    "base_plugin",
    "ui.bulletin",
    "ui.alert",
    "ui.settings",
)

_ANDROID_REGEX = re.compile(
    r"(?:\b(?:org\.telegram|de\.robv\.android\.xposed|com\.exteragram|app\.exteraless|"
    r"dalvik\.system|androidx?\.[a-z]+)\b|"
    r"\b(?:XposedHelpers|XposedBridge|XC_MethodHook|XC_MethodReplacement|"
    r"InMemoryDexClassLoader|BulletinHelper|AlertDialogBuilder|SharedPreferences|"
    r"getSharedPreferences|AndroidUtilities|ApplicationLoader|SendMessagesHelper|"
    r"find_class|hook_all_methods|hook_method|TLRPC)\b|"
    r"/storage/emulated/0|/data/user/0/|/sdcard/)"
)

_ANDROID_PATH_PREFIXES = (
    "/storage/emulated/0/android/data/",
    "/storage/emulated/0/",
    "/storage/self/primary/",
    "/data/user/0/",
    "/data/data/",
    "/mnt/sdcard/",
    "/sdcard/",
)

# Verified top-level module bindings that exist directly in Desktop exd/python/.
_DIRECT_DESKTOP_TARGETS: Dict[str, Tuple[str, str]] = {
    "de.robv.android.xposed.XposedBridge": ("exd_xposed", "XposedBridge"),
    "de.robv.android.xposed.XposedHelpers": ("exd_xposed", "XposedHelpers"),
    "de.robv.android.xposed.XC_MethodHook": ("exd_xposed", "XC_MethodHook"),
    "de.robv.android.xposed.XC_MethodReplacement": ("exd_xposed", "XC_MethodReplacement"),
    "de.robv.android.xposed.MethodHookParam": ("exd_xposed", "MethodHookParam"),
    "de.robv.android.xposed.Unhook": ("exd_xposed", "Unhook"),
    "org.telegram.messenger.MessagesController": ("tgnet_bridge", "MessagesController"),
    "org.telegram.messenger.UserConfig": ("tgnet_bridge", "UserConfig"),
    "org.telegram.messenger.SendMessagesHelper": ("exd_android", "SendMessagesHelper"),
    "org.telegram.messenger.NotificationCenter": ("exd_android", "NotificationCenter"),
    "org.telegram.messenger.FileLoader": ("exd_android", "FileLoader"),
    "org.telegram.messenger.AndroidUtilities": ("molten_hook.adapters", "AndroidUtilities"),
    "org.telegram.messenger.ApplicationLoader": ("molten_hook.adapters", "ApplicationLoader"),
    "org.telegram.messenger.LocaleController": ("molten_hook.adapters", "LocaleController"),
    "org.telegram.messenger.MessageObject": ("molten_hook.adapters", "MessageObject"),
    "org.telegram.messenger.browser.Browser": ("molten_hook.adapters", "Browser"),
    "org.telegram.tgnet.ConnectionsManager": ("tgnet_bridge", "ConnectionsManager"),
    "org.telegram.tgnet.RequestDelegate": ("tgnet_bridge", "RequestDelegate"),
    "org.telegram.tgnet.TLRPC": ("molten_hook.adapters", "TLRPC"),
    "org.telegram.tgnet.TLObject": ("tl_runtime", "TLObject"),
    "org.telegram.ui.ChatActivity": ("tgnet_bridge", "ChatActivity"),
    "org.telegram.ui.ProfileActivity": ("tgnet_bridge", "ProfileActivity"),
    "org.telegram.ui.DialogsActivity": ("tgnet_bridge", "DialogsActivity"),
    "org.telegram.ui.Components.AudioPlayerAlert": ("exd_player", "AudioPlayerAlert"),
    "org.telegram.ui.Components.TranscribeButton": ("exd_player", "TranscribeButton"),
    "org.telegram.ui.Components.EditTextCaption": ("exd_player", "EditTextCaption"),
    "org.telegram.ui.Components.ChatActivityEnterView": ("exd_player", "ChatActivityEnterView"),
    "org.telegram.ui.Cells.DialogCell": ("exd_player", "DialogCell"),
    "org.telegram.ui.Cells.TextDetailCell": ("exd_profile", "TextDetailCell"),
    "org.telegram.ui.ActionBar.ActionBarMenuItem": ("exd_player", "ActionBarMenuItem"),
    "org.telegram.ui.ActionBar.ActionBarMenuSubItem": ("exd_player", "ActionBarMenuSubItem"),
    "org.telegram.ui.ActionBar.AlertDialog": ("ui.alert", "AlertDialogBuilder"),
    "org.telegram.ui.ActionBar.BottomSheet": ("android_views", "BottomSheet"),
    "org.telegram.ui.ActionBar.Theme": ("molten_hook.adapters", "Theme"),
    "org.telegram.ui.Components.BulletinFactory": ("ui.bulletin", "BulletinHelper"),
    "org.telegram.ui.Components.LayoutHelper": ("android_views", "LayoutHelper"),
    "org.telegram.ui.GroupCreateActivity": ("exd_pickers", "GroupCreateActivity"),
    "com.exteragram.messenger.ExteraConfig": ("exd_android", "ExteraConfig"),
    "com.exteragram.messenger.plugins.Plugin": ("exd_android", "Plugin"),
    "com.exteragram.messenger.plugins.PluginsController": ("exd_android", "PluginsController"),
    "com.exteragram.messenger.plugins.PythonPluginsEngine": ("exd_android", "PythonPluginsEngine"),
    "com.exteragram.messenger.plugins.BasePlugin": ("base_plugin", "BasePlugin"),
    "com.exteragram.messenger.plugins.hooks.HookFilter": ("exd_xposed", "HookFilter"),
    "com.exteragram.messenger.plugins.xposed.PyMethodHook": ("exd_xposed", "PyMethodHook"),
    "com.exteragram.messenger.plugins.xposed.PyMethodReplacement": ("exd_xposed", "PyMethodReplacement"),
    "com.exteragram.messenger.plugins.ui.components.InstallPluginBottomSheet": ("exd_android", "InstallPluginBottomSheet"),
    "app.exteraless.plugins.Plugin": ("exd_android", "Plugin"),
    "app.exteraless.plugins.PluginsController": ("exd_android", "PluginsController"),
    "app.exteraless.plugins.PythonPluginsEngine": ("exd_android", "PythonPluginsEngine"),
    "app.exteraless.plugins.BasePlugin": ("base_plugin", "BasePlugin"),
    "app.exteraless.plugins.xposed.PyMethodHook": ("exd_xposed", "PyMethodHook"),
    "app.exteraless.plugins.xposed.PyMethodReplacement": ("exd_xposed", "PyMethodReplacement"),
    "app.exteraless.plugins.xposed.HookFilter": ("exd_xposed", "HookFilter"),
    "android.content.ClipData": ("exd_android", "ClipData"),
    "android.content.ClipboardManager": ("exd_android", "ClipboardManager"),
    "android.content.DialogInterface": ("exd_android", "DialogInterface"),
    "android.content.SharedPreferences": ("molten_hook.adapters", "SharedPreferences"),
    "android.content.Context": ("molten_hook.adapters", "Context"),
    "android.content.Intent": ("molten_hook.adapters", "Intent"),
    "android.content.ContentResolver": ("exd_picker", "ContentResolver"),
    "android.content.pm.PackageManager": ("exd_context", "PackageManager"),
    "android.content.pm.PackageInfo": ("exd_context", "PackageInfo"),
    "android.content.pm.ApplicationInfo": ("exd_context", "ApplicationInfo"),
    "android.content.res.Configuration": ("exd_context", "Configuration"),
    "android.content.res.Resources": ("exd_context", "Resources"),
    "android.net.Uri": ("molten_hook.adapters", "Uri"),
    "android.net.ConnectivityManager": ("exd_context", "ConnectivityManager"),
    "android.net.NetworkInfo": ("exd_context", "NetworkInfo"),
    "android.media.AudioManager": ("exd_context", "AudioManager"),
    "android.app.ActivityManager": ("exd_context", "ActivityManager"),
    "android.app.NotificationManager": ("exd_context", "NotificationManager"),
    "android.app.AlertDialog": ("ui.alert", "AlertDialogBuilder"),
    "android.os.PowerManager": ("exd_context", "PowerManager"),
    "android.os.Handler": ("molten_hook.adapters", "Handler"),
    "android.os.Looper": ("molten_hook.adapters", "Looper"),
    "android.os.Bundle": ("molten_hook.adapters", "Bundle"),
    "android.os.Build": ("molten_hook.adapters", "Build"),
    "android.util.DisplayMetrics": ("exd_context", "DisplayMetrics"),
    "android.util.Log": ("molten_hook.adapters", "Log"),
    "android.text.InputType": ("exd_android", "InputType"),
    "android.graphics.BitmapFactory": ("exd_android", "BitmapFactory"),
    "android.graphics.PorterDuff": ("exd_android", "PorterDuff"),
    "android.graphics.PorterDuffColorFilter": ("exd_android", "PorterDuffColorFilter"),
    "android.graphics.PorterDuffXfermode": ("exd_android", "PorterDuffXfermode"),
    "android.graphics.Point": ("exd_context", "Point"),
    "android.graphics.Bitmap": ("android_views", "Bitmap"),
    "android.graphics.Canvas": ("android_views", "Canvas"),
    "android.graphics.Paint": ("android_views", "Paint"),
    "android.graphics.RectF": ("android_views", "RectF"),
    "android.graphics.Typeface": ("android_views", "Typeface"),
    "android.graphics.drawable.ColorDrawable": ("android_views", "ColorDrawable"),
    "android.graphics.drawable.GradientDrawable": ("android_views", "GradientDrawable"),
    "android.graphics.drawable.BitmapDrawable": ("android_views", "BitmapDrawable"),
    "android.graphics.drawable.LayerDrawable": ("android_views", "LayerDrawable"),
    "android.view.Display": ("exd_context", "Display"),
    "android.view.Window": ("exd_context", "Window"),
    "android.view.WindowManager": ("exd_context", "WindowManager"),
    "android.view.Gravity": ("android_views", "Gravity"),
    "android.view.View": ("android_views", "View"),
    "android.view.ViewGroup": ("android_views", "ViewGroup"),
    "android.view.inputmethod.InputMethodManager": ("exd_context", "InputMethodManager"),
    "android.widget.Toast": ("molten_hook.adapters", "Toast"),
    "android.widget.LinearLayout": ("android_views", "LinearLayout"),
    "android.widget.FrameLayout": ("android_views", "FrameLayout"),
    "android.widget.ScrollView": ("android_views", "ScrollView"),
    "android.widget.TextView": ("android_views", "TextView"),
    "android.widget.EditText": ("android_views", "EditText"),
    "android.widget.Button": ("android_views", "Button"),
    "android.widget.CheckBox": ("android_views", "CheckBox"),
    "android.widget.Switch": ("android_views", "Switch"),
    "android.widget.SeekBar": ("android_views", "SeekBar"),
    "android.widget.ProgressBar": ("android_views", "ProgressBar"),
    "android.widget.ImageView": ("android_views", "ImageView"),
    "android.webkit.WebView": ("exd_webview", "WebView"),
    "android.webkit.WebSettings": ("exd_webview", "WebSettings"),
    "android.webkit.ValueCallback": ("exd_webview", "ValueCallback"),
    "android.R": ("exd_android", "R"),
}

_TRACKED_CALL_NAMES = {
    "find_class": "hook_utils.find_class",
    "hook_method": "hook_utils.hook_method",
    "hook_all_methods": "hook_utils.hook_all_methods",
    "replace_method": "hook_utils.replace_method",
    "run_on_ui_thread": "android_utils.run_on_ui_thread",
    "run_on_queue": "client_utils.run_on_queue",
    "send_message": "client_utils.send_message",
    "send_text": "client_utils.send_text",
    "edit_message": "client_utils.edit_message",
    "send_request": "client_utils.send_request",
    "get_messages_controller": "client_utils.get_messages_controller",
    "get_connections_manager": "client_utils.get_connections_manager",
    "get_user_config": "client_utils.get_user_config",
    "get_current_dialog_id": "client_utils.get_current_dialog_id",
    "AlertDialogBuilder": "ui.alert.AlertDialogBuilder",
    "MenuItemData": "base_plugin.MenuItemData",
    "getSharedPreferences": "getSharedPreferences",
}

_TRACKED_ATTR_PREFIXES = (
    "client_utils.",
    "hook_utils.",
    "android_utils.",
    "BulletinHelper.",
    "XposedHelpers.",
    "XposedBridge.",
    "Toast.",
    "AndroidUtilities.",
    "TLRPC.",
)


def _attr_dotted_name(node: ast.AST) -> Optional[str]:
    parts: List[str] = []
    cur: Optional[ast.AST] = node
    while isinstance(cur, ast.Attribute):
        parts.append(cur.attr)
        cur = cur.value
    if isinstance(cur, ast.Name):
        parts.append(cur.id)
        return ".".join(reversed(parts))
    return None


def _is_android_path(value: str) -> bool:
    low = value.lower()
    return any(low.startswith(prefix) for prefix in _ANDROID_PATH_PREFIXES)


def _build_line_offsets(source: str) -> List[int]:
    offsets = [0]
    for line in source.splitlines(keepends=True):
        offsets.append(offsets[-1] + len(line))
    return offsets


def _pos_to_char_index(lines: Sequence[str], offsets: Sequence[int], lineno: int, col_byte: int) -> int:
    idx = lineno - 1
    if idx < 0:
        return 0
    if idx >= len(lines):
        return offsets[-1]
    line_bytes = lines[idx].encode("utf-8")
    clamped = max(0, min(col_byte, len(line_bytes)))
    char_col = len(line_bytes[:clamped].decode("utf-8", errors="ignore"))
    return offsets[idx] + char_col


def _is_docstring_node(node: ast.AST, parent: Optional[ast.AST]) -> bool:
    if not isinstance(node, ast.Constant) or not isinstance(node.value, str):
        return False
    if not isinstance(parent, ast.Expr):
        return False
    return True


def _build_parent_map(tree: ast.AST) -> Dict[int, ast.AST]:
    parents: Dict[int, ast.AST] = {}
    for parent in ast.walk(tree):
        for child in ast.iter_child_nodes(parent):
            parents[id(child)] = parent
    return parents


def detect_android_plugin(source: str) -> bool:
    """Return True if the Python source appears to target Android Telegram / plugin SDK."""
    if not source or not source.strip():
        return False
    try:
        tree = ast.parse(source)
    except SyntaxError:
        return bool(_ANDROID_REGEX.search(source))

    sdk_seen = False
    for node in ast.walk(tree):
        if isinstance(node, ast.ImportFrom) and node.module:
            mod = node.module
            if mod.startswith(_ANDROID_MODULE_PREFIXES):
                return True
            if mod in _ANDROID_SDK_MODULES or mod.startswith("ui."):
                sdk_seen = True
        elif isinstance(node, ast.Import):
            for alias in node.names:
                if alias.name.startswith(_ANDROID_MODULE_PREFIXES):
                    return True
                if alias.name in _ANDROID_SDK_MODULES or alias.name.startswith("ui."):
                    sdk_seen = True
        elif isinstance(node, ast.Constant) and isinstance(node.value, str):
            val = node.value
            if _is_android_path(val):
                return True
            if val.startswith(("org.telegram.", "com.exteragram.", "app.exteraless.", "de.robv.android.xposed.", "android.")):
                return True

    if sdk_seen:
        return True
    return bool(_ANDROID_REGEX.search(source))


def _insert_header_position(source: str, tree: ast.Module) -> int:
    """Find safe insertion offset strictly after shebang, encoding, docstring, and __future__ imports."""
    lines = source.splitlines(keepends=True)
    offsets = _build_line_offsets(source)
    after_line = 0

    if lines and lines[0].startswith("#!"):
        after_line = 1
    if len(lines) > after_line and re.match(r"^#.*coding[:=]\s*[-\w.]+", lines[after_line]):
        after_line += 1

    for stmt in tree.body:
        if (
            isinstance(stmt, ast.Expr)
            and isinstance(stmt.value, ast.Constant)
            and isinstance(stmt.value.value, str)
            and stmt is tree.body[0]
        ):
            after_line = max(after_line, getattr(stmt, "end_lineno", stmt.lineno))
            continue
        if isinstance(stmt, ast.ImportFrom) and stmt.module == "__future__":
            after_line = max(after_line, getattr(stmt, "end_lineno", stmt.lineno))
            continue
        break

    if after_line >= len(offsets):
        return offsets[-1]
    return offsets[after_line]


def _count_statuses(entries: Sequence[TranslationEntry]) -> Tuple[int, int, int]:
    mapped = 0
    adapted = 0
    unsupported = 0
    for entry in entries:
        if entry.status == "mapped":
            mapped += 1
        elif entry.status == "adapted":
            adapted += 1
        elif entry.status == "unsupported":
            unsupported += 1
    return mapped, adapted, unsupported


def translate_source(
    source: str,
    *,
    plugin_id: str = "",
    filename: str = "<plugin>",
) -> Tuple[str, TranslationReport]:
    """Deterministically rewrite Android plugin source for Desktop compatibility.

    Guarantees valid Python output: validates rewritten code with ast.parse()
    and compile(), falling back cleanly to the unmodified source with a warning
    if an edge case would ever produce invalid syntax.
    """
    is_android = detect_android_plugin(source)
    entries: List[TranslationEntry] = []
    warnings: List[str] = []

    if not source.strip():
        return source, TranslationReport(
            plugin_path=filename,
            is_android=False,
            translated_count=0,
            adapted_count=0,
            unsupported_count=0,
            entries=[],
            warnings=[],
        )

    try:
        tree = ast.parse(source, filename=filename)
    except SyntaxError as exc:
        warnings.append(f"Input syntax error at line {exc.lineno}: {exc.msg}; left source untouched.")
        return source, TranslationReport(
            plugin_path=filename,
            is_android=is_android,
            translated_count=0,
            adapted_count=0,
            unsupported_count=0,
            entries=entries,
            warnings=warnings,
        )

    reg = get_registry()
    lines = source.splitlines(keepends=True)
    offsets = _build_line_offsets(source)
    parents = _build_parent_map(tree)
    edits: List[Tuple[int, int, str]] = []
    needed_helpers: set = set()
    plugin_tag = plugin_id or os.path.splitext(os.path.basename(filename))[0] or "default"

    def add_edit(node: ast.AST, replacement: str) -> None:
        end_lineno = getattr(node, "end_lineno", None)
        end_col = getattr(node, "end_col_offset", None)
        if end_lineno is None or end_col is None:
            return
        start = _pos_to_char_index(lines, offsets, node.lineno, node.col_offset)
        end = _pos_to_char_index(lines, offsets, end_lineno, end_col)
        if start < end:
            edits.append((start, end, replacement))

    def record(lineno: int, symbol: str, target: str, kind: str, status: str, note: str = "") -> None:
        entries.append(
            TranslationEntry(
                lineno=lineno,
                android_symbol=symbol,
                desktop_target=target,
                kind=kind,
                status=status,
                note=note,
            )
        )

    # Walk in deterministic line/column order.
    nodes = sorted(
        (n for n in ast.walk(tree) if hasattr(n, "lineno") and hasattr(n, "col_offset")),
        key=lambda n: (n.lineno, n.col_offset),
    )

    for node in nodes:
        if isinstance(node, ast.ImportFrom):
            mod = node.module or ""
            if node.level > 0 or not mod:
                continue

            if mod.startswith(_ANDROID_MODULE_PREFIXES) and not mod.startswith(("java.", "javax.")):
                indent = " " * node.col_offset
                groups: Dict[str, List[str]] = {}
                unsupported_lines: List[str] = []
                unchanged_names: List[str] = []
                changed_any = False

                for alias in node.names:
                    imported = alias.name
                    bound = alias.asname or imported
                    if imported == "*":
                        mapping = reg.resolve(mod + ".")
                        if mapping is not None and mapping.status == "unsupported":
                            record(node.lineno, f"{mod}.*", mapping.desktop_target, "import", "unsupported", mapping.note)
                            warnings.append(f"Line {node.lineno}: unsupported wildcard import {mod}.*")
                            unchanged_names.append("*")
                        else:
                            target = mapping.desktop_target if mapping else mod
                            record(node.lineno, f"{mod}.*", target, "import", "adapted", "Wildcard import kept for runtime shim resolution.")
                            unchanged_names.append("*")
                        continue

                    fqn = f"{mod}.{imported}"
                    direct = _DIRECT_DESKTOP_TARGETS.get(fqn)
                    mapping = reg.resolve(fqn)

                    if mapping is not None and mapping.status == "unsupported":
                        record(node.lineno, fqn, mapping.desktop_target, "import", "unsupported", mapping.note)
                        warnings.append(f"Line {node.lineno}: {fqn} is unsupported on Desktop; bound safe placeholder.")
                        needed_helpers.add("unsupported_symbol")
                        unsupported_lines.append(f"{bound} = _mh_unsupported({fqn!r})")
                        changed_any = True
                    elif direct is not None:
                        dst_mod, dst_sym = direct
                        if dst_mod == mod and dst_sym == imported:
                            unchanged_names.append(
                                f"{imported} as {alias.asname}" if alias.asname else imported
                            )
                        else:
                            item_expr = dst_sym if dst_sym == bound else f"{dst_sym} as {bound}"
                            groups.setdefault(dst_mod, []).append(item_expr)
                            changed_any = True
                        status = mapping.status if mapping is not None else "mapped"
                        note = mapping.note if mapping is not None else ""
                        record(node.lineno, fqn, f"{dst_mod}.{dst_sym}", "import", status, note)
                    elif mapping is not None:
                        record(node.lineno, fqn, mapping.desktop_target, "import", mapping.status, mapping.note)
                        unchanged_names.append(
                            f"{imported} as {alias.asname}" if alias.asname else imported
                        )
                    else:
                        record(node.lineno, fqn, fqn, "import", "adapted", "Left for runtime compatibility shim.")
                        unchanged_names.append(
                            f"{imported} as {alias.asname}" if alias.asname else imported
                        )

                if changed_any:
                    new_stmts: List[str] = []
                    for dst_mod in sorted(groups):
                        new_stmts.append(f"from {dst_mod} import {', '.join(groups[dst_mod])}")
                    if unchanged_names:
                        new_stmts.append(f"from {mod} import {', '.join(unchanged_names)}")
                    new_stmts.extend(unsupported_lines)
                    # Only rewrite when single-statement replacement stays syntactically valid.
                    parent = parents.get(id(node))
                    can_multiline = isinstance(parent, (ast.Module, ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef, ast.If, ast.Try, ast.For, ast.While, ast.With))
                    if can_multiline:
                        replacement = f"\n{indent}".join(new_stmts)
                        add_edit(node, replacement)
                    else:
                        warnings.append(f"Line {node.lineno}: kept import {mod} unchanged due to compound context.")

            elif mod in _ANDROID_SDK_MODULES or mod.startswith("ui."):
                for alias in node.names:
                    fqn = f"{mod}.{alias.name}"
                    mapping = reg.resolve(fqn)
                    if mapping is not None:
                        record(node.lineno, fqn, mapping.desktop_target, "import", mapping.status, mapping.note)

        elif isinstance(node, ast.Import):
            indent = " " * node.col_offset
            new_lines: List[str] = []
            changed_any = False
            for alias in node.names:
                name = alias.name
                bound = alias.asname
                if name.startswith(_ANDROID_MODULE_PREFIXES) and not name.startswith(("java.", "javax.")):
                    mapping = reg.resolve(name)
                    direct = _DIRECT_DESKTOP_TARGETS.get(name)
                    if mapping is not None and mapping.status == "unsupported":
                        record(node.lineno, name, mapping.desktop_target, "import", "unsupported", mapping.note)
                        warnings.append(f"Line {node.lineno}: {name} is unsupported on Desktop.")
                        if bound:
                            needed_helpers.add("unsupported_symbol")
                            new_lines.append(f"{bound} = _mh_unsupported({name!r})")
                            changed_any = True
                        else:
                            new_lines.append(f"import {name}")
                    elif bound and direct is not None:
                        dst_mod, dst_sym = direct
                        item = dst_sym if dst_sym == bound else f"{dst_sym} as {bound}"
                        new_lines.append(f"from {dst_mod} import {item}")
                        changed_any = True
                        record(
                            node.lineno,
                            name,
                            f"{dst_mod}.{dst_sym}",
                            "import",
                            mapping.status if mapping else "mapped",
                            mapping.note if mapping else "",
                        )
                    elif mapping is not None:
                        record(node.lineno, name, mapping.desktop_target, "import", mapping.status, mapping.note)
                        new_lines.append(f"import {name} as {bound}" if bound else f"import {name}")
                elif name in _ANDROID_SDK_MODULES or name.startswith("ui."):
                    mapping = reg.resolve(name)
                    if mapping is not None:
                        record(node.lineno, name, mapping.desktop_target, "import", mapping.status, mapping.note)
                    new_lines.append(f"import {name} as {bound}" if bound else f"import {name}")

            if changed_any and len(new_lines) == len(node.names):
                add_edit(node, f"\n{indent}".join(new_lines))

        elif isinstance(node, ast.Call):
            dotted = _attr_dotted_name(node.func)
            if not dotted:
                continue

            # Track calls on known Android/SDK functions and hooks.
            canonical = _TRACKED_CALL_NAMES.get(dotted)
            if canonical is not None:
                mapping = reg.resolve(canonical)
                if mapping is not None:
                    record(node.lineno, dotted, mapping.desktop_target, mapping.kind, mapping.status, mapping.note)
            elif dotted.startswith(_TRACKED_ATTR_PREFIXES):
                lookup_name = dotted
                if dotted.startswith("BulletinHelper."):
                    lookup_name = f"ui.bulletin.{dotted}"
                elif dotted.startswith("XposedHelpers."):
                    lookup_name = f"de.robv.android.xposed.{dotted}"
                elif dotted.startswith("XposedBridge."):
                    lookup_name = f"de.robv.android.xposed.{dotted}"
                elif dotted.startswith("Toast."):
                    lookup_name = f"android.widget.{dotted}"
                elif dotted.startswith("AndroidUtilities."):
                    lookup_name = f"org.telegram.messenger.{dotted}"
                elif dotted.startswith("TLRPC."):
                    lookup_name = f"org.telegram.tgnet.{dotted}"
                mapping = reg.resolve(lookup_name)
                if mapping is not None:
                    record(node.lineno, dotted, mapping.desktop_target, mapping.kind, mapping.status, mapping.note)

            # Inspect class string literal passed to find_class / findClass / findAndHookMethod / jclass.
            short_fn = dotted.rsplit(".", 1)[-1]
            if short_fn in ("find_class", "findClass", "findClassIfExists", "findAndHookMethod", "jclass"):
                if node.args and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
                    class_name = node.args[0].value
                    cls_mapping = reg.resolve(class_name)
                    if cls_mapping is not None:
                        record(
                            node.args[0].lineno,
                            class_name,
                            cls_mapping.desktop_target,
                            "class",
                            cls_mapping.status,
                            cls_mapping.note,
                        )
                        if cls_mapping.status == "unsupported":
                            warnings.append(f"Line {node.args[0].lineno}: class {class_name} is unsupported on Desktop.")

            # Rewrite direct android.widget.Toast.makeText(...) references when safe.
            if dotted == "Toast.makeText" or dotted == "android.widget.Toast.makeText":
                needed_helpers.add("show_toast")
                # Keep original .show() chain compatibility by returning Toast._ToastInstance.
                if len(node.args) >= 2:
                    args_src = []
                    for a in node.args:
                        s = _pos_to_char_index(lines, offsets, a.lineno, a.col_offset)
                        e = _pos_to_char_index(lines, offsets, a.end_lineno, a.end_col_offset)
                        args_src.append(source[s:e])
                    add_edit(node, f"_mh_toast({', '.join(args_src)})")

        elif isinstance(node, ast.Constant) and isinstance(node.value, str):
            val = node.value
            if not _is_android_path(val):
                continue
            parent = parents.get(id(node))
            if _is_docstring_node(node, parent):
                continue
            # Do not rewrite dict keys, match patterns, annotations, or joined f-string parts.
            if isinstance(parent, (ast.JoinedStr, ast.FormattedValue, ast.AnnAssign)):
                continue
            if isinstance(parent, ast.Dict) and node in parent.keys:
                continue
            # Skip already-wrapped calls to map_android_path.
            if isinstance(parent, ast.Call):
                call_name = _attr_dotted_name(parent.func) or ""
                if call_name in ("_mh_map_path", "map_path", "map_android_path"):
                    continue
            mapping = reg.resolve(val)
            record(
                node.lineno,
                val,
                mapping.desktop_target if mapping else "exd_runtime.map_path",
                "path",
                "adapted",
                mapping.note if mapping else "Android filesystem path wrapped for Desktop mapping.",
            )
            needed_helpers.add("map_android_path")
            add_edit(node, f"_mh_map_path({val!r}, {plugin_tag!r})")

    # Remove any overlapping edits cleanly (keep earliest, wider span).
    edits.sort(key=lambda item: (item[0], -(item[1] - item[0])))
    filtered: List[Tuple[int, int, str]] = []
    last_end = -1
    for start, end, repl in edits:
        if start < last_end:
            continue
        filtered.append((start, end, repl))
        last_end = end

    # Apply edits from end to start so offsets stay exact.
    rewritten = source
    for start, end, repl in reversed(filtered):
        rewritten = rewritten[:start] + repl + rewritten[end:]

    # Inject minimal MoltenHook compatibility imports ONLY when needed,
    # inside the syntax safety guard so we can never emit invalid Python.
    try:
        if needed_helpers:
            helper_lines: List[str] = []
            if "map_android_path" in needed_helpers:
                helper_lines.append("from molten_hook.adapters import map_android_path as _mh_map_path")
            if "unsupported_symbol" in needed_helpers:
                helper_lines.append("from molten_hook.adapters import unsupported_symbol as _mh_unsupported")
            if "show_toast" in needed_helpers:
                helper_lines.append("from molten_hook.adapters import Toast as _MhToast")
                helper_lines.append("_mh_toast = _MhToast.makeText")
            header = "\n".join(helper_lines) + "\n"
            insert_at = _insert_header_position(rewritten, ast.parse(rewritten, filename=filename))
            rewritten = rewritten[:insert_at] + header + rewritten[insert_at:]

        ast.parse(rewritten, filename=filename)
        compile(rewritten, filename, "exec")
    except SyntaxError as exc:
        warnings.append(
            f"MoltenHook safety fallback: rewrite produced syntax error at line {exc.lineno} "
            f"({exc.msg}); returned original source."
        )
        rewritten = source

    mapped_count, adapted_count, unsupported_count = _count_statuses(entries)
    report = TranslationReport(
        plugin_path=filename,
        is_android=is_android,
        translated_count=mapped_count,
        adapted_count=adapted_count,
        unsupported_count=unsupported_count,
        entries=entries,
        warnings=warnings,
    )
    return rewritten, report


def translate_file(src_path: str, dst_path: Optional[str] = None) -> Tuple[str, TranslationReport]:
    """Read a plugin file, translate it via MoltenHook, and optionally write dst_path."""
    with open(src_path, "r", encoding="utf-8", errors="replace") as handle:
        source = handle.read()
    plugin_id = os.path.splitext(os.path.basename(src_path))[0]
    translated, report = translate_source(source, plugin_id=plugin_id, filename=src_path)
    if dst_path:
        dst_dir = os.path.dirname(os.path.abspath(dst_path))
        if dst_dir:
            os.makedirs(dst_dir, exist_ok=True)
        with open(dst_path, "w", encoding="utf-8") as handle:
            handle.write(translated)
    return translated, report


def translate_class(android_class: str) -> Optional[str]:
    """Resolve an Android class name to its Desktop target string, or None."""
    return get_registry().resolve_class(android_class)


def translate_call(android_symbol: str, *args: Any, **kwargs: Any) -> Any:
    """Execute a live Android command translated through registry, HookEngine, and adapters."""
    mapping: Optional[CommandMapping] = get_registry().resolve(android_symbol)

    def _invoke(*call_args: Any, **call_kwargs: Any) -> Any:
        if mapping is None:
            return adapters.unsupported_call(android_symbol, *call_args, **call_kwargs)
        if mapping.status == "unsupported":
            return adapters.unsupported_call(android_symbol, *call_args, **call_kwargs)
        adapter_fn = adapters.resolve_adapter(mapping.adapter) if mapping.adapter else None
        if adapter_fn is not None:
            return adapter_fn(*call_args, **call_kwargs)
        # Fallback: attempt direct resolution of Desktop module.attribute.
        parts = mapping.desktop_target.split(".")
        if len(parts) >= 2:
            for split_idx in range(len(parts) - 1, 0, -1):
                mod_name = ".".join(parts[:split_idx])
                mod = adapters._try_import(mod_name)
                if mod is None:
                    continue
                obj: Any = mod
                for attr in parts[split_idx:]:
                    obj = getattr(obj, attr, None)
                    if obj is None:
                        break
                if callable(obj):
                    return obj(*call_args, **call_kwargs)
        return adapters.unsupported_call(android_symbol, *call_args, **call_kwargs)

    return get_engine().dispatch(f"cmd:{android_symbol}", _invoke, *args, **kwargs)

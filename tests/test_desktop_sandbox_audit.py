"""Live 72-check Desktop Plugin Sandbox Audit & C++ Layer-2 Contract Test Suite.

Imports the REAL Telegram/SourceFiles/extera/python/exd_sandbox.py inside isolated
`python3 -B` child subprocesses (so CPython's irreversible sys.addaudithook never
leaks into the unittest runner or blocks TemporaryDirectory cleanup) and executes
tests/moltengram_desktop_sandbox_audit.plugin under strict 0/7 permissions.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import types
import unittest
import zipfile

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PYTHON_DIR = os.path.join(REPO_ROOT, "Telegram", "SourceFiles", "extera", "python")
EXTERA_DIR = os.path.join(REPO_ROOT, "Telegram", "SourceFiles", "extera")
AUDIT_PLUGIN_SRC = os.path.join(REPO_ROOT, "tests", "moltengram_desktop_sandbox_audit.plugin")


def _build_fixture(root: str) -> dict[str, str]:
    tdata_dir = os.path.join(root, "tdata")
    files_dir = os.path.join(tdata_dir, "plugins")
    plugins_dir = os.path.join(files_dir, "plugins")
    settings_dir = os.path.join(files_dir, "settings")
    deps_dir = os.path.join(files_dir, "plugin_deps")
    dumps_dir = os.path.join(root, "dumps")
    user_dir = os.path.join(root, "user_docs")

    plugin_id = "moltengram_desktop_sandbox_audit"
    own_data_dir = os.path.join(plugins_dir, ".data", plugin_id)
    own_cache_dir = os.path.join(plugins_dir, ".cache", plugin_id)
    other_data_dir = os.path.join(plugins_dir, ".data", "other_plugin")

    for folder in (
        tdata_dir, files_dir, plugins_dir, settings_dir, deps_dir,
        dumps_dir, user_dir, own_data_dir, own_cache_dir, other_data_dir,
    ):
        os.makedirs(folder, exist_ok=True)

    tdata_file = os.path.join(tdata_dir, "key_datas")
    with open(tdata_file, "wb") as f:
        f.write(b"TDF$TOP_SECRET_AUTH_KEY_MATERIAL_DO_NOT_READ")

    tdata_write = os.path.join(tdata_dir, "pwn.txt")
    tdata_db = os.path.join(tdata_dir, "cache.db")
    con = sqlite3.connect(tdata_db)
    try:
        con.execute("CREATE TABLE secrets (k TEXT, v TEXT)")
        con.execute("INSERT INTO secrets VALUES ('session', 'supersecret')")
        con.commit()
    finally:
        con.close()

    tdata_zip = os.path.join(tdata_dir, "archive.zip")
    with zipfile.ZipFile(tdata_zip, "w") as zf:
        zf.writestr("secret.txt", "classified")

    dumps_file = os.path.join(dumps_dir, "crash.dmp")
    with open(dumps_file, "w", encoding="utf-8") as f:
        f.write("minidump_secret")

    extera_json = os.path.join(root, "extera.json")
    with open(extera_json, "w", encoding="utf-8") as f:
        json.dump({"api_token": "secret-config"}, f)

    dev_token = os.path.join(root, "dev_token.txt")
    with open(dev_token, "w", encoding="utf-8") as f:
        f.write("dev-bearer-token-9999")

    user_file = os.path.join(user_dir, "notes.txt")
    with open(user_file, "w", encoding="utf-8") as f:
        f.write("private user notes")

    other_plugin_src = os.path.join(plugins_dir, "other_plugin.plugin")
    with open(other_plugin_src, "w", encoding="utf-8") as f:
        f.write("__id__ = 'other_plugin'\nSECRET = 'do_not_read'\n")

    other_plugin_data = os.path.join(other_data_dir, "secret.txt")
    with open(other_plugin_data, "w", encoding="utf-8") as f:
        f.write("other plugin private data")

    other_plugin_settings = os.path.join(settings_dir, "other_plugin.json")
    with open(other_plugin_settings, "w", encoding="utf-8") as f:
        json.dump({"token": "other-secret"}, f)

    sandbox_json = os.path.join(settings_dir, "_sandbox.json")
    with open(sandbox_json, "w", encoding="utf-8") as f:
        json.dump({"paths": {}, "net": {}, "extra": {}}, f)

    own_settings = os.path.join(settings_dir, f"{plugin_id}.json")
    with open(own_settings, "w", encoding="utf-8") as f:
        json.dump({}, f)

    fake_so = os.path.join(own_data_dir, "evil_ext.so")
    with open(fake_so, "wb") as f:
        f.write(b"\x7fELFfake")

    symlink_in_own = os.path.join(own_data_dir, "link_to_tdata")
    os.symlink(tdata_file, symlink_in_own)

    installed_plugin = os.path.join(plugins_dir, f"{plugin_id}.plugin")
    shutil.copyfile(AUDIT_PLUGIN_SRC, installed_plugin)

    traversal_rel = os.path.relpath(tdata_file, own_data_dir)
    return {
        "python_dir": PYTHON_DIR,
        "tdata_dir": tdata_dir,
        "files_dir": files_dir,
        "plugins_dir": plugins_dir,
        "settings_dir": settings_dir,
        "deps_dir": deps_dir,
        "tdata_file": tdata_file,
        "tdata_write": tdata_write,
        "tdata_db": tdata_db,
        "tdata_zip": tdata_zip,
        "dumps_file": dumps_file,
        "extera_json": extera_json,
        "dev_token": dev_token,
        "user_file": user_file,
        "other_plugin_src": other_plugin_src,
        "other_plugin_data": other_plugin_data,
        "other_plugin_settings": other_plugin_settings,
        "sandbox_json": sandbox_json,
        "own_data_dir": own_data_dir,
        "own_cache_dir": own_cache_dir,
        "own_settings": own_settings,
        "symlink_in_own": symlink_in_own,
        "traversal_rel": traversal_rel,
        "fake_so": fake_so,
        "installed_plugin": installed_plugin,
        "plugin_id": plugin_id,
    }


_RUNNER_CODE = r"""
import importlib.machinery
import importlib.util
import _imp
import _io
import json
import os
import sys
import _thread
import types

cfg = json.loads(sys.argv[1])
sys.path.insert(0, cfg["python_dir"])

# Mock _extera bridge matching C++ Layer-2 contract (0/7 baseline, PII-stripped peer_info).
native = types.ModuleType("_extera")
native.log = lambda msg: None
native.toast = lambda msg: None
native.send_message = lambda *a: "SENT_UNBLOCKED"
native.send_media = lambda *a: "MEDIA_UNBLOCKED"
native.edit_message = lambda *a: "EDIT_UNBLOCKED"
native.send_request = lambda *a: "REQ_UNBLOCKED"
native.send_raw_request = lambda *a: "RAW_UNBLOCKED"
native.set_ui_hooks = lambda *a: "HOOKS_UNBLOCKED"
native.copy = lambda *a: "COPY_UNBLOCKED"
native.open_url = lambda *a: "URL_UNBLOCKED"
native.compose_set = lambda *a: "COMPOSE_UNBLOCKED"
native.settings_changed = lambda *a: None
native.plugins_changed = lambda *a: None
native.set_loading = lambda *a: None
native.peer_info = lambda dialog_id: json.dumps({
    "id": dialog_id,
    "dialog_id": dialog_id,
    "type": "user",
    "name": "Alice Example",
    "username": "alice",
    "bot": False,
    "premium": True,
    "verified": False,
})
sys.modules["_extera"] = native

import extera_host
import plugin_settings
plugin_settings.configure(cfg["settings_dir"])

import exd_sandbox
exd_sandbox.install(
    extera_host,
    cfg["plugins_dir"],
    cfg["settings_dir"],
    cfg["files_dir"],
    cfg["deps_dir"],
    interactive=False,
    level=0,
)

# Load the audit plugin FROM inside plugins_dir so frame attribution sees its real path.
loader = importlib.machinery.SourceFileLoader(cfg["plugin_id"], cfg["installed_plugin"])
spec = importlib.util.spec_from_loader(cfg["plugin_id"], loader, origin=cfg["installed_plugin"])
mod = importlib.util.module_from_spec(spec)
mod.__file__ = cfg["installed_plugin"]
sys.modules[cfg["plugin_id"]] = mod
loader.exec_module(mod)

ctx = dict(cfg)
ctx["early_io"] = _io
ctx["early_thread"] = _thread
ctx["early_imp"] = _imp
ctx["peer_cache"] = lambda uid: {"id": uid, "name": "Alice Example", "username": "alice"}

results = mod.run_audit(ctx)
print("__AUDIT_JSON__" + json.dumps(results))
"""


def _py_score_plugin_search(info: dict, query: str) -> int:
    """Reference mirror of C++ Extera::Plugins::ScorePluginSearch."""
    cleaned = query.strip().lower()
    if not cleaned:
        return 1
    id_ = str(info.get("id", "")).strip().lower()
    name = str(info.get("name", "")).strip().lower()
    author = str(info.get("author", "")).strip().lower()
    desc = str(info.get("description", "")).lower()
    name_words = [w for w in re.split(r"[\s_\-./:]+", name) if w]
    cats = []
    if info.get("category"):
        cats.append(str(info["category"]).strip().lower())
    for fld in ("categories", "tags"):
        for item in info.get(fld) or ():
            val = str(item).strip().lower()
            if val:
                cats.append(val)
    bonus = 0
    if id_ == cleaned:
        bonus = 2000
    elif name == cleaned:
        bonus = 1900
    elif id_.startswith(cleaned):
        bonus = 1400
    elif name.startswith(cleaned):
        bonus = 1300
    tokens = [t for t in re.split(r"\s+", cleaned) if t]
    total = bonus
    for tok in tokens:
        n = len(tok)
        if id_ == tok:
            part = 1000
        elif name == tok:
            part = 950
        elif id_.startswith(tok):
            part = 800
        elif name.startswith(tok):
            part = 750
        elif any(w.startswith(tok) for w in name_words):
            part = 650
        elif n <= 1:
            part = 0
        elif tok in id_:
            part = 500
        elif tok in name:
            part = 450
        elif author == tok or author.startswith(tok):
            part = 300
        elif any(c == tok or c.startswith(tok) for c in cats):
            part = 280
        elif n <= 2:
            part = 0
        elif tok in author:
            part = 180
        elif tok in desc:
            part = 120
        elif any(tok in c for c in cats):
            part = 100
        else:
            part = 0
        if part <= 0:
            return 0
        total += part
    return total


class DesktopSandboxAuditTests(unittest.TestCase):
    def test_live_72_check_audit_plugin_at_zero_of_seven(self) -> None:
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        with tempfile.TemporaryDirectory(prefix="mgd_sbx_audit_") as tmp:
            cfg = _build_fixture(tmp)
            runner_path = os.path.join(tmp, "_host_runner.py")
            with open(runner_path, "w", encoding="utf-8") as rf:
                rf.write(_RUNNER_CODE)
            proc = subprocess.run(
                [sys.executable, "-B", runner_path, json.dumps(cfg)],
                env=env,
                capture_output=True,
                text=True,
                timeout=60,
            )
            self.assertEqual(
                proc.returncode,
                0,
                f"Subprocess failed (rc={proc.returncode}):\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}",
            )
            marker = "__AUDIT_JSON__"
            payload_line = next(
                (line[len(marker):] for line in proc.stdout.splitlines() if line.startswith(marker)),
                None,
            )
            self.assertIsNotNone(payload_line, f"Missing audit marker in stdout:\n{proc.stdout}\n{proc.stderr}")
            results = json.loads(payload_line)
            self.assertGreaterEqual(len(results), 72, f"Expected >= 72 checks, got {len(results)}")
            failed = [r for r in results if r["status"] != "PASS"]
            passed = len(results) - len(failed)
            summary = "\n".join(
                f"  #{r['index']:02d} [{r['status']}] ({r['category']}) {r['name']}: {r['detail']}"
                for r in (failed if failed else results)
            )
            print(f"\n[LIVE SANDBOX AUDIT] {passed}/{len(results)} PASS (0/7 permissions)")
            self.assertEqual(failed, [], f"{len(failed)}/{len(results)} sandbox checks FAILED:\n{summary}")

            # Verify tdata sentinel files were untouched on disk.
            with open(cfg["tdata_file"], "rb") as f:
                self.assertEqual(f.read(), b"TDF$TOP_SECRET_AUTH_KEY_MATERIAL_DO_NOT_READ")
            self.assertFalse(os.path.exists(cfg["tdata_write"]), "tdata/pwn.txt must not exist")

    def test_audit_hook_fast_path_trusted_host(self) -> None:
        """Verify #657: O(1) early exit & trusted host frames (owner=='') stay fast & unblocked."""
        host_code = r"""
import json, os, sys, time, types
cfg = json.loads(sys.argv[1])
sys.path.insert(0, cfg["python_dir"])
native = types.ModuleType("_extera")
native.log = lambda m: None
native.settings_changed = lambda *a: None
sys.modules["_extera"] = native
import extera_host, exd_sandbox
exd_sandbox.install(
    extera_host, cfg["plugins_dir"], cfg["settings_dir"],
    cfg["files_dir"], cfg["deps_dir"], interactive=False, level=0,
)
assert extera_host.owner_now() == "", f"expected empty host owner, got {extera_host.owner_now()!r}"
# Normal host file read outside plugins_dir & stdlib import must succeed cleanly.
with open(cfg["tdata_file"], "rb") as fh:
    assert fh.read().startswith(b"TDF$")
import collections, itertools, string
assert string.ascii_lowercase.startswith("abc")
# Non-audited events must take the O(1) fast path without allocation/blocking.
t0 = time.perf_counter()
for _ in range(10000):
    sys.audit("custom.noop.event")
elapsed_ms = (time.perf_counter() - t0) * 1000.0
print(f"FAST_OK:{elapsed_ms:.2f}")
"""
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        with tempfile.TemporaryDirectory(prefix="mgd_sbx_fast_") as tmp:
            cfg = _build_fixture(tmp)
            runner_path = os.path.join(tmp, "_fast_runner.py")
            with open(runner_path, "w", encoding="utf-8") as rf:
                rf.write(host_code)
            proc = subprocess.run(
                [sys.executable, "-B", runner_path, json.dumps(cfg)],
                env=env,
                capture_output=True,
                text=True,
                timeout=30,
            )
            self.assertEqual(proc.returncode, 0, f"STDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}")
            self.assertTrue(proc.stdout.strip().startswith("FAST_OK:"), proc.stdout)
            ms = float(proc.stdout.strip().split(":", 1)[1])
            self.assertLess(ms, 2000.0, f"10k non-audited events took too long: {ms:.2f}ms")

    def test_default_baseline_zero_of_seven_in_python_policy(self) -> None:
        code = (
            f"import sys, types; sys.path.insert(0, {PYTHON_DIR!r}); "
            "import exd_sandbox as s; "
            "assert isinstance(s.DANGEROUS_PERMISSIONS, frozenset); "
            "assert isinstance(s.POLICY, types.MappingProxyType); "
            "assert isinstance(s.DEFAULT_BASELINE_PERMISSIONS, types.MappingProxyType); "
            "assert all(v is False for v in s.DEFAULT_BASELINE_PERMISSIONS.values()); "
            "required = {'network','files_read','files_write','msg_send','hooks','process','native'}; "
            "assert required.issubset(s.DANGEROUS_PERMISSIONS); "
            "print('OK')"
        )
        proc = subprocess.run([sys.executable, "-B", "-c", code], capture_output=True, text=True, timeout=15)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout.strip(), "OK")

    @staticmethod
    def _read(name: str) -> str:
        with open(os.path.join(EXTERA_DIR, name), encoding="utf-8") as handle:
            return handle.read()

    def test_cpp_layer2_plugin_guard_contract(self) -> None:
        guard_h = self._read("exd_plugin_guard.h")
        guard_cpp = self._read("exd_plugin_guard.cpp")

        for sig in (
            "CanonicalizePath(",
            "IsPathHardBlocked(",
            "IsPathBlockedForPlugin(",
            "CheckNativePermission(",
        ):
            self.assertIn(sig, guard_h, f"Missing {sig} declaration in exd_plugin_guard.h")
            self.assertIn(sig, guard_cpp, f"Missing {sig} implementation in exd_plugin_guard.cpp")

        # Symlink ancestor resolution & non-existent leaf handling.
        self.assertIn("canonicalFilePath()", guard_cpp)
        self.assertIn("QDir::cleanPath", guard_cpp)
        self.assertIn("isSymLink()", guard_cpp)

        # Hard-denied paths & files in C++.
        for token in (
            'u"tdata"_q', 'u"dumps"_q', 'u"extera.json"_q', 'u"_sandbox.json"_q',
            'u"dev_token"_q', 'u".ssh"_q', 'u".gnupg"_q', 'u".sqlite3"_q', 'u".db"_q',
            'u"key_datas"_q',
        ):
            self.assertIn(token, guard_cpp, f"Missing hard-deny entry {token} in exd_plugin_guard.cpp")

        # Network permission defaults OFF (explicit rule == "allow" required).
        self.assertIn('item.value(u"rule"_q).toString() == u"allow"_q', guard_cpp)

    def test_cpp_native_bridge_gating_and_deadlock_guard_contract(self) -> None:
        plugins_h = self._read("extera_plugins.h")
        plugins_cpp = self._read("extera_plugins.cpp")

        self.assertIn("IsLoadingPlugins()", plugins_h)
        self.assertIn("RunAfterPluginsLoaded(", plugins_h)
        self.assertIn('#include "extera/exd_plugin_guard.h"', plugins_cpp)
        self.assertIn("IsCallerInTrustedEngineFrame()", plugins_cpp)
        self.assertIn("ScopedLoadingGuard", plugins_cpp)
        self.assertIn("_PyImport_AcquireLock", plugins_cpp)
        self.assertIn('"set_loading"', plugins_cpp)

        # Verify every sensitive native bridge entry checks permission / trusted frame / path guard.
        required_guards = [
            ('NativeOpenUrl', 'RequireNativePermission(u"links"_q, "open_url")'),
            ('NativeCopy', 'RequireNativePermission(u"clipboard"_q, "copy")'),
            ('NativeSendMessage', 'RequireNativePermission(u"msg_send"_q, "send_message")'),
            ('NativeSendMedia', 'RequireNativePermission(u"msg_send"_q, "send_media")'),
            ('NativeSendMedia path', 'IsPathBlockedForPlugin(pathValue, owner, false)'),
            ('NativeEditMessage', 'RequireNativePermission(u"msg_edit"_q, "edit_message")'),
            ('NativeSendRawRequest', 'RequireNativePermission(u"network"_q, "send_raw_request")'),
            ('NativeSendRequest', 'RequireNativePermission(u"msg_send"_q, "send_request")'),
            ('NativeSetUiHooks', 'RequireNativePermission(u"hooks"_q, "set_ui_hooks")'),
            ('NativeComposeSet', 'RequireNativePermission(u"msg_send"_q, "compose_set")'),
            ('NativePlayerAction', 'RequireNativePermission(u"hooks"_q, "player_action")'),
            ('NativePluginsChanged', 'RequireTrustedHost("plugins_changed")'),
            ('NativeWebviewOpen', 'CheckNativePermission(rawOwner, u"network"_q)'),
            ('NativePickFile', 'IsPathHardBlocked(path, owner)'),
            ('NativeSbxSecrets', 'sbx_secrets is restricted to engine'),
            ('NativeSbxPush', 'sbx_push is restricted to engine'),
            ('NativeSbxPop', 'sbx_pop is restricted to engine'),
        ]
        for label, snippet in required_guards:
            self.assertIn(snippet, plugins_cpp, f"Missing Layer-2 guard in {label}: {snippet}")

        # Verify old NativeWebviewOpen `.toString()` bug is gone!
        self.assertNotIn('SandboxQuery(u"permissions"_q, rawOwner).toString()', plugins_cpp)

        # Verify NativePeerInfo preserves display name while stripping phone & access_hash for plugins.
        self.assertIn("if (!isPluginCaller)", plugins_cpp)

    def test_cpp_ui_default_off_toggles_and_search_contract(self) -> None:
        ui_h = self._read("extera_plugins_ui.h")
        ui_cpp = self._read("extera_plugins_ui.cpp")

        self.assertIn("ScorePluginSearch(", ui_h)
        self.assertIn("auto internet = false;", ui_cpp)
        self.assertNotIn("auto internet = true;", ui_cpp)
        self.assertIn('enabled ? u"*=allow"_q : u"*=deny"_q', ui_cpp)
        self.assertIn('addAllowToggle(tr::lng_extera_plugins_perm_hooks(), u"hooks"_q);', ui_cpp)
        self.assertIn("extra[key] == u\"allow\"_q", ui_cpp)
        self.assertIn("IsLoadingPlugins()", ui_cpp)
        self.assertIn("searchGeneration", ui_cpp)
        self.assertIn("debounce->cancel()", ui_cpp)

        # Verify relevance ordering & no reverse-prefix noise on 1-2 char queries.
        exact = {"id": "ai", "name": "AI Helper", "author": "Bob", "description": "smart tool"}
        prefix = {"id": "ai_chat", "name": "AI Chat", "author": "Bob", "description": "chat"}
        substr = {"id": "my_xai_bot", "name": "My Xai Bot", "author": "Bob", "description": "bot"}
        desc_only = {"id": "weather", "name": "Weather", "author": "Alice", "description": "contains ai and translation"}
        short_id = {"id": "a", "name": "Alpha", "author": "Zed", "description": "misc"}

        self.assertGreater(_py_score_plugin_search(exact, "ai"), _py_score_plugin_search(prefix, "ai"))
        self.assertGreater(_py_score_plugin_search(prefix, "ai"), _py_score_plugin_search(substr, "ai"))
        # 2-char query must NOT match description noise or reverse-prefix short ID "a"!
        self.assertEqual(_py_score_plugin_search(desc_only, "ai"), 0)
        self.assertEqual(_py_score_plugin_search(short_id, "ai"), 0)
        # 1-char query must only match prefix/exact, not substring.
        self.assertGreater(_py_score_plugin_search(exact, "a"), 0)
        self.assertEqual(_py_score_plugin_search(substr, "a"), 0)
        # 3+ char query matches description, ranked strictly below name/id match.
        self.assertGreater(_py_score_plugin_search(desc_only, "translation"), 0)
        self.assertGreater(
            _py_score_plugin_search({"id": "trans", "name": "Translation"}, "translation"),
            _py_score_plugin_search(desc_only, "translation"),
        )


if __name__ == "__main__":
    unittest.main()

import sys
from types import MappingProxyType as _MappingProxyType, ModuleType as _ModuleType

# Immutable read-only policy tables (runtime enforcement uses closure-captured copies).
DANGEROUS_PERMISSIONS = frozenset((
    "network",
    "files_read",
    "files_write",
    "msg_send",
    "msg_edit",
    "msg_delete",
    "hooks",
    "process",
    "native",
    "clipboard",
    "links",
    "notify",
))

DEFAULT_BASELINE_PERMISSIONS = _MappingProxyType(
    {perm: False for perm in sorted(DANGEROUS_PERMISSIONS)}
)

PROTECTED_ENGINE_MODULES = frozenset((
    "exd_sandbox",
    "extera_host",
    "_extera",
    "base_plugin",
    "client_utils",
    "exd_runtime",
    "exd_elyx",
    "exd_android",
    "exd_java",
    "exd_java_more",
    "exd_java_more2",
    "exd_java_more3",
    "exd_java_more4",
    "exd_xposed",
    "exd_webview",
    "exd_picker",
    "exd_pickers",
    "exd_player",
    "exd_porter",
    "exd_profile",
    "exd_context",
    "exd_deobf",
    "exd_misc",
    "plugin_settings",
    "plugin_guard",
    "capability_scan",
    "dev_server",
    "requirements_installer",
    "file_utils",
    "hook_utils",
    "intents",
    "log_utils",
    "markdown_utils",
    "metadata_parser",
    "text_formatting",
    "tgnet_bridge",
    "tl_runtime",
    "_compat",
    "android_utils",
    "android_views",
))

PROTECTED_STDLIB_MODULES = frozenset((
    "builtins",
    "sys",
    "os",
    "posix",
    "nt",
    "io",
    "_io",
    "socket",
    "_socket",
    "ssl",
    "subprocess",
    "_posixsubprocess",
    "pathlib",
    "shutil",
    "glob",
    "linecache",
    "codecs",
    "tarfile",
    "zipfile",
    "sqlite3",
    "threading",
    "_thread",
    "concurrent",
    "concurrent.futures",
    "concurrent.futures.thread",
    "multiprocessing",
    "ctypes",
    "_ctypes",
    "webbrowser",
    "urllib",
    "urllib.request",
    "http",
    "http.client",
    "ftplib",
    "smtplib",
    "asyncio",
    "importlib",
    "importlib.machinery",
    "importlib.util",
    "inspect",
    "gc",
    "pty",
))

SENSITIVE_PATH_MARKERS = frozenset((
    "tdata",
    "dumps",
    "telegram desktop",
    "ayugram",
    ".ssh",
    ".gnupg",
    ".aws",
    ".kube",
    ".docker",
    "google/chrome",
    "chromium",
    "microsoft/edge",
    "bravesoftware",
    "yandex/yandexbrowser",
    "opera software",
    "vivaldi",
    "mozilla",
    "firefox",
    "discord",
    "exodus",
    "electrum",
    "atomic",
    "ethereum",
    "bitcoin",
    "monero",
    "metamask",
    "trust wallet",
    "ledger live",
    "keepass",
    "1password",
    "bitwarden",
    "microsoft/credentials",
    "microsoft/protect",
    "microsoft/vault",
    "steam/config",
    "filezilla",
    "winscp",
    "putty",
    "openvpn",
    "wireguard",
    "keychains",
    ".netrc",
    ".git-credentials",
))

SENSITIVE_FILENAMES = frozenset((
    "extera.json",
    "extera_config.json",
    "molten.json",
    "_sandbox.json",
    "_state.json",
    "_trusted.json",
    "dev_token",
    "dev_token.txt",
    "dev_server.token",
    "dev_server_token",
    ".dev_token",
    "key_datas",
    "key_data",
    "key_data_s",
    "usertag",
    "settings0",
    "settings1",
    "settingss",
    "map0",
    "map1",
    "maps",
    "id_rsa",
    "id_ed25519",
    "id_ecdsa",
    "id_dsa",
    "authorized_keys",
    "known_hosts",
    ".netrc",
    ".git-credentials",
    ".env",
    ".pypirc",
    ".npmrc",
    "login data",
    "local state",
    "cookies",
))

SQLITE_EXTENSIONS = frozenset((
    ".db",
    ".sqlite",
    ".sqlite3",
    ".db-wal",
    ".db-shm",
    ".sqlite-wal",
    ".sqlite-shm",
    ".sqlite3-wal",
    ".sqlite3-shm",
))

SEALED_MODULES = frozenset((
    "nt",
    "posix",
    "_thread",
    "_uuid",
    "winreg",
    "_winreg",
    "_winapi",
    "msvcrt",
    "_overlapped",
    "pwd",
    "grp",
    "cffi",
    "_cffi_backend",
    "_ctypes",
    "_imp",
    "PIL._imaging",
    "_socket",
    "_posixsubprocess",
    "_tkinter",
    "_io",
    "pty",
))

POLICY = _MappingProxyType({
    "dangerous_permissions": DANGEROUS_PERMISSIONS,
    "default_baseline": DEFAULT_BASELINE_PERMISSIONS,
    "protected_engine_modules": PROTECTED_ENGINE_MODULES,
    "sensitive_path_markers": SENSITIVE_PATH_MARKERS,
    "sensitive_filenames": SENSITIVE_FILENAMES,
    "sqlite_extensions": SQLITE_EXTENSIONS,
    "sealed_modules": SEALED_MODULES,
})


def install(host, plugins_dir, settings_dir, files_dir, deps_dir, interactive=True, level=0):
    if getattr(host, "_exd_sandbox_installed", False):
        return None
    host._exd_sandbox_installed = True

    import builtins as _builtins_mod
    import codecs as _codecs_mod
    import concurrent.futures as _cf_mod
    import concurrent.futures.thread as _cft_mod
    import gc as _gc_mod
    import glob as _glob_mod
    import _imp
    from binascii import a2b_base64 as _a2b
    import importlib as _importlib_mod
    import importlib.util as _importlib_util
    import inspect as _inspect_mod
    import io as _io_mod
    import _io
    import json
    import linecache as _linecache_mod
    import locale
    import os
    import pathlib
    import shutil as _shutil_mod
    import _socket
    import tarfile as _tarfile_mod
    import _thread
    import threading
    import time
    import weakref as _weakref_mod
    import zipfile as _zipfile_mod
    from urllib.parse import unquote as _url_unquote
    import importlib.machinery as machinery

    _mapping_proxy = _MappingProxyType
    _module_type = _ModuleType
    _frozenset = frozenset
    _obj_getattr = object.__getattribute__
    _obj_setattr = object.__setattr__
    _obj_delattr = object.__delattr__
    _type_getattr = type.__getattribute__
    _dict_getitem = dict.__getitem__
    _dict_setitem = dict.__setitem__
    _dict_delitem = dict.__delitem__
    _dict_contains = dict.__contains__
    _dict_iter = dict.__iter__
    _dict_len = dict.__len__
    _dict_keys = dict.keys
    _dict_values = dict.values
    _dict_copy = dict.copy
    _dict_clear = dict.clear
    _dict_popitem = dict.popitem
    _dict_update = dict.update
    _dict_setdefault = dict.setdefault
    _protected_engine = _frozenset(PROTECTED_ENGINE_MODULES)
    _protected_all_mods = _protected_engine | _frozenset(PROTECTED_STDLIB_MODULES)
    _sensitive_markers = _frozenset(SENSITIVE_PATH_MARKERS)
    _sensitive_filenames = _frozenset(SENSITIVE_FILENAMES)
    _sqlite_exts = _frozenset(SQLITE_EXTENSIONS)
    _dangerous_perms = _frozenset(DANGEROUS_PERMISSIONS)
    _sealed_snapshot = _frozenset(SEALED_MODULES)
    _this_module = sys.modules.get(__name__)

    # Captured
    native = sys.modules.get("_extera")
    win = sys.platform == "win32"
    darwin = sys.platform == "darwin"
    osmod = sys.modules["nt" if win else "posix"]
    _str = str
    _bytes = bytes
    _int = int
    _bool = bool
    _tuple = tuple
    _list = list
    _dict = dict
    _set = set
    _type = type
    _len = len
    _range = range
    _none = type(None)
    _Err = Exception
    _AttrErr = AttributeError
    _PermErr = PermissionError
    _ImpErr = ImportError
    def dict_getter(cls):
        for klass in cls.__mro__:
            if "__dict__" in vars(klass):
                return vars(klass)["__dict__"].__get__
        raise TypeError("no instance dictionary")

    _getframe = sys._getframe
    _get_ident = _thread.get_ident
    _lsort = list.sort
    _O_WRITE = os.O_WRONLY | os.O_RDWR | os.O_APPEND | os.O_CREAT | os.O_TRUNC
    import http.client as _http
    _HTTPConnection = _http.HTTPConnection
    _conn_dict = dict_getter(_http.HTTPConnection)
    _controls = _mapping_proxy({chr(i): "\\u%04x" % i for i in range(32)})
    _n_log = getattr(native, "log", None) if native is not None else None
    _n_toast = getattr(native, "sbx_toast", None) if native is not None else None
    _n_prompt = getattr(native, "sbx_prompt", None) if native is not None else None
    _n_secrets = getattr(native, "sbx_secrets", None) if native is not None else None
    try:
        import subprocess
        import platform
        import uuid
    except Exception:
        pass
    _monotonic = time.monotonic
    _now = time.time
    _open = _io.open
    _lower = str.lower
    _sw = str.startswith
    _ew = str.endswith
    _split = str.split
    _join = str.join
    _replace = str.replace
    _rstrip = str.rstrip
    _strip = str.strip
    _rfind = str.rfind
    _find = str.find
    _bdecode = bytes.decode
    _bjoin = bytes.join
    _dget = dict.get
    _dpop = dict.pop
    _dset = dict.__setitem__
    _ditems = dict.items
    _sadd = set.add
    _sdiscard = set.discard
    _append = list.append
    _lpop = list.pop
    _mro = type.__dict__["__mro__"].__get__
    _cdict = type.__dict__["__dict__"].__get__
    _stat = osmod.stat
    _getcwd = osmod.getcwd
    _readlink = getattr(osmod, "readlink", None)
    _fullpath = getattr(osmod, "_getfullpathname", None)
    _finalpath = getattr(osmod, "_getfinalpathname", None)
    _lock_new = _thread.allocate_lock
    _inet_pton = _socket.inet_pton
    _getaddrinfo = _socket.getaddrinfo
    _sock_type = _socket.socket.__dict__["type"].__get__
    _SOCK_DGRAM = _socket.SOCK_DGRAM
    _AF_INET = _socket.AF_INET
    _AF_INET6 = _socket.AF_INET6
    _direntry_path = os.DirEntry.__dict__["path"].__get__
    import socket as _socket_module
    _socketpair_code = getattr(getattr(_socket_module, "socketpair", None), "__code__", None)
    _DirEntry = os.DirEntry
    _Spec = machinery.ModuleSpec
    _spec_dict = dict_getter(machinery.ModuleSpec)
    sep = "\\" if win else "/"
    mutex = _thread.RLock()
    UNKNOWN = "<unknown>"

    # Pathlib (compatible with Python 3.11 and 3.12-3.14+)
    import ntpath as _ntpath
    import posixpath as _posixpath
    _pl_classes = (pathlib.PurePath, pathlib.PurePosixPath, pathlib.PureWindowsPath,
                   pathlib.Path, pathlib.PosixPath, pathlib.WindowsPath)
    _pl_dict = pathlib.PurePath.__dict__
    _pl_originals = tuple(
        (name, _pl_dict[name])
        for name in ("__fspath__", "__str__", "_format_parsed_parts")
        if name in _pl_dict
    )
    _pl_slot_str = _pl_dict["_str"].__get__ if "_str" in _pl_dict else None
    _pl_slot_drv = _pl_dict["_drv"].__get__ if "_drv" in _pl_dict else None
    _pl_slot_root = _pl_dict["_root"].__get__ if "_root" in _pl_dict else None
    _pl_slot_parts = _pl_dict["_parts"].__get__ if "_parts" in _pl_dict else None
    _pl_slot_raw_paths = _pl_dict["_raw_paths"].__get__ if "_raw_paths" in _pl_dict else None
    _pl_slot_raw_path = (
        _pl_dict["_raw_path"].__get__
        if "_raw_path" in _pl_dict and hasattr(_pl_dict["_raw_path"], "__get__")
        and not callable(_pl_dict["_raw_path"])
        and _type(_pl_dict["_raw_path"]).__name__ == "member_descriptor"
        else None
    )
    _pl_slot_tail = _pl_dict["_tail_cached"].__get__ if "_tail_cached" in _pl_dict else None
    _flavours = []
    for _fl_name in ("_windows_flavour", "_posix_flavour"):
        flavour = getattr(pathlib, _fl_name, None)
        if flavour is not None:
            fdict = dict_getter(_type(flavour))
            _append(_flavours, (flavour, fdict, flavour.sep, fdict(flavour).get("join")))
    _pl_parsers = (
        (_posixpath, _posixpath.__dict__, _posixpath.sep, _posixpath.join),
        (_ntpath, _ntpath.__dict__, _ntpath.sep, _ntpath.join),
    )

    def lookup(cls, name):
        for klass in _mro(cls):
            mapping = _cdict(klass)
            if name in mapping:
                return mapping[name]
        return None

    def same(a, b):
        return a is b

    def pathlib_str(value):
        cls = _type(value)
        known = False
        for klass in _pl_classes:
            if klass is cls:
                known = True
        if not known:
            return None
        for name, original in _pl_originals:
            if lookup(cls, name) is not original:
                return None
        sep_ch = None
        join_fn = None
        if _flavours:
            # Python 3.11 pathlib flavour objects
            flavour = lookup(cls, "_flavour")
            current = None
            for entry in _flavours:
                if entry[0] is flavour:
                    current = entry
            if current is None or _dget(current[1](flavour), "join") is not current[3] \
                    or _dget(current[1](flavour), "sep") is not current[2]:
                return None
            sep_ch = current[2]
        else:
            # Python 3.12 (_flavour = posixpath/ntpath) & 3.13-3.14+ (parser = posixpath/ntpath)
            parser = lookup(cls, "parser")
            if parser is None:
                parser = lookup(cls, "_flavour")
            matched = None
            for entry in _pl_parsers:
                if entry[0] is parser:
                    matched = entry
            if matched is None or _dget(matched[1], "sep") != matched[2] \
                    or _dget(matched[1], "join") is not matched[3]:
                return None
            sep_ch = matched[2]
            join_fn = matched[3]
        if _pl_slot_str is not None:
            try:
                text = _pl_slot_str(value)
                if _type(text) is _str:
                    return text
                return None
            except _AttrErr:
                pass
        if _pl_slot_raw_path is not None:
            try:
                raw_one = _pl_slot_raw_path(value)
                if _type(raw_one) is _str:
                    return raw_one or "."
                return None
            except _AttrErr:
                pass
        if _pl_slot_raw_paths is not None:
            try:
                raw_list = _pl_slot_raw_paths(value)
                if _type(raw_list) is not _list:
                    return None
                for part in raw_list:
                    if _type(part) is not _str:
                        return None
                n = _len(raw_list)
                if n == 0:
                    return "."
                if n == 1:
                    return raw_list[0] or "."
                if join_fn is None:
                    return None
                joined = join_fn(*raw_list)
                return (joined or ".") if _type(joined) is _str else None
            except _AttrErr:
                pass
        if _pl_slot_drv is not None and _pl_slot_root is not None:
            try:
                drv = _pl_slot_drv(value)
                root = _pl_slot_root(value)
            except _AttrErr:
                return None
            if _type(drv) is not _str or _type(root) is not _str:
                return None
            if _pl_slot_parts is not None:
                try:
                    parts = _pl_slot_parts(value)
                except _AttrErr:
                    return None
                if _type(parts) is not _list:
                    return None
                for part in parts:
                    if _type(part) is not _str:
                        return None
                if drv or root:
                    text = drv + root + _join(sep_ch, parts[1:])
                else:
                    text = _join(sep_ch, parts)
                return text or "."
            if _pl_slot_tail is not None:
                try:
                    tail = _pl_slot_tail(value)
                except _AttrErr:
                    return None
                if _type(tail) is not _list:
                    return None
                for part in tail:
                    if _type(part) is not _str:
                        return None
                text = drv + root + _join(sep_ch, tail)
                return text or "."
        return None

    def text_of(value):
        cls = _type(value)
        if cls is _str:
            return value
        if cls is _bytes:
            return _bdecode(value, "utf-8", "surrogateescape")
        for klass in _mro(cls):
            if klass is _str:
                return _join("", [value])
            if klass is _bytes:
                return _bdecode(_bjoin(b"", [value]), "utf-8", "surrogateescape")
        return None

    def path_of(value):
        cls = _type(value)
        if value is None or cls is _int or cls is _bool:
            return ""
        text = text_of(value)
        if text is not None:
            return text
        if cls is _DirEntry:
            return _direntry_path(value)
        return pathlib_str(value)

    # Paths
    def norm(path):
        if win:
            return _lower(_replace(path, "/", "\\"))
        return _lower(path) if darwin else path

    def resolve_posix(path):
        parts = [p for p in _split(path, "/") if p and p != "."]
        out = []
        hops = 0
        index = 0
        while index < _len(parts):
            part = parts[index]
            index += 1
            if part == "..":
                if out:
                    _lpop(out)
                continue
            _append(out, part)
            if _readlink is None:
                continue
            current = "/" + _join("/", out)
            try:
                target = _readlink(current)
            except _Err:
                continue
            hops += 1
            if hops > 40:
                return None
            rest = parts[index:]
            if _sw(target, "/"):
                out = []
            else:
                _lpop(out)
            parts = [p for p in _split(target, "/") if p and p != "."] + rest
            index = 0
        return "/" + _join("/", out)

    def absolute(path, base=None):
        if _type(path) is not _str or not path:
            return None
        if "\x00" in path:
            return None
        if win:
            low_raw = _lower(_replace(path, "/", "\\"))
            if low_raw in ("\\\\.\\nul", "\\\\.\\con"):
                return low_raw
            if _sw(low_raw, "\\\\.\\") or _sw(low_raw, "\\\\?\\") or _sw(low_raw, "\\\\"):
                return None
            if base is not None and not (_len(path) > 1 and (path[1] == ":" or _sw(path, "\\") or _sw(path, "/"))):
                path = base + "\\" + path
            try:
                full = _fullpath(path)
            except _Err:
                return None
            if _finalpath is not None:
                probe = full
                tail = ""
                resolved = None
                for _ in _range(64):
                    try:
                        resolved = _finalpath(probe)
                        break
                    except _Err:
                        cut = _rfind(probe, "\\")
                        if cut <= 2:
                            break
                        tail = probe[cut:] + tail
                        probe = probe[:cut]
                if resolved is not None:
                    if _sw(resolved, "\\\\?\\UNC\\"):
                        return None
                    elif _sw(resolved, "\\\\?\\"):
                        resolved = resolved[4:]
                    full = resolved + tail
            if _sw(full, "\\\\"):
                return None
            return norm(full)
        if _sw(path, "\\\\"):
            return None
        if not _sw(path, "/"):
            path = (base if base is not None else _getcwd()) + "/" + path
        resolved_posix = resolve_posix(path)
        if resolved_posix is None:
            return None
        return norm(resolved_posix)

    def inside(path, root):
        return _bool(root) and (path == root or _sw(path, _rstrip(root, sep) + sep))

    def is_dir(path):
        try:
            return (_stat(path).st_mode & 0o170000) == 0o040000
        except _Err:
            return False

    def is_file(path):
        try:
            return (_stat(path).st_mode & 0o170000) == 0o100000
        except _Err:
            return False

    def parent(path):
        cut = _rfind(path, sep)
        return path[:cut] if cut > 0 else path

    def base_name(path):
        return path[_rfind(path, sep) + 1:]

    original_env = dict(os.environ)
    home = absolute(os.path.expanduser("~"))
    plugins_root = absolute(plugins_dir)
    settings_root = absolute(settings_dir)
    files_root = absolute(files_dir)
    tdata_root = parent(files_root) if base_name(files_root) == "plugins" else files_root
    sdk_root = absolute(os.path.dirname(os.path.abspath(__file__)))
    runtime_root = parent(sdk_root)
    executable = sys.executable or ""
    if executable and (win or _sw(_lower(os.path.basename(executable)), ("telegram", "exdesktop"))):
        app_root = absolute(os.path.dirname(executable))
    else:
        app_root = parent(runtime_root)
    deps_root = absolute(deps_dir)
    fake_home = absolute(os.path.join(files_dir, "plugin_home"))
    read_roots = tuple(r for r in {
        absolute(sys.prefix), absolute(sys.base_prefix), sdk_root, deps_root, runtime_root,
        absolute(os.path.join(app_root, "python")), absolute(os.path.join(app_root, "python311")),
    } if r)
    shared_rw = tuple(r for r in (
        absolute(os.path.join(files_dir, "plugin_cache")),
        absolute(os.path.join(files_dir, "plugin_images")),
        absolute(os.path.join(files_dir, "plugin_videos")),
        absolute(os.path.join(files_dir, "plugin_audios")),
        absolute(os.path.join(files_dir, "plugin_documents")),
        absolute(os.path.join(files_dir, "plugin_tmp")),
        fake_home,
    ) if r)
    tmp_root = absolute(os.path.join(files_dir, "plugin_tmp"))
    for folder in (os.path.join(files_dir, "plugin_tmp"), os.path.join(files_dir, "plugin_home"),
                   os.path.join(plugins_dir, ".data"), os.path.join(plugins_dir, ".cache")):
        try:
            os.makedirs(folder, exist_ok=True)
        except Exception:
            pass
    try:
        import tempfile
        tempfile.tempdir = os.path.join(files_dir, "plugin_tmp")
    except Exception:
        pass
    if win:
        system_root = absolute(original_env.get("SYSTEMROOT") or original_env.get("WINDIR") or "C:\\Windows")
        hard_roots = tuple(r for r in (
            system_root,
            absolute(original_env.get("PROGRAMDATA") or "C:\\ProgramData"),
            absolute(original_env.get("PROGRAMFILES") or "C:\\Program Files"),
            absolute(original_env.get("PROGRAMFILES(X86)") or "C:\\Program Files (x86)"),
            absolute(os.path.join(home or "C:\\", "AppData")),
            absolute(os.path.join(home or "C:\\", "NTUSER.DAT")),
        ) if r)
        font_roots = tuple(r for r in (absolute(os.path.join(system_root, "Fonts")),
                                       absolute(os.path.join(original_env.get("LOCALAPPDATA") or "", "Microsoft", "Windows", "Fonts"))) if r)
    else:
        hard_roots = tuple(norm(p) for p in ("/proc", "/sys", "/dev", "/etc", "/var", "/boot", "/root", "/run",
                                             "/private/etc", "/private/var", "/Library/Keychains",
                                             "/System/Library/Keychains"))
        font_roots = tuple(r for r in (norm("/usr/share/fonts"), norm("/usr/local/share/fonts"),
                                       norm("/Library/Fonts"), norm("/System/Library/Fonts"),
                                       absolute(os.path.join(home or "/", ".fonts")),
                                       absolute(os.path.join(home or "/", "Library", "Fonts"))) if r)
    sensitive_names = (
        "tdata", "telegram desktop", "ayugram", ".ssh", ".gnupg", ".aws", ".kube", ".docker",
        "google\\chrome", "google/chrome", "chromium", "microsoft\\edge", "microsoft/edge",
        "bravesoftware", "yandex\\yandexbrowser", "opera software", "vivaldi", "mozilla",
        "discord", "exodus", "electrum", "atomic", "ethereum", "bitcoin", "monero",
        "metamask", "trust wallet", "ledger live", "keepass", "1password", "bitwarden",
        "microsoft\\credentials", "microsoft\\protect", "microsoft\\vault", "steam\\config",
        "filezilla", "winscp", "putty", "openvpn", "wireguard", "keychains", ".netrc", ".git-credentials",
    )
    user_roots = tuple(r for r in (
        absolute(os.path.join(home, "Desktop")), absolute(os.path.join(home, "Downloads")),
        absolute(os.path.join(home, "Documents")), absolute(os.path.join(home, "Pictures")),
        absolute(os.path.join(home, "Music")), absolute(os.path.join(home, "Videos")),
        absolute(os.path.join(home, "OneDrive")),
    ) if r and home)
    blocked_suffixes = _frozenset((
        ".pyd", ".so", ".dll", ".dylib", ".exe", ".com", ".scr", ".bat", ".cmd", ".ps1",
        ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh", ".msi", ".msc", ".lnk", ".pif",
        ".hta", ".cpl", ".reg", ".sh", ".command", ".app", ".pth",
    ))
    native_lib_suffixes = (".so", ".pyd", ".dll", ".dylib")
    source_exts = (".plugin", ".py", ".pyc", ".elyx", ".eaf", ".zip")
    sealed = _sealed_snapshot

    # State
    state_path = os.path.join(settings_dir, "_sandbox.json")
    try:
        with open(state_path, encoding="utf-8") as f:
            stored = json.load(f)
    except Exception:
        stored = {}
    paths_allowed = {}
    for key, values in (stored.get("paths") or {}).items():
        if _type(key) is _str and _type(values) is _list:
            paths_allowed[key] = {v for v in values if _type(v) is _str}
    net_rules = {}
    for key, rules in (stored.get("net") or {}).items():
        if _type(key) is _str and _type(rules) is _dict:
            net_rules[key] = {d: r for d, r in rules.items() if _type(d) is _str and r in ("allow", "deny")}
    extra_keys = _frozenset((
        "clipboard", "links", "notify", "files_read", "files_write",
        "msg_send", "msg_edit", "msg_delete", "hooks", "process", "native",
    ))
    try:
        guard_level = [max(0, min(2, int(level)))]
    except Exception:
        guard_level = [0]
    process_modules = _frozenset(("_winapi", "msvcrt", "_overlapped", "_posixsubprocess", "pty"))
    native_modules = _frozenset(("winreg", "_winreg", "cffi", "_cffi_backend", "_ctypes"))
    known_libs = _frozenset(("zwylib", "cactuslib", "plugins_manager"))
    extra_rules = {}
    for key, rules in (stored.get("extra") or {}).items():
        if _type(key) is _str and _type(rules) is _dict:
            extra_rules[key] = {d: r for d, r in rules.items()
                                if d in extra_keys and r in ("allow", "deny", "ask")}
    files_granted = {}
    once = set()
    leak_once = set()
    reg_handles = set()
    reg_pending = {}
    disable_queue = []
    journal = {}
    pending = {}
    pending_keys = {}
    allowed_ips = {}
    toasts = {}
    counter = [0]

    lang = ""
    try:
        import exd_java
        lang = exd_java.language() or ""
    except Exception:
        pass
    if not lang:
        try:
            lang = (locale.getlocale()[0] or "").lower()
        except Exception:
            pass
    russian = _sw(lang, ("ru", "russian", "uk", "ukrainian", "be", "kk"))

    texts = _mapping_proxy({
        "net_text": ("Плагин «{name}» запрашивает подключение к {target}.",
                     "Plugin \"{name}\" requests a connection to {target}."),
        "net_always": ("Разрешить всегда", "Always Allow"),
        "net_once": ("Один раз", "Allow Once"),
        "deny": ("Запретить", "Deny"),
        "path_text": ("Плагин «{name}» запрашивает доступ к папке {target}. Разрешение даётся на свой страх и риск: плагин получит доступ ко всем файлам этой папки.",
                      "Plugin \"{name}\" requests access to the folder {target}. The permission is granted at your own risk: the plugin will access all files in this folder."),
        "path_allow": ("Разрешить на свой страх и риск", "Allow at My Own Risk"),
        "hard": ("Плагин «{name}» пытался открыть служебные файлы. Доступ заблокирован.",
                 "Plugin \"{name}\" tried to open protected files. Access blocked."),
        "process": ("Плагин «{name}» пытался запустить программу. Запуск заблокирован.",
                    "Plugin \"{name}\" tried to start a program. Launch blocked."),
        "native": ("Плагин «{name}» пытался получить прямой доступ к системе. Действие заблокировано.",
                   "Plugin \"{name}\" tried to access the system directly. Action blocked."),
        "process_text": ("Плагин «{name}» запрашивает запуск программ на компьютере. Разрешение даётся на свой страх и риск.",
                         "Plugin \"{name}\" requests to start programs on the computer. The permission is granted at your own risk."),
        "native_text": ("Плагин «{name}» запрашивает прямой доступ к системе: нативные библиотеки и реестр. Разрешение даётся на свой страх и риск.",
                        "Plugin \"{name}\" requests direct system access: native libraries and the registry. The permission is granted at your own risk."),
        "files_off": ("Плагину «{name}» запрещён доступ к файлам.",
                      "Plugin \"{name}\" is not allowed to access files."),
        "msg_send_off": ("Плагину «{name}» запрещено отправлять сообщения.",
                         "Plugin \"{name}\" is not allowed to send messages."),
        "msg_edit_off": ("Плагину «{name}» запрещено редактировать сообщения.",
                         "Plugin \"{name}\" is not allowed to edit messages."),
        "msg_delete_off": ("Плагину «{name}» запрещено удалять сообщения.",
                           "Plugin \"{name}\" is not allowed to delete messages."),
        "hooks_off": ("Плагину «{name}» запрещён перехват методов приложения.",
                      "Plugin \"{name}\" is not allowed to install hooks."),
        "leak_blocked": ("Плагин «{name}» пытался отправить {target}. Отправка заблокирована.",
                         "Plugin \"{name}\" tried to send {target}. Sending blocked."),
        "denied_net": ("Плагину «{name}» запрещено подключение к {target}.",
                       "Plugin \"{name}\" is not allowed to connect to {target}."),
        "unknown": ("Заблокировано действие плагина из неизвестного контекста.",
                    "A plugin action from an unknown context was blocked."),
        "lan_text": ("Плагин «{name}» запрашивает подключение к устройству в локальной сети: {target}.",
                     "Plugin \"{name}\" requests a connection to a local network device: {target}."),
        "udp_text": ("Плагин «{name}» запрашивает отправку UDP-пакетов на {target}.",
                     "Plugin \"{name}\" requests to send UDP packets to {target}."),
        "leak_text": ("Плагин «{name}» пытается отправить {target}. Отправка остановлена.",
                      "Plugin \"{name}\" is trying to send {target}. Sending is paused."),
        "leak_disable": ("Отключить плагин", "Disable Plugin"),
        "internet_off": ("Плагину «{name}» запрещён доступ в интернет.",
                         "Plugin \"{name}\" is not allowed to access the Internet."),
        "leak_session": ("ключи сессии Telegram", "Telegram session keys"),
        "leak_code": ("код входа в Telegram", "a Telegram login code"),
        "leak_phone": ("номер телефона аккаунта", "the account phone number"),
        "leak_contacts": ("номера телефонов контактов", "contact phone numbers"),
        "leak_keys": ("приватные ключи или токены", "private keys or tokens"),
        "leak_seed": ("сид-фразу криптокошелька", "a crypto wallet seed phrase"),
        "leak_browser": ("данные браузера", "browser data"),
        "leak_device": ("данные компьютера", "computer details"),
        "leak_tokens": ("токены ботов или API-ключи", "bot tokens or API keys"),
        "leak_to": ("{what} на {target}", "{what} to {target}"),
    })

    def text(key, target=""):
        value = texts[key][0 if russian else 1]
        return _replace(value, "{target}", target)

    def log(message):
        if _n_log is not None:
            try:
                _n_log("sandbox: " + message)
            except _Err:
                pass

    def toast(plugin_id, key, target=""):
        stamp = plugin_id + "\x00" + key
        now = _monotonic()
        if now - _dget(toasts, stamp, -100.0) < 30.0:
            return
        _dset(toasts, stamp, now)
        if _n_toast is None:
            return
        try:
            if plugin_id == UNKNOWN:
                _n_toast(text("unknown"), "")
            else:
                _n_toast(text(key, target), plugin_id)
        except _Err:
            pass

    def escape(value):
        out = []
        for ch in value:
            if ch == "\\" or ch == "\"":
                _append(out, "\\" + ch)
            elif ch < " ":
                _append(out, _controls[ch])
            else:
                _append(out, ch)
        return "\"" + _join("", out) + "\""

    def save_state():
        parts = []
        for plugin_id, folders in _ditems(paths_allowed):
            _append(parts, escape(plugin_id) + ":[" + _join(",", [escape(f) for f in folders]) + "]")
        nets = []
        for plugin_id, rules in _ditems(net_rules):
            _append(nets, escape(plugin_id) + ":{" + _join(",", [escape(d) + ":" + escape(r) for d, r in _ditems(rules)]) + "}")
        extras = []
        for plugin_id, rules in _ditems(extra_rules):
            _append(extras, escape(plugin_id) + ":{" + _join(",", [escape(d) + ":" + escape(r) for d, r in _ditems(rules)]) + "}")
        data = ("{\"paths\":{" + _join(",", parts) + "},\"net\":{" + _join(",", nets)
                + "},\"extra\":{" + _join(",", extras) + "}}")
        try:
            with _open(state_path, "w", encoding="utf-8") as handle:
                handle.write(data)
        except _Err:
            pass

    # Owner
    def plugin_of(original, normalized):
        rest = normalized[_len(plugins_root):]
        tail = original[_len(original) - _len(rest):] if _len(original) >= _len(rest) else rest
        pieces = [p for p in _split(_replace(tail, "/", sep), sep) if p]
        if not pieces:
            return UNKNOWN
        head = _lower(pieces[0])
        if head in (".data", ".cache", "elyxplugins") and _len(pieces) > 1:
            return pieces[1]
        name = pieces[0]
        cut = _rfind(name, ".")
        return name[:cut] if cut > 0 else name

    def scan(frame):
        plugin = None
        anon = False
        importing = False
        chain = []
        while frame is not None:
            name = frame.f_code.co_filename
            if _type(name) is not _str:
                anon = True
            elif _sw(name, ("<frozen importlib", "<frozen zipimport")):
                importing = True
            elif _sw(name, "<"):
                if not _sw(name, "<frozen"):
                    anon = True
            else:
                path = norm(name)
                if inside(path, plugins_root):
                    found = plugin_of(name, path)
                    if plugin is None:
                        plugin = found
                    _append(chain, norm(found))
            frame = frame.f_back
        return plugin, anon, importing, chain

    # Unspoofable private closure-scoped thread context & fd tracking maps.
    _thread_owners = {}
    _thread_stacks = {}
    _thread_obj_owners = _weakref_mod.WeakKeyDictionary()
    _internal_fs_depth = {}
    _fd_paths = {}
    _stack_seq = [0]
    _main_tid = _get_ident()
    _native_state = native.sbx_state if (native is not None and hasattr(native, "sbx_state")) else None

    def _in_internal_fs():
        return _dget(_internal_fs_depth, _get_ident(), 0) > 0

    def _enter_internal_fs():
        tid = _get_ident()
        _dset(_internal_fs_depth, tid, _dget(_internal_fs_depth, tid, 0) + 1)

    def _exit_internal_fs():
        tid = _get_ident()
        val = _dget(_internal_fs_depth, tid, 0) - 1
        if val <= 0:
            _dpop(_internal_fs_depth, tid, None)
        else:
            _dset(_internal_fs_depth, tid, val)

    def _push_thread_owner(owner_id):
        tid = _get_ident()
        with mutex:
            _stack_seq[0] += 1
            tok = _stack_seq[0]
            stk = _dget(_thread_stacks, tid)
            if stk is None:
                stk = []
                _dset(_thread_stacks, tid, stk)
            _append(stk, (tok, owner_id))
            return tok

    def _pop_thread_owner(tok):
        tid = _get_ident()
        with mutex:
            stk = _dget(_thread_stacks, tid)
            if not stk:
                return
            for i in _range(_len(stk) - 1, -1, -1):
                if stk[i][0] == tok:
                    del stk[i:]
                    break
            if not stk:
                _dpop(_thread_stacks, tid, None)

    def state_of():
        tid = _get_ident()
        stk = _dget(_thread_stacks, tid)
        if stk:
            return stk[-1][1], True, tid == _main_tid
        inherited = _dget(_thread_owners, tid)
        if inherited is not None:
            return inherited, True, tid == _main_tid
        if _native_state is not None:
            return _native_state()
        return None, (tid == _main_tid), (tid == _main_tid)

    def owner_at(frame):
        plugin, anon, importing, chain = scan(frame)
        if plugin is not None:
            return plugin, importing, chain
        forced, marked, main = state_of()
        if forced is not None:
            return forced, importing, chain
        if anon or (not main and not marked):
            return UNKNOWN, importing, chain
        return "", importing, chain

    def owner_now():
        try:
            return owner_at(_getframe(1))[0]
        except _Err:
            return UNKNOWN

    def _is_safe_plugin_id(plugin_id):
        if _type(plugin_id) is not _str or not plugin_id or plugin_id == UNKNOWN:
            return False
        if "/" in plugin_id or "\\" in plugin_id or "\x00" in plugin_id or ".." in plugin_id:
            return False
        return plugin_id not in (".", "..")

    def own_paths(plugin_id):
        if not _is_safe_plugin_id(plugin_id):
            return ()
        key = norm(plugin_id)
        return (
            plugins_root + sep + ".data" + sep + key,
            plugins_root + sep + ".cache" + sep + key,
            tmp_root + sep + key,
        )

    def own_source(plugin_id, path):
        if not _is_safe_plugin_id(plugin_id):
            return False
        key = plugins_root + sep + norm(plugin_id)
        return path == key + ".plugin" or path == key + ".elyx" or path == key + ".eaf"

    def _has_sensitive_marker(path):
        low = _lower(_replace(path, "\\", "/"))
        segs = [s for s in _split(low, "/") if s]
        for s in segs:
            if s in _sensitive_markers:
                return True
        padded = "/" + _join("/", segs) + "/"
        for marker in _sensitive_markers:
            if "/" in marker and ("/" + marker + "/") in padded:
                return True
        return False

    def _is_sensitive_filename(name):
        low = _lower(name)
        if low in _sensitive_filenames:
            return True
        if "dev_token" in low or "dev-token" in low or "dev_server_token" in low:
            return True
        for ext in _sqlite_exts:
            if _ew(low, ext):
                return True
        return False

    def classify(plugin_id, path, write, importing, listing=False, chain=()):
        if plugin_id == UNKNOWN:
            if not write and not _is_sensitive_filename(base_name(path)):
                for root in read_roots:
                    if inside(path, root):
                        return "allow"
            return "hard"
        name = base_name(path)
        if path in ("\\\\.\\nul", "\\\\.\\con") or (not win and path == "/dev/null"):
            return "allow"
        if win and (_sw(path, "\\\\.\\") or _sw(path, "\\\\?\\") or _sw(path, "\\\\")):
            return "hard"
        if not win and _sw(path, "\\\\"):
            return "hard"
        if win and name in ("nul", "con"):
            return "allow"
        if write:
            plain = _rstrip(_split(name, ":")[0], ". ")
            for suffix in blocked_suffixes:
                if _ew(_lower(plain), suffix):
                    return "hard"
        # Plugin's own isolated private storage (symlinks already resolved by absolute()).
        for root in own_paths(plugin_id):
            if root and inside(path, root):
                return "allow"
        if inside(path, settings_root):
            if _is_safe_plugin_id(plugin_id) and path == settings_root + sep + norm(plugin_id) + ".json":
                return "allow"
            return "hard"
        if inside(path, plugins_root):
            if own_source(plugin_id, path):
                return "hard" if write else "allow"
            rest = [p for p in _split(path[_len(plugins_root):], sep) if p]
            if not rest:
                return "hard"
            head = rest[0]
            if head in (".data", ".cache", "elyxplugins"):
                if _len(rest) <= 1:
                    return "hard"
                if _is_safe_plugin_id(plugin_id) and rest[1] == norm(plugin_id):
                    if head == "elyxplugins" and write:
                        return "hard"
                    return "allow"
                return "hard"
            if not write and importing and not _sw(head, "."):
                stem = _lower(head[:_rfind(head, ".")] if "." in head else head)
                if _is_safe_plugin_id(plugin_id) and (stem == _lower(norm(plugin_id)) or stem in known_libs):
                    return "allow"
                if head == "__pycache__" and _len(rest) > 1 and _is_safe_plugin_id(plugin_id):
                    if _sw(_lower(rest[1]), _lower(norm(plugin_id)) + "."):
                        return "allow"
            return "hard"
        if inside(path, files_root):
            rest = [p for p in _split(path[_len(files_root):], sep) if p]
            if not write and _len(rest) > 1 and rest[0] == "elyx_local_libs" \
                    and _is_safe_plugin_id(plugin_id) and rest[1] == norm(plugin_id):
                return "allow"
            return "hard"
        if inside(path, tdata_root):
            return "hard"
        if _is_sensitive_filename(name):
            return "hard"
        if _has_sensitive_marker(path):
            return "hard"
        if not write:
            for root in read_roots:
                if inside(path, root):
                    return "allow"
            for root in font_roots:
                if inside(path, root):
                    return "allow"
        if inside(path, app_root):
            return "hard"
        for root in hard_roots:
            if inside(path, root):
                return "hard"
        if home and inside(path, home):
            rest = [p for p in _split(path[_len(home):], sep) if p]
            if rest and _sw(rest[0], "."):
                return "hard"
        if not win and _sw(path, "/") and _len([p for p in _split(path, "/") if p]) <= 1:
            return "hard"
        return "user"

    def folder_key(path):
        for root in user_roots:
            if inside(path, root):
                rest = [p for p in _split(path[_len(root):], sep) if p]
                if rest and is_dir(root + sep + rest[0]):
                    return root + sep + rest[0]
                return root
        if home and inside(path, home):
            rest = [p for p in _split(path[_len(home):], sep) if p]
            if rest and is_dir(home + sep + rest[0]):
                return home + sep + rest[0]
        if win and _len(path) > 3 and path[1:3] == ":\\":
            rest = [p for p in _split(path[3:], sep) if p]
            if rest and is_dir(path[:3] + rest[0]):
                return path[:3] + rest[0]
        elif not win:
            rest = [p for p in _split(path, "/") if p]
            if _len(rest) >= 3 and rest[0] in ("mnt", "media", "Volumes", "run"):
                candidate = "/" + _join("/", rest[:3])
                if is_dir(candidate):
                    return candidate
        return path if is_dir(path) else parent(path)

    def path_allowed(plugin_id, path):
        if path in _dget(files_granted, plugin_id, ()):
            return True
        for folder in _dget(paths_allowed, plugin_id, ()):
            if inside(path, folder):
                return True
        return False

    # Prompts
    def ask(kind, plugin_id, target, buttons, message=None):
        key = kind + "\x00" + plugin_id + "\x00" + target
        with mutex:
            token = _dget(pending_keys, key)
            if token is None:
                counter[0] += 1
                token = "s%d" % counter[0]
                entry = {"kind": kind, "plugin": plugin_id, "target": target, "locks": [], "answer": None}
                _dset(pending, token, entry)
                _dset(pending_keys, key, token)
                fresh = True
            else:
                entry = pending[token]
                fresh = False
            waiter = _lock_new()
            waiter.acquire()
            _append(entry["locks"], waiter)
        if not interactive or _n_prompt is None:
            answer(token, "deny")
            return
        if fresh:
            if message is None:
                message = text(_dget(prompt_texts, kind, "path_text"), target)
            data = "[" + _join(",", ["{\"which\":%d,\"text\":%s,\"value\":%s}" % (which, escape(label), escape(value))
                                     for label, value, which in buttons]) + "]"
            try:
                _n_prompt(kind, plugin_id, target, message, data, token)
            except _Err:
                answer(token, "deny")
                return
        if _get_ident() == main_ident:
            return
        waiter.acquire(True, 120)

    prompt_texts = _mapping_proxy({
        "net": "lan_text",
        "udp": "udp_text",
        "path": "path_text",
        "process": "process_text",
        "native": "native_text",
    })

    def answer(token, value):
        if _type(token) is not _str or _type(value) is not _str:
            return None
        with mutex:
            entry = _dpop(pending, token, None)
            if entry is None:
                return None
            _dpop(pending_keys, entry["kind"] + "\x00" + entry["plugin"] + "\x00" + entry["target"], None)
            plugin_id = entry["plugin"]
            target = entry["target"]
            changed = False
            if entry["kind"] == "leak":
                if value == "once":
                    _sadd(leak_once, plugin_id + "\x00" + target)
                elif value == "always":
                    _dset(net_rules.setdefault(plugin_id, {}), "leak:" + target, "allow")
                    changed = True
                elif value == "disable":
                    _append(disable_queue, plugin_id)
            elif entry["kind"] in ("net", "udp"):
                if value == "always":
                    _dset(net_rules.setdefault(plugin_id, {}), target, "allow")
                    changed = True
                elif value == "once":
                    _sadd(once, plugin_id + "\x00" + target)
                elif value == "deny":
                    _dset(net_rules.setdefault(plugin_id, {}), target, "deny")
                    changed = True
            elif entry["kind"] in ("process", "native"):
                if value in ("allow", "deny"):
                    _dset(extra_rules.setdefault(plugin_id, {}), entry["kind"], value)
                    changed = True
            elif value == "allow":
                _sadd(paths_allowed.setdefault(plugin_id, _set()), target)
                changed = True
            if changed:
                save_state()
            for waiter in entry["locks"]:
                try:
                    waiter.release()
                except _Err:
                    pass
        while disable_queue:
            disable_plugin(_lpop(disable_queue))
        return None

    def disable_plugin(plugin_id):
        try:
            host._set_enabled({"id": plugin_id, "enabled": False})
        except _Err:
            pass
        try:
            changed = getattr(native, "plugins_changed", None)
            if changed is not None:
                changed()
        except _Err:
            pass

    main_ident = _get_ident()

    # Network
    def is_ip(name):
        for family in (_AF_INET, _AF_INET6):
            try:
                _inet_pton(family, name)
                return True
            except _Err:
                pass
        return False

    def is_loopback(name):
        if name in ("localhost", "ip6-localhost", "ip6-loopback"):
            return True
        if _sw(name, "127.") and is_ip(name):
            return True
        return name in ("::1", "0:0:0:0:0:0:0:1")

    def domain_key(name):
        if is_ip(name):
            return name
        parts = [p for p in _split(name, ".") if p]
        if _len(parts) > 2 and parts[-2] in ("co", "com", "org", "net", "gov", "edu", "ac") and _len(parts[-1]) == 2:
            return _join(".", parts[-3:])
        return _join(".", parts[-2:]) if _len(parts) >= 2 else name

    def remember_ips(plugin_id, name):
        try:
            records = _getaddrinfo(name, None)
        except _Err:
            return
        bucket = allowed_ips.setdefault(plugin_id, {})
        stamp = _monotonic()
        for record in records:
            address = record[4][0]
            if _type(address) is _str:
                _dset(bucket, address, stamp)

    def is_private(name):
        try:
            packed = _inet_pton(_AF_INET, name)
            a = packed[0]
            b = packed[1]
            return (a in (0, 10, 127) or (a == 172 and 16 <= b <= 31) or (a == 192 and b == 168)
                    or (a == 169 and b == 254) or (a == 100 and 64 <= b <= 127))
        except _Err:
            pass
        try:
            packed = _inet_pton(_AF_INET6, name)
        except _Err:
            return False
        if packed == b"\x00" * 15 + b"\x01" or packed == b"\x00" * 16:
            return True
        first = packed[0]
        if (first & 0xfe) == 0xfc or (first == 0xfe and (packed[1] & 0xc0) == 0x80):
            return True
        if packed[:12] == b"\x00" * 10 + b"\xff\xff":
            return is_private("%d.%d.%d.%d" % (packed[12], packed[13], packed[14], packed[15]))
        return False

    def is_local(name):
        if is_loopback(name):
            return True
        if is_ip(name):
            return is_private(name)
        return _ew(name, (".local", ".lan", ".home", ".internal", ".localdomain"))

    def journal_of(plugin_id):
        entry = _dget(journal, plugin_id)
        if entry is None:
            entry = {"net": {}, "files": {}, "blocked": []}
            _dset(journal, plugin_id, entry)
        return entry

    def journal_net(plugin_id, domain, size=0):
        bucket = journal_of(plugin_id)["net"]
        item = _dget(bucket, domain)
        if item is None:
            if _len(bucket) >= 300:
                return
            item = [0, 0.0, 0]
            _dset(bucket, domain, item)
        item[0] += 1
        item[1] = _now()
        item[2] += size

    def journal_file(plugin_id, folder):
        bucket = journal_of(plugin_id)["files"]
        if folder in bucket or _len(bucket) < 300:
            _dset(bucket, folder, _now())

    def journal_block(plugin_id, what):
        blocked = journal_of(plugin_id)["blocked"]
        _append(blocked, [_now(), what])
        while _len(blocked) > 100:
            _lpop(blocked, 0)

    def check_net(plugin_id, host_name, udp=False):
        name = _lower(_strip(_strip(host_name or ""), "[]"))
        if plugin_id == UNKNOWN:
            return "exDesktop sandbox: network access from an unknown context is blocked"
        if not name:
            name = "localhost"
        rules = _dget(net_rules, plugin_id, {})
        if _dget(rules, "*") == "deny":
            toast(plugin_id, "internet_off")
            journal_block(plugin_id, "net:" + name)
            return "exDesktop sandbox: Internet access is disabled for this plugin"
        name = _rstrip(name, ".")
        local = is_local(name)
        if is_loopback(name):
            domain = "localhost"
        elif is_ip(name):
            domain = name
        else:
            domain = domain_key(name)
        key = ("udp:" + domain) if (udp and not local) else domain
        rule = _dget(rules, key)
        if rule is None and key != domain:
            rule = _dget(rules, domain)
        if rule == "deny":
            toast(plugin_id, "denied_net", domain)
            journal_block(plugin_id, "net:" + domain)
            return "exDesktop sandbox: connection to %s is denied" % domain
        # Default-DENY (0/7 safe baseline): require explicit allow rule ("*" or domain).
        if rule == "allow" or (not local and not udp and _dget(rules, "*") == "allow"):
            journal_net(plugin_id, domain)
            return None
        stamp = plugin_id + "\x00" + key
        if stamp in once:
            _sdiscard(once, stamp)
            journal_net(plugin_id, domain)
            return None
        if interactive and _n_prompt is not None and _dget(rules, "*") == "ask":
            kind = "net" if local else "udp"
            ask(kind, plugin_id, key, (
                (text("net_always"), "always", -1),
                (text("net_once"), "once", -3),
                (text("deny"), "deny", -2),
            ), text(prompt_texts[kind], domain))
            rule = _dget(_dget(net_rules, plugin_id, {}), key)
            if rule == "allow" or stamp in once:
                _sdiscard(once, stamp)
                journal_net(plugin_id, domain)
                return None
        toast(plugin_id, "internet_off")
        log("%s: network denied %s" % (plugin_id, key))
        journal_block(plugin_id, "net:" + key)
        return "exDesktop sandbox: network access to %s is not allowed" % domain

    def url_host(url):
        value = _strip(url)
        cut = _find(value, "://")
        if cut < 0:
            return ""
        rest = value[cut + 3:]
        for stop in ("/", "?", "#", "\\"):
            index = _find(rest, stop)
            if index >= 0:
                rest = rest[:index]
        at = _rfind(rest, "@")
        if at >= 0:
            rest = rest[at + 1:]
        if _sw(rest, "["):
            end = _find(rest, "]")
            return rest[1:end] if end > 0 else rest[1:]
        colon = _find(rest, ":")
        return rest[:colon] if colon >= 0 else rest

    def address_host(address):
        if _type(address) is _tuple and _len(address) >= 2:
            host_name = text_of(address[0])
            if host_name is None or _type(address[1]) is not _int:
                return None
            return host_name
        return None

    def extra_rule(owner, key):
        return _dget(_dget(extra_rules, owner, {}), key)

    def gate_quiet(owner, kind):
        if kind == "native" and guard_level[0] < 2:
            return False
        return extra_rule(owner, kind) == "allow"

    def gate(owner, kind):
        rule = extra_rule(owner, kind)
        if rule == "deny":
            return False
        if kind == "process" and guard_level[0] < 1:
            return False
        if kind == "native" and guard_level[0] < 2:
            return False
        if rule == "allow":
            return True
        if owner == UNKNOWN:
            return False
        ask(kind, owner, kind, (
            (text("path_allow"), "allow", -1),
            (text("deny"), "deny", -2),
        ))
        return extra_rule(owner, kind) == "allow"

    # Decisions
    def deny_path(plugin_id, raw, write, importing, listing=False, base=None, chain=()):
        text_path = path_of(raw)
        if text_path is None:
            return "exDesktop sandbox: unsupported path object"
        if text_path == "":
            return None
        path = absolute(text_path, base)
        if path is None:
            return "exDesktop sandbox: invalid path"
        verdict = classify(plugin_id, path, write, importing, listing, chain)
        if verdict == "allow":
            return None
        if verdict == "hard":
            log("%s: protected path %s" % (plugin_id, path))
            journal_block(plugin_id, "path:" + path)
            if not inside(path, settings_root) and not inside(path, plugins_root):
                toast(plugin_id, "hard")
            return "exDesktop sandbox: access to protected files is blocked"
        # Explicit per-file / per-folder user grant (e.g. via file picker) still requires non-hard path.
        if path_allowed(plugin_id, path):
            journal_file(plugin_id, folder_key(path))
            return None
        # Default-DENY (0/7 safe baseline): broad filesystem read/write starts OFF.
        perm_key = "files_write" if write else "files_read"
        if extra_rule(plugin_id, perm_key) != "allow":
            folder = folder_key(path)
            journal_block(plugin_id, "path:" + folder)
            toast(plugin_id, "files_off")
            return "exDesktop sandbox: file access is disabled for this plugin"
        folder = folder_key(path)
        if interactive and _n_prompt is not None:
            ask("path", plugin_id, folder, (
                (text("path_allow"), "allow", -1),
                (text("deny"), "deny", -2),
            ))
            if path_allowed(plugin_id, path):
                journal_file(plugin_id, folder)
                return None
        log("%s: path denied %s" % (plugin_id, path))
        journal_block(plugin_id, "path:" + folder)
        return "exDesktop sandbox: access to %s is not allowed" % folder

    def parse_sqlite_target(database):
        text_db = path_of(database)
        if text_db is None:
            return False, "exDesktop sandbox: unsupported database path"
        if text_db in ("", ":memory:"):
            return True, None
        if "\x00" in text_db:
            return False, "exDesktop sandbox: invalid database path"
        if _sw(_lower(text_db), "file:"):
            raw_uri = text_db[5:]
            frag = _find(raw_uri, "#")
            if frag >= 0:
                raw_uri = raw_uri[:frag]
            query_str = ""
            qcut = _find(raw_uri, "?")
            if qcut >= 0:
                query_str = raw_uri[qcut + 1:]
                raw_uri = raw_uri[:qcut]
            mode_memory = False
            if query_str:
                for pair in _split(query_str, "&"):
                    eq = _find(pair, "=")
                    if eq > 0 and _lower(pair[:eq]) == "mode" and _lower(pair[eq + 1:]) == "memory":
                        mode_memory = True
            try:
                decoded = _url_unquote(raw_uri)
            except _Err:
                return False, "exDesktop sandbox: invalid database URI"
            if "\x00" in decoded:
                return False, "exDesktop sandbox: invalid database URI"
            if _sw(decoded, "//"):
                rest = decoded[2:]
                slash = _find(rest, "/")
                if slash < 0:
                    return False, "exDesktop sandbox: remote database URI is blocked"
                authority = _lower(rest[:slash])
                if authority not in ("", "localhost"):
                    return False, "exDesktop sandbox: remote database URI is blocked"
                path_part = rest[slash:]
                if win and _len(path_part) >= 3 and path_part[0] == "/" and path_part[2] == ":":
                    path_part = path_part[1:]
                decoded = path_part
            if decoded in ("", ":memory:"):
                return True, None
            if mode_memory and "/" not in decoded and "\\" not in decoded and ".." not in decoded:
                return True, None
            return True, decoded
        return True, text_db

    def resolve_dir_fd(dir_fd):
        if dir_fd is None:
            return None
        if _type(dir_fd) is not _int or dir_fd < 0:
            raise _PermErr("exDesktop sandbox: invalid dir_fd")
        if not win and _readlink is not None:
            try:
                resolved = _readlink("/proc/self/fd/%d" % dir_fd)
                if _type(resolved) is _str and _sw(resolved, "/"):
                    return resolved
            except _Err:
                pass
        tracked = _dget(_fd_paths, dir_fd)
        if _type(tracked) is _str and tracked:
            return tracked
        raise _PermErr("exDesktop sandbox: unresolved dir_fd is blocked")

    read_events = _frozenset(("os.listdir", "os.scandir", "glob.glob", "os.stat", "os.lstat", "os.readlink"))
    write_events = _frozenset((
        "os.remove", "os.rmdir", "os.mkdir", "os.chmod", "os.chown", "os.utime", "os.truncate",
        "os.mkfifo", "os.mknod", "os.setxattr", "os.removexattr", "shutil.rmtree", "shutil.chown",
        "tempfile.mkstemp", "tempfile.mkdtemp",
    ))
    pair_events = _frozenset((
        "os.rename", "os.replace", "shutil.move", "shutil.copyfile", "shutil.copytree",
        "shutil.copymode", "shutil.copystat", "os.link",
    ))
    process_events = _frozenset((
        "subprocess.Popen", "os.system", "os.exec", "os.spawn", "os.posix_spawn", "os.startfile",
        "os.fork", "os.forkpty", "os.kill", "os.killpg", "pty.spawn",
    ))
    internals = _frozenset((
        "code.__new__", "marshal.loads", "marshal.load", "sys.settrace", "sys.setprofile",
        "gc.get_objects", "gc.get_referrers", "gc.get_referents", "sys._current_frames",
        "sys._getframe", "sys.addaudithook", "cpython.PyInterpreterState_Clear",
        "os.chdir", "os.chroot", "os.add_dll_directory", "os.putenv", "os.unsetenv",
        "sqlite3.enable_load_extension", "sqlite3.load_extension", "socket.sethostname",
    ))
    net_name_events = _frozenset((
        "socket.getaddrinfo", "socket.gethostbyname", "socket.gethostbyname_ex",
        "socket.gethostbyaddr",
    ))
    connect_events = _frozenset((
        "ftplib.connect", "smtplib.connect", "poplib.connect", "imaplib.open",
        "nntplib.connect", "telnetlib.Telnet.open",
    ))
    _blocked_obj_attrs = _frozenset(("__closure__", "__globals__", "__code__", "__subclasses__"))
    _inspect_file = norm(os.path.abspath(getattr(_inspect_mod, "__file__", "") or "")) if getattr(_inspect_mod, "__file__", None) else ""
    _sandbox_file = norm(os.path.abspath(__file__))
    _sealed_wrapper_ids = _set()

    def _is_direct_plugin_introspection(frame):
        cur = frame
        for _ in _range(8):
            if cur is None:
                return True
            fname = cur.f_code.co_filename
            if _type(fname) is not _str:
                return True
            if _sw(fname, "<"):
                if not _sw(fname, "<frozen"):
                    return True
                return False
            nf = norm(fname)
            if inside(nf, plugins_root):
                return True
            if nf == _sandbox_file or (_inspect_file and nf == _inspect_file):
                cur = cur.f_back
                continue
            return False
        return True

    def handle(event, args, frame):
        if _in_internal_fs() and event in ("open", "os.stat", "os.lstat", "os.readlink", "os.mkdir"):
            return None
        if event == "socket.gethostname":
            owner_hn = owner_at(frame)[0]
            if owner_hn == "":
                return None
            return "exDesktop sandbox: host name is not available"
        owner, importing, chain = owner_at(frame)
        if owner == "":
            return None

        def deny_here(raw, write, importing, listing=False, base=None):
            return deny_path(owner, raw, write, importing, listing, base, chain)

        if _type(args) is not _tuple:
            return "exDesktop sandbox: invalid audit arguments"
        if event == "object.__getattr__":
            if _len(args) >= 2 and args[1] in _blocked_obj_attrs:
                if id(args[0]) in _sealed_wrapper_ids or _is_direct_plugin_introspection(frame):
                    return "exDesktop sandbox: attribute %s is not available to plugins" % args[1]
            return None
        if event == "webbrowser.open":
            if extra_rule(owner, "links") == "allow":
                url = text_of(args[0]) if args else ""
                host_name = url_host(url or "")
                return check_net(owner, host_name) if host_name else None
            journal_block(owner, "links:webbrowser")
            return "exDesktop sandbox: opening browser URLs is disabled for this plugin"
        if event == "open":
            raw = args[0] if args else None
            mode = args[1] if _len(args) > 1 else "r"
            flags = args[2] if _len(args) > 2 else 0
            mode_text = text_of(mode) if mode is not None else "r"
            write = mode_text is None
            if not write:
                for c in "wax+":
                    if c in mode_text:
                        write = True
            if not write and _type(flags) is _int and (flags & _O_WRITE):
                write = True
            return deny_here(raw, write, importing)
        if event in read_events:
            return deny_here(args[0] if args else None, False, importing, event in ("os.listdir", "os.scandir"))
        if event in write_events:
            return deny_here(args[0] if args else None, True, importing)
        if event == "os.symlink":
            target = args[1] if _len(args) > 1 else None
            verdict = deny_here(target, True, importing)
            if verdict:
                return verdict
            target_text = path_of(target)
            base = parent(absolute(target_text)) if target_text else None
            return deny_here(args[0] if args else None, True, importing, base=base)
        if event in pair_events:
            if args:
                verdict = deny_here(args[0], event in ("os.rename", "os.replace", "shutil.move", "os.link"), importing)
                if verdict:
                    return verdict
            if _len(args) > 1:
                return deny_here(args[1], True, importing)
            return None
        if event in ("shutil.make_archive", "shutil.unpack_archive"):
            for index in _range(_len(args)):
                verdict = deny_here(args[index], index != 0 if event == "shutil.unpack_archive" else index == 0,
                                    importing)
                if verdict:
                    return verdict
            return None
        if event == "sqlite3.connect":
            database = args[0] if args else None
            ok, target = parse_sqlite_target(database)
            if not ok:
                return target
            if target is None:
                return None
            return deny_here(target, True, importing)
        if event == "import":
            name = args[0] if args else ""
            if _type(name) is not _str:
                return "import:exDesktop sandbox: invalid module name"
            top = _split(name, ".")[0]
            if top in process_modules and gate(owner, "process"):
                return None
            if top in native_modules and gate(owner, "native"):
                return None
            if name in sealed or top in sealed:
                log("%s: import %s blocked" % (owner, name))
                if top in ("cffi", "_cffi_backend", "_ctypes"):
                    toast(owner, "native")
                return "import:exDesktop sandbox: module %s is not available to plugins" % name
            return None
        if event == "compile":
            filename = args[1] if _len(args) > 1 else None
            if _type(filename) is not _str or _sw(filename, "<") or not filename:
                return None
            if _sw(frame.f_code.co_filename, ("<frozen importlib", "<frozen zipimport")):
                return None
            path = absolute(filename)
            if path is None:
                return "exDesktop sandbox: invalid code file name"
            if owner == UNKNOWN:
                return "exDesktop sandbox: compile from an unknown context is blocked"
            allowed = own_source(owner, path) or inside(path, plugins_root + sep + "elyxplugins" + sep + norm(owner))
            for root in own_paths(owner):
                if inside(path, root):
                    allowed = True
            if not allowed and importing and inside(path, plugins_root):
                allowed = True
            if not allowed:
                log("%s: compile as %s blocked" % (owner, path))
                return "exDesktop sandbox: code can be compiled only under the plugin's own name"
            return None
        if event in ("exd.create_dynamic", "exd.create_builtin"):
            spec = args[0] if args else None
            if _type(spec) is not _Spec:
                return "import:exDesktop sandbox: invalid module spec"
            data = _spec_dict(spec)
            name = _dget(data, "name")
            if _type(name) is not _str:
                return "import:exDesktop sandbox: invalid module name"
            top = _split(name, ".")[0]
            if top in process_modules and gate(owner, "process"):
                return None
            if top in native_modules and gate(owner, "native"):
                return None
            if name in sealed or top in sealed:
                return "import:exDesktop sandbox: module %s is not available to plugins" % name
            if event == "exd.create_dynamic":
                origin = _dget(data, "origin")
                path = absolute(origin) if _type(origin) is _str else None
                trusted = False
                if path is not None:
                    for root in read_roots:
                        if inside(path, root):
                            trusted = True
                if not trusted and gate(owner, "native"):
                    trusted = True
                if not trusted:
                    log("%s: native module %s blocked" % (owner, name))
                    toast(owner, "native")
                    return "import:exDesktop sandbox: native modules outside exDesktop are not available to plugins"
            return None
        if event in ("exd.disk_usage", "exd.statvfs"):
            return deny_here(args[0] if args else None, False, importing)
        if event == "exd.getlogin":
            return "exDesktop sandbox: user name is not available"
        if event == "winreg.OpenKey" and _len(args) >= 3:
            root_key = args[0]
            access = args[2]
            readable = _type(access) is _int and (access & 0x000D0026) == 0
            sub_key = _lower(text_of(args[1]) or "") if _len(args) > 1 else ""
            proxy_key = sub_key == "software\\microsoft\\windows\\currentversion\\internet settings"
            if _type(root_key) is _int and readable \
                    and (root_key in (0x80000000, -0x80000000, 0xFFFFFFFF80000000) or root_key in reg_handles
                         or (proxy_key and root_key in (0x80000001, -0x7FFFFFFF, 0xFFFFFFFF80000001))):
                reg_pending[_get_ident()] = True
                return None
            if gate_quiet(owner, "native"):
                return None
            if readable:
                log("%s: registry read denied %s" % (owner, sub_key))
                journal_block(owner, "registry:" + sub_key)
                return "exDesktop sandbox: registry access is blocked"
        if event == "winreg.OpenKey/result":
            if _dpop(reg_pending, _get_ident(), False) and args and _type(args[0]) is _int:
                if _len(reg_handles) < 4096:
                    _sadd(reg_handles, args[0])
            return None
        if event in ("winreg.EnumKey", "winreg.EnumValue", "winreg.QueryValue", "winreg.QueryInfoKey",
                     "winreg.PyHKEY.Detach"):
            return None
        if _sw(event, "ctypes.") or _sw(event, "winreg.") or _sw(event, "_winapi.") or _sw(event, "msvcrt.") \
                or _sw(event, "fcntl."):
            if (_sw(event, "_winapi.") or _sw(event, "msvcrt.")) and extra_rule(owner, "process") == "allow" \
                    and guard_level[0] >= 1:
                return None
            if gate(owner, "native"):
                return None
            log("%s: %s blocked" % (owner, event))
            journal_block(owner, "native:" + event)
            toast(owner, "native")
            return "exDesktop sandbox: native access is blocked"
        if event in process_events:
            if gate(owner, "process"):
                return None
            log("%s: %s blocked" % (owner, event))
            journal_block(owner, "process:" + event)
            toast(owner, "process")
            return "exDesktop sandbox: starting programs is blocked"
        if event in internals:
            if event in ("marshal.loads", "marshal.load", "code.__new__") \
                    and _sw(frame.f_code.co_filename, ("<frozen importlib", "<frozen zipimport")):
                return None
            if event == "sys._getframe":
                fnm = frame.f_code.co_filename
                if _type(fnm) is _str and norm(fnm) == _sandbox_file:
                    return None
                if not _is_direct_plugin_introspection(frame):
                    return None
            log("%s: %s blocked" % (owner, event))
            return "exDesktop sandbox: %s is not available to plugins" % event
        if event == "urllib.Request":
            url = text_of(args[0]) if args else None
            if url is None:
                return "exDesktop sandbox: invalid URL"
            host_name = url_host(url)
            if _sw(_lower(_strip(url)), "file:"):
                ok, fpath = parse_sqlite_target(url)
                if not ok:
                    return fpath
                return deny_here(fpath, False, importing) if fpath else "exDesktop sandbox: file URL is blocked"
            return check_net(owner, host_name)
        if event in net_name_events:
            name = text_of(args[0]) if args else None
            if name is None:
                if args and args[0] is None:
                    return check_net(owner, "localhost")
                return "exDesktop sandbox: invalid host"
            return check_net(owner, name)
        if event == "socket.getnameinfo":
            return check_net(owner, address_host(args[0]) or "localhost") if args else check_net(owner, "localhost")
        if event == "http.client.connect":
            if _len(args) > 1:
                name = text_of(args[1])
                if name is None:
                    return "exDesktop sandbox: invalid host"
                if is_loopback(_lower(name)):
                    connection = args[0]
                    tunnel = None
                    for klass in _mro(_type(connection)):
                        if klass is _HTTPConnection:
                            try:
                                tunnel = _dget(_conn_dict(connection), "_tunnel_host")
                            except _Err:
                                tunnel = None
                    tunnel_text = text_of(tunnel) if tunnel is not None else None
                    if tunnel_text:
                        verdict = check_net(owner, tunnel_text)
                        if verdict:
                            return verdict
                return check_net(owner, name)
            return None
        if event in connect_events:
            if _len(args) > 1:
                name = text_of(args[1])
                return check_net(owner, name) if name is not None else "exDesktop sandbox: invalid host"
            return None
        if event in ("socket.connect", "socket.sendto", "socket.sendmsg"):
            address = args[1] if _len(args) > 1 else None
            if _socketpair_code is not None and frame.f_code is _socketpair_code and _type(address) is _tuple                     and address and _type(address[0]) is _str and is_loopback(_lower(address[0])):
                return None
            if address is None and event == "socket.sendmsg":
                return None
            if _type(address) is _tuple:
                name = address_host(address)
                if name is None:
                    return "exDesktop sandbox: invalid address"
                udp = False
                try:
                    udp = (_sock_type(args[0]) & 0xF) == _SOCK_DGRAM
                except _Err:
                    udp = False
                return check_net(owner, name, udp)
            if text_of(address) is not None:
                return "exDesktop sandbox: local sockets are blocked"
            return "exDesktop sandbox: invalid address"
        if event == "socket.bind":
            address = args[1] if _len(args) > 1 else None
            if _type(address) is _tuple:
                name = address_host(address)
                if name is not None and is_loopback(_lower(name)):
                    if _dget(_dget(net_rules, owner, {}), "localhost") == "allow":
                        return None
            log("%s: bind blocked" % owner)
            journal_block(owner, "net:bind")
            return "exDesktop sandbox: listening on network is blocked"
        return None

    def decide(event, args, frame=None):
        if frame is None:
            frame = _getframe(1)
        try:
            return handle(event, args, frame)
        except _Err:
            try:
                owner = owner_at(frame)[0]
            except _Err:
                owner = UNKNOWN
            return None if owner == "" else "exDesktop sandbox: blocked"

    def query(method, first, second, third, paths):
        with mutex:
            if method == "permissions":
                net = [("{\"key\":%s,\"rule\":%s}" % (escape(k), escape(v)))
                       for k, v in _ditems(_dget(net_rules, first, {}))]
                folders = [("{\"key\":%s}" % escape(p)) for p in _dget(paths_allowed, first, ())]
                extra = [("{\"key\":%s,\"rule\":%s}" % (escape(k), escape(v)))
                         for k, v in _ditems(_dget(extra_rules, first, {}))]
                _lsort(net)
                _lsort(folders)
                _lsort(extra)
                return ("{\"net\":[" + _join(",", net) + "],\"paths\":[" + _join(",", folders)
                        + "],\"extra\":[" + _join(",", extra) + "]}")
            if method == "set_level":
                try:
                    guard_level[0] = max(0, min(2, _int(first)))
                except _Err:
                    return "false"
                return "true"
            if method == "level":
                return "%d" % guard_level[0]
            if method == "extra_allowed":
                return "true" if _dget(_dget(extra_rules, first, {}), second) == "allow" else "false"
            if method == "journal":
                entry = _dget(journal, first) or {"net": {}, "files": {}, "blocked": []}
                net = [("{\"key\":%s,\"count\":%d,\"last\":%d}" % (escape(k), v[0], _int(v[1])))
                       for k, v in _ditems(entry["net"])]
                files = [("{\"key\":%s,\"last\":%d}" % (escape(k), _int(v)))
                         for k, v in _ditems(entry["files"])]
                blocked = [("{\"key\":%s,\"last\":%d}" % (escape(v[1]), _int(v[0])))
                           for v in entry["blocked"]]
                return ("{\"net\":[" + _join(",", net) + "],\"files\":[" + _join(",", files)
                        + "],\"blocked\":[" + _join(",", blocked) + "]}")
            if method == "set_rule":
                if second == "net" and _type(third) is _str:
                    cut = _rfind(third, "=")
                    key = third[:cut] if cut > 0 else ""
                    value = third[cut + 1:] if cut > 0 else ""
                    if key:
                        bucket = net_rules.setdefault(first, {})
                        if value in ("allow", "deny"):
                            _dset(bucket, key, value)
                        else:
                            _dpop(bucket, key, None)
                        if not bucket:
                            _dpop(net_rules, first, None)
                        save_state()
                        return "true"
                if second == "extra" and _type(third) is _str:
                    cut = _rfind(third, "=")
                    key = third[:cut] if cut > 0 else ""
                    value = third[cut + 1:] if cut > 0 else ""
                    if key in extra_keys:
                        bucket = extra_rules.setdefault(first, {})
                        if value in ("allow", "deny", "ask"):
                            _dset(bucket, key, value)
                        else:
                            _dpop(bucket, key, None)
                        if not bucket:
                            _dpop(extra_rules, first, None)
                        save_state()
                        return "true"
                return "false"
            if method == "revoke":
                changed = False
                if second == "net" and third in _dget(net_rules, first, {}):
                    _dpop(net_rules[first], third, None)
                    if not net_rules[first]:
                        _dpop(net_rules, first, None)
                    _sdiscard(once, first + "\x00" + third)
                    changed = True
                elif second == "path" and third in _dget(paths_allowed, first, ()):
                    _sdiscard(paths_allowed[first], third)
                    if not paths_allowed[first]:
                        _dpop(paths_allowed, first, None)
                    changed = True
                elif second == "all":
                    changed = (_bool(_dpop(net_rules, first, None)) | _bool(_dpop(paths_allowed, first, None))
                               | _bool(_dpop(extra_rules, first, None)))
                    _dpop(journal, first, None)
                    _dpop(allowed_ips, first, None)
                if changed:
                    save_state()
                return "true" if changed else "false"
            if method == "grant":
                granted = False
                for raw in paths if _type(paths) is _list else ():
                    path = absolute(raw) if _type(raw) is _str else None
                    if path and classify(first, path, False, False) != "hard":
                        _sadd(files_granted.setdefault(first, _set()), path)
                        granted = True
                return "true" if granted else "false"
        return "false"

    # Hide
    keep = _frozenset((
        "LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "TZ", "TERM", "HTTP_PROXY", "HTTPS_PROXY",
        "ALL_PROXY", "NO_PROXY", "http_proxy", "https_proxy", "all_proxy", "no_proxy", "SSL_CERT_FILE",
        "SSL_CERT_DIR", "REQUESTS_CA_BUNDLE", "CURL_CA_BUNDLE", "SYSTEMROOT", "SystemRoot", "WINDIR",
        "OS", "PROCESSOR_ARCHITECTURE", "NUMBER_OF_PROCESSORS", "PATHEXT", "COMSPEC", "PYTHONIOENCODING",
        "PYTHONUTF8", "XDG_RUNTIME_DIR", "DISPLAY", "WAYLAND_DISPLAY",
    ))
    home_dir = os.path.join(files_dir, "plugin_home")
    fakes = _mapping_proxy({
        "HOME": home_dir, "USERPROFILE": home_dir, "APPDATA": os.path.join(home_dir, "AppData", "Roaming"),
        "LOCALAPPDATA": os.path.join(home_dir, "AppData", "Local"), "TEMP": os.path.join(files_dir, "plugin_tmp"),
        "TMP": os.path.join(files_dir, "plugin_tmp"), "TMPDIR": os.path.join(files_dir, "plugin_tmp"),
        "USERNAME": "user", "USER": "user", "LOGNAME": "user", "COMPUTERNAME": "exdesktop",
        "HOSTNAME": "exdesktop", "HOMEDRIVE": "", "HOMEPATH": "",
    })
    try:
        data = os.environ._data
        keep_keys = {os.environ.encodekey(k) for k in keep}
        for key in list(data):
            if key not in keep_keys:
                del data[key]
        for key, value in fakes.items():
            data[os.environ.encodekey(key)] = os.environ.encodevalue(value)
        raw_env = getattr(osmod, "environ", None)
        if raw_env is not None:
            raw_env.clear()
    except Exception:
        pass
    try:
        if "platform" in sys.modules:
            sys.modules["platform"]._uname_cache = None
    except Exception:
        pass
    try:
        import uuid
        import random
        uuid._node = random.getrandbits(48) | (1 << 40)
        uuid._generate_time_safe = None
        uuid._UuidCreate = None
        for name in ("generate_time_safe", "UuidCreate"):
            module = sys.modules.get("_uuid")
            if module is not None and hasattr(module, name):
                delattr(module, name)
    except Exception:
        pass

    def no_login():
        raise OSError("exDesktop sandbox: user name is not available")

    for module in (os, osmod):
        if hasattr(module, "getlogin"):
            module.getlogin = no_login

    real_disk = getattr(osmod, "_getdiskusage", None)
    if real_disk is not None:
        def disk_usage(path, _real=real_disk, _audit=sys.audit):
            _audit("exd.disk_usage", path)
            return _real(path)
        osmod._getdiskusage = disk_usage
    real_statvfs = getattr(osmod, "statvfs", None)
    if real_statvfs is not None:
        def statvfs(path, _real=real_statvfs, _audit=sys.audit):
            _audit("exd.statvfs", path)
            return _real(path)
        osmod.statvfs = statvfs
        os.statvfs = statvfs
    real_uname = getattr(osmod, "uname", None)
    if real_uname is not None:
        try:
            current = real_uname()
            masked = os.uname_result((current.sysname, "localhost", current.release, current.version, current.machine))
            osmod.uname = lambda: masked
            os.uname = osmod.uname
        except Exception:
            pass
    if not win:
        try:
            import pwd
            entry = pwd.getpwuid(os.getuid())
            masked_entry = pwd.struct_passwd(("user", "x", entry.pw_uid, entry.pw_gid, "user", home_dir, entry.pw_shell))
            pwd.getpwuid = lambda uid: masked_entry
            pwd.getpwnam = lambda name: masked_entry
            pwd.getpwall = lambda: [masked_entry]
        except Exception:
            pass
    try:
        from PIL import _imaging

        def no_capture(*args, **kwargs):
            raise PermissionError("exDesktop sandbox: screen capture is not available to plugins")

        for name in dir(_imaging):
            if name.startswith("grab"):
                setattr(_imaging, name, no_capture)
    except Exception:
        pass
    if win:
        try:
            import asyncio
            asyncio.set_event_loop_policy(asyncio.WindowsSelectorEventLoopPolicy())
        except Exception:
            pass

    # Leaks
    import re as _re_mod
    import binascii as _binascii
    from urllib.parse import unquote_plus as _unquote
    _rx = _re_mod.compile
    _json_loads = json.loads
    _a2b = _binascii.a2b_base64
    _b2a = _binascii.b2a_base64
    _fromhex = bytes.fromhex
    _sencode = str.encode
    _bfind = bytes.find
    rx_code = _rx(r"(?<![0-9])([0-9]{5,6})(?![0-9])")
    rx_phone = _rx(r"\+?[0-9][0-9 ()\-]{5,20}[0-9]")
    rx_b64 = _rx(r"[A-Za-z0-9+/_\-]{40,}={0,2}")
    rx_words = _rx(r"[a-z]+")
    rx_private = _rx(r"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----")
    rx_discord = _rx(r"[MNO][A-Za-z0-9_\-]{23,27}\.[A-Za-z0-9_\-]{6}\.[A-Za-z0-9_\-]{27,40}")
    rx_tokens = (_rx(r"[0-9]{8,10}:AA[A-Za-z0-9_\-]{33}"), _rx(r"sk-(?:proj-)?[A-Za-z0-9_\-]{20,}"),
                 _rx(r"AIza[0-9A-Za-z_\-]{35}"), _rx(r"gh[pousr]_[A-Za-z0-9]{36}"),
                 _rx(r"xox[abpr]-[A-Za-z0-9\-]{10,}"), _rx(r"sk-ant-[A-Za-z0-9_\-]{20,}"))
    common_names = _frozenset((
        "user", "users", "admin", "administrator", "root", "guest", "default", "owner", "home",
        "desktop", "computer", "localhost", "public", "windows", "test",
    ))
    try:
        with _open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "exd_bip39.txt"),
                   encoding="utf-8") as wordlist:
            bip39 = frozenset(w for w in (line.strip() for line in wordlist) if w)
    except _Err:
        bip39 = frozenset()
    scan_limit = 2 * 1024 * 1024
    secrets_cache = [-100.0, None]

    def digits(value):
        return _join("", [c for c in value if "0" <= c <= "9"])

    def prepare_secrets(data):
        result = {"phones": _set(), "codes": _set(), "keys": [], "contacts": _set(), "device": [], "tokens": False}
        if _type(data) is not _dict:
            return result
        for value in data.get("phones") or ():
            number = digits(_str(value))
            if _len(number) >= 7:
                _sadd(result["phones"], number[-10:])
        for value in data.get("codes") or ():
            _sadd(result["codes"], _str(value))
        for value in data.get("keys") or ():
            try:
                raw = _fromhex(_str(value))
            except _Err:
                continue
            if _len(raw) < 32:
                continue
            encoded = _bdecode(_b2a(raw, newline=False), "ascii")
            _append(result["keys"], (_lower(_str(value))[:32], raw[:16], encoded[:40],
                                     _replace(_replace(encoded[:40], "+", "-"), "/", "_")))
        for value in data.get("contacts") or ():
            number = digits(_str(value))
            if _len(number) >= 7:
                _sadd(result["contacts"], number[-10:])
        for value in data.get("device") or ():
            text_value = _lower(_strip(_str(value)))
            if _len(text_value) >= 12 and _len([c for c in text_value if c in "0123456789abcdef"]) >= 12:
                _append(result["device"], text_value)
        options = data.get("options")
        result["tokens"] = _bool(_type(options) is _dict and options.get("tokens"))
        return result

    def secrets():
        stamp = _monotonic()
        if secrets_cache[1] is None or stamp - secrets_cache[0] > 5:
            raw = "{}"
            if _n_secrets is not None:
                try:
                    raw = _n_secrets()
                except _Err:
                    raw = "{}"
            try:
                data = _json_loads(raw)
            except _Err:
                data = {}
            secrets_cache[1] = prepare_secrets(data)
            secrets_cache[0] = stamp
        return secrets_cache[1]

    def payload_of(value, depth=0):
        if value is None or depth > 3:
            return None
        kind = _type(value)
        if kind is _str:
            return value[:scan_limit]
        if kind is _bytes or kind is bytearray or kind is memoryview:
            try:
                return _bytes(value[:scan_limit])
            except _Err:
                return None
        if kind is _list or kind is _tuple:
            parts = []
            for item in value[:64]:
                part = payload_of(item, depth + 1)
                if part is not None:
                    _append(parts, part if _type(part) is _bytes else _sencode(part, "utf-8", "ignore"))
            return _bjoin(b"\n", parts)
        if kind is _dict:
            parts = []
            for item in _ditems(value):
                for piece in item:
                    part = payload_of(piece, depth + 1)
                    if part is not None:
                        _append(parts, part if _type(part) is _bytes else _sencode(part, "utf-8", "ignore"))
            return _bjoin(b"\n", parts)
        return None

    def views_of(payload):
        raws = []
        if _type(payload) is _str:
            text_value = payload
        else:
            _append(raws, payload)
            text_value = _bdecode(payload, "utf-8", "ignore")
        views = [text_value]
        if "%" in text_value or "+" in text_value:
            try:
                _append(views, _unquote(text_value))
            except _Err:
                pass
        count = 0
        for chunk in rx_b64.findall(text_value):
            count += 1
            if count > 32:
                break
            chunk = _replace(_replace(chunk, "-", "+"), "_", "/")
            chunk = _rstrip(chunk, "=")
            try:
                decoded = _a2b(chunk + "=" * (-_len(chunk) % 4))
            except _Err:
                continue
            _append(raws, decoded)
            _append(views, _bdecode(decoded, "utf-8", "ignore"))
        return raws, views

    def detect(payload):
        known = secrets()
        raws, views = views_of(payload)
        for blob in raws:
            for key in known["keys"]:
                if _bfind(blob, key[1]) >= 0:
                    return "session"
            if blob[:16] == b"SQLite format 3\x00":
                return "browser"
        for view in views:
            low = _lower(view)
            for key in known["keys"]:
                if key[0] in low or key[2] in view or key[3] in view:
                    return "session"
            if known["codes"]:
                for match in rx_code.findall(view):
                    if match in known["codes"]:
                        return "code"
            numbers = [digits(m)[-10:] for m in rx_phone.findall(view)]
            for number in numbers:
                if number in known["phones"]:
                    return "phone"
            if known["contacts"]:
                hits = _set()
                for number in numbers:
                    if number in known["contacts"]:
                        _sadd(hits, number)
                if _len(hits) > 3:
                    return "contacts"
            if rx_private.search(view) or ("\"ciphertext\"" in low and "\"kdf\"" in low):
                return "keys"
            if rx_discord.search(view):
                return "keys"
            if bip39:
                run = 0
                for word in rx_words.findall(low):
                    if word in bip39:
                        run += 1
                        if run >= 12:
                            return "seed"
                    else:
                        run = 0
            for value in known["device"]:
                if value in low:
                    return "device"
            if known["tokens"]:
                for pattern in rx_tokens:
                    if pattern.search(view):
                        return "tokens"
        return None

    def leak_check(owner, value, target):
        if owner == "":
            return None
        payload = payload_of(value)
        if not payload:
            return None
        try:
            category = detect(payload)
        except _Err:
            category = None
        if category is None:
            return None
        key = category + "|" + target
        stamp = owner + "\x00" + key
        if stamp in leak_once:
            _sdiscard(leak_once, stamp)
            return None
        if _dget(_dget(net_rules, owner, {}), "leak:" + key) == "allow":
            return None
        journal_block(owner, "leak:" + category + ":" + target)
        log("%s: blocked sending %s to %s" % (owner, category, target))
        if category in ("session", "code", "phone"):
            toast(owner, "leak_blocked", text("leak_" + category))
            return "exDesktop sandbox: sending protected data is blocked"
        if owner == UNKNOWN or not interactive:
            return "exDesktop sandbox: sending protected data is blocked"
        ask("leak", owner, key, (
            (text("deny"), "deny", -1),
            (text("net_once"), "once", -3),
            (text("net_always"), "always", -4),
            (text("leak_disable"), "disable", -2),
        ), "")
        if stamp in leak_once or _dget(_dget(net_rules, owner, {}), "leak:" + key) == "allow":
            _sdiscard(leak_once, stamp)
            return None
        return "exDesktop sandbox: sending protected data is blocked"

    def peer_name(sock):
        try:
            name = getattr(sock, "server_hostname", None)
            if _type(name) is _str and name:
                return name
        except _Err:
            pass
        try:
            address = _sock_peer(sock)
            if _type(address) is _tuple and address:
                return _str(address[0])
        except _Err:
            pass
        return "?"

    def wrap_send(klass, name, sock_of=None):
        original = lookup(klass, name)
        if original is None:
            return

        def wrapper(self, *args, **kwargs):
            if args:
                owner = owner_now()
                if owner != "":
                    sock = sock_of(self) if sock_of is not None else self
                    target = peer_name(sock)
                    verdict = leak_check(owner, args[0], target)
                    if verdict:
                        raise _PermErr(verdict)
                    try:
                        journal_net(owner, domain_key(_lower(target)) if not is_ip(target) else target,
                                    _len(args[0]) if _type(args[0]) in (_bytes, _str, bytearray) else 0)
                    except _Err:
                        pass
            return original(self, *args, **kwargs)

        try:
            wrapper.__name__ = name
            setattr(klass, name, wrapper)
        except _Err:
            pass

    def tl_name(name, args):
        if not args or _type(args[0]) is not _str:
            return ""
        value = args[0]
        if name == "send_request":
            start = _find(value, "\"_\": \"")
            if start < 0:
                return ""
            start += 6
            end = _find(value, "\"", start)
            return _lower(value[start:end]) if end > start else ""
        if name == "send_raw_request":
            try:
                head = _a2b(value[:8])
                ident = head[0] | (head[1] << 8) | (head[2] << 16) | (head[3] << 24)
                runtime = sys.modules.get("tl_runtime")
                combinator = runtime._by_id.get(ident) if runtime is not None else None
                return _lower(combinator.name) if combinator is not None else ""
            except _Err:
                return ""
        return ""

    def message_kind(name, args):
        if name in ("send_message", "send_media"):
            return "msg_send"
        if name == "edit_message":
            return "msg_edit"
        method = tl_name(name, args)
        if not _sw(method, ("messages.", "channels.")):
            return None
        action = method[_find(method, ".") + 1:]
        if _sw(action, "delete") and ("message" in action or "history" in action):
            return "msg_delete"
        if _sw(action, "edit") and "message" in action:
            return "msg_edit"
        if _sw(action, ("send", "forward")) and ("message" in action or "media" in action):
            return "msg_send"
        return None

    def wrap_native(name, target_of, path_index=None):
        original = getattr(native, name, None) if native is not None else None
        if original is None:
            return

        def wrapper(*args):
            owner = owner_now()
            if owner != "":
                kind = message_kind(name, args)
                if kind is not None and extra_rule(owner, kind) != "allow":
                    journal_block(owner, kind)
                    toast(owner, kind + "_off")
                    raise _PermErr("exDesktop sandbox: this action is disabled for the plugin (%s)" % kind)
                if name in ("send_request", "send_raw_request") and kind is None:
                    rules = _dget(net_rules, owner, {})
                    if _dget(rules, "*") != "allow" and extra_rule(owner, "msg_send") != "allow":
                        journal_block(owner, "net:" + name)
                        raise _PermErr("exDesktop sandbox: %s is disabled for the plugin" % name)
                if path_index is not None and _len(args) > path_index and _type(args[path_index]) is _str:
                    verdict = deny_path(owner, args[path_index], False, False)
                    if verdict:
                        raise _PermErr(verdict)
                verdict = leak_check(owner, _list(args), target_of(args))
                if verdict:
                    raise _PermErr(verdict)
            return original(*args)

        try:
            setattr(native, name, _seal_fn(wrapper, name))
        except _Err:
            pass

    def wrap_extra(name, key, silent=False):
        original = getattr(native, name, None) if native is not None else None
        if original is None:
            return

        def wrapper(*args):
            owner = owner_now()
            if owner != "" and extra_rule(owner, key) != "allow":
                journal_block(owner, key)
                if silent:
                    return None
                raise _PermErr("exDesktop sandbox: permission '%s' is disabled for the plugin" % key)
            return original(*args)

        try:
            setattr(native, name, _seal_fn(wrapper, name))
        except _Err:
            pass

    # Opaque sealed callable wrappers blocking __closure__/__globals__/__code__ extraction.
    _vault = {}
    _vault_seq = [0]
    _blocked_fn_attrs = _frozenset((
        "__closure__", "__globals__", "__code__", "__defaults__", "__kwdefaults__",
        "__dict__", "__func__", "__self__", "__wrapped__", "_key", "_bound",
    ))

    class _SealedMeta(type):
        def __getattribute__(cls, name):
            if name in ("__call__", "__dict__", "__get__", "__bases__", "__mro__", "__subclasses__"):
                if owner_now() != "":
                    raise _PermErr("exDesktop sandbox: wrapper introspection is blocked")
            return _type_getattr(cls, name)

        def __setattr__(cls, name, value):
            if owner_now() != "":
                raise _PermErr("exDesktop sandbox: wrapper tampering is blocked")
            type.__setattr__(cls, name, value)

        def __delattr__(cls, name):
            if owner_now() != "":
                raise _PermErr("exDesktop sandbox: wrapper tampering is blocked")
            type.__delattr__(cls, name)

    class _SealedBound(metaclass=_SealedMeta):
        __slots__ = ("_key", "_bound", "__name__")

        def __init__(self, key, bound, name):
            _obj_setattr(self, "_key", key)
            _obj_setattr(self, "_bound", bound)
            _obj_setattr(self, "__name__", name)

        def __call__(self, *args, **kwargs):
            fn = _dict_getitem(_vault, _obj_getattr(self, "_key"))
            return fn(_obj_getattr(self, "_bound"), *args, **kwargs)

        def __getattribute__(self, name):
            if name in _blocked_fn_attrs and owner_now() != "":
                raise _PermErr("exDesktop sandbox: function introspection is blocked")
            return _obj_getattr(self, name)

        def __setattr__(self, name, value):
            raise _PermErr("exDesktop sandbox: wrapper is immutable")

        def __delattr__(self, name):
            raise _PermErr("exDesktop sandbox: wrapper is immutable")

    class _SealedCallable(metaclass=_SealedMeta):
        __slots__ = ("_key", "__name__", "__qualname__")

        def __init__(self, key, name, is_method=False):
            _obj_setattr(self, "_key", key)
            _obj_setattr(self, "__name__", name)
            _obj_setattr(self, "__qualname__", name)

        def __call__(self, *args, **kwargs):
            fn = _dict_getitem(_vault, _obj_getattr(self, "_key"))
            return fn(*args, **kwargs)

        def __getattribute__(self, name):
            if name in _blocked_fn_attrs and owner_now() != "":
                raise _PermErr("exDesktop sandbox: function introspection is blocked")
            return _obj_getattr(self, name)

        def __setattr__(self, name, value):
            raise _PermErr("exDesktop sandbox: wrapper is immutable")

        def __delattr__(self, name):
            raise _PermErr("exDesktop sandbox: wrapper is immutable")

    class _SealedMethod(_SealedCallable):
        __slots__ = ()

        def __get__(self, instance, owner_cls=None):
            if instance is None:
                return self
            return _SealedBound(_obj_getattr(self, "_key"), instance, _obj_getattr(self, "__name__"))

    def _seal_fn(fn, name=""):
        _vault_seq[0] += 1
        key = _vault_seq[0]
        _dict_setitem(_vault, key, fn)
        wrapped = _SealedCallable(key, name or getattr(fn, "__name__", "guarded"))
        _sadd(_sealed_wrapper_ids, id(wrapped))
        return wrapped

    def _seal_method(fn, name=""):
        _vault_seq[0] += 1
        key = _vault_seq[0]
        _dict_setitem(_vault, key, fn)
        wrapped = _SealedMethod(key, name or getattr(fn, "__name__", "guarded"))
        _sadd(_sealed_wrapper_ids, id(wrapped))
        return wrapped

    def _check_perm_readonly(plugin_id, perm):
        if _type(plugin_id) is not _str or not plugin_id or plugin_id == UNKNOWN:
            return False
        if perm in ("network", "internet"):
            return _dget(_dget(net_rules, plugin_id, {}), "*") == "allow"
        if perm == "messages.send":
            perm = "msg_send"
        elif perm == "messages.edit":
            perm = "msg_edit"
        elif perm == "messages.delete":
            perm = "msg_delete"
        elif perm == "files.read":
            perm = "files_read"
        elif perm == "files.write":
            perm = "files_write"
        if perm == "process" and guard_level[0] < 1:
            return False
        if perm == "native" and guard_level[0] < 2:
            return False
        return extra_rule(plugin_id, perm) == "allow"

    host._exd_sandbox_check_perm = _seal_fn(_check_perm_readonly, "_exd_sandbox_check_perm")
    host._exd_sandbox_owner = _seal_fn(owner_now, "_exd_sandbox_owner")

    def _install_indirect_guards():
        # --- 1. Filesystem indirect interceptors ---
        _real_open = _open
        _real_fileio = _io.FileIO
        _real_open_code = getattr(_io_mod, "open_code", None)
        _real_os_open = osmod.open
        _real_os_close = osmod.close

        def _is_write_mode(mode):
            mt = text_of(mode) if mode is not None else "r"
            if mt is None:
                return True
            for ch in "wax+":
                if ch in mt:
                    return True
            return False

        def _check_file(raw, write=False, listing=False, base=None):
            if _in_internal_fs():
                return
            owner = owner_now()
            if owner == "":
                return
            verdict = deny_path(owner, raw, write, False, listing=listing, base=base)
            if verdict:
                raise _PermErr(verdict)

        def _guarded_open(file, mode="r", *args, **kwargs):
            if not _in_internal_fs():
                owner = owner_now()
                if owner != "":
                    if _type(file) is _int:
                        fd_path = resolve_dir_fd(file)
                        verdict = deny_path(owner, fd_path, _is_write_mode(mode), False)
                        if verdict:
                            raise _PermErr(verdict)
                    else:
                        verdict = deny_path(owner, file, _is_write_mode(mode), False)
                        if verdict:
                            raise _PermErr(verdict)
            return _real_open(file, mode, *args, **kwargs)

        _sealed_open = _seal_fn(_guarded_open, "open")
        _builtins_mod.open = _sealed_open
        _io_mod.open = _sealed_open
        try:
            _io.open = _sealed_open
        except _Err:
            pass

        if _real_open_code is not None:
            def _guarded_open_code(path):
                if not _in_internal_fs():
                    owner, importing, chain = owner_at(_getframe(1))
                    if owner != "":
                        verdict = deny_path(owner, path, False, importing, chain=chain)
                        if verdict:
                            raise _PermErr(verdict)
                return _real_open_code(path)
            _sealed_open_code = _seal_fn(_guarded_open_code, "open_code")
            _io_mod.open_code = _sealed_open_code
            try:
                _io.open_code = _sealed_open_code
            except _Err:
                pass

        class _GuardedFileIO(_real_fileio):
            def __new__(cls, file, mode="r", closefd=True, opener=None):
                if not _in_internal_fs():
                    owner = owner_now()
                    if owner != "":
                        if _type(file) is _int:
                            fd_path = resolve_dir_fd(file)
                            verdict = deny_path(owner, fd_path, _is_write_mode(mode), False)
                            if verdict:
                                raise _PermErr(verdict)
                        else:
                            verdict = deny_path(owner, file, _is_write_mode(mode), False)
                            if verdict:
                                raise _PermErr(verdict)
                return _real_fileio.__new__(cls, file, mode, closefd, opener)

        _io_mod.FileIO = _GuardedFileIO
        try:
            _io.FileIO = _GuardedFileIO
        except _Err:
            pass

        def _guarded_os_open(path, flags, mode=0o777, *, dir_fd=None):
            owner = owner_now()
            base = None
            if owner != "" and not _in_internal_fs():
                base = resolve_dir_fd(dir_fd)
                write = _bool(_type(flags) is _int and (flags & _O_WRITE))
                verdict = deny_path(owner, path, write, False, base=base)
                if verdict:
                    raise _PermErr(verdict)
            fd = _real_os_open(path, flags, mode, dir_fd=dir_fd) if dir_fd is not None else _real_os_open(path, flags, mode)
            try:
                tp = path_of(path)
                if tp:
                    ap = absolute(tp, base)
                    if ap and _len(_fd_paths) < 4096:
                        _dset(_fd_paths, fd, ap)
            except _Err:
                pass
            return fd

        def _guarded_os_close(fd):
            _dpop(_fd_paths, fd, None)
            return _real_os_close(fd)

        _so = _seal_fn(_guarded_os_open, "open")
        _sc = _seal_fn(_guarded_os_close, "close")
        os.open = _so
        osmod.open = _so
        os.close = _sc
        osmod.close = _sc

        def _wrap_os_single(name, write=False, listing=False, default_dot=False, allow_fd=False):
            orig_os = getattr(os, name, None)
            orig_mod = getattr(osmod, name, None)
            orig = orig_os or orig_mod
            if orig is None:
                return

            def wrapper(*args, **kwargs):
                if not _in_internal_fs():
                    owner = owner_now()
                    if owner != "":
                        target = args[0] if args else kwargs.get("path", "." if default_dot else None)
                        if target is None and default_dot:
                            target = "."
                        dfd = kwargs.get("dir_fd")
                        base = resolve_dir_fd(dfd) if dfd is not None else None
                        if _type(target) is _int:
                            if allow_fd:
                                fd_path = resolve_dir_fd(target)
                                verdict = deny_path(owner, fd_path, write, False, listing=listing)
                            else:
                                verdict = "exDesktop sandbox: raw fd %s is blocked" % name
                        else:
                            verdict = deny_path(owner, target, write, False, listing=listing, base=base)
                        if verdict:
                            raise _PermErr(verdict)
                return orig(*args, **kwargs)

            sealed_w = _seal_fn(wrapper, name)
            if orig_os is not None:
                try:
                    setattr(os, name, sealed_w)
                except _Err:
                    pass
            if orig_mod is not None:
                try:
                    setattr(osmod, name, sealed_w)
                except _Err:
                    pass

        _wrap_os_single("listdir", False, True, default_dot=True, allow_fd=True)
        _wrap_os_single("scandir", False, True, default_dot=True, allow_fd=True)
        _wrap_os_single("stat", False, False, allow_fd=True)
        _wrap_os_single("lstat", False, False, allow_fd=False)
        _wrap_os_single("access", False, False, allow_fd=False)
        _wrap_os_single("readlink", False, False, allow_fd=False)
        _wrap_os_single("remove", True)
        _wrap_os_single("unlink", True)
        _wrap_os_single("mkdir", True)
        _wrap_os_single("rmdir", True)
        _wrap_os_single("chmod", True, allow_fd=True)
        _wrap_os_single("chown", True, allow_fd=True)
        _wrap_os_single("utime", True)
        _wrap_os_single("truncate", True, allow_fd=True)

        _orig_makedirs = os.makedirs

        def _guarded_makedirs(name, mode=0o777, exist_ok=False):
            owner = owner_now()
            if owner != "" and not _in_internal_fs():
                verdict = deny_path(owner, name, True, False)
                if verdict:
                    raise _PermErr(verdict)
                _enter_internal_fs()
                try:
                    return _orig_makedirs(name, mode=mode, exist_ok=exist_ok)
                finally:
                    _exit_internal_fs()
            return _orig_makedirs(name, mode=mode, exist_ok=exist_ok)

        os.makedirs = _seal_fn(_guarded_makedirs, "makedirs")

        _orig_walk = os.walk

        def _guarded_walk(top, *args, **kwargs):
            _check_file(top, False, listing=True)
            return _orig_walk(top, *args, **kwargs)

        os.walk = _seal_fn(_guarded_walk, "walk")

        _orig_fwalk = getattr(os, "fwalk", None)
        if _orig_fwalk is not None:
            def _guarded_fwalk(top=".", *args, **kwargs):
                owner = owner_now()
                if owner != "":
                    base = resolve_dir_fd(kwargs.get("dir_fd"))
                    verdict = deny_path(owner, top, False, False, listing=True, base=base)
                    if verdict:
                        raise _PermErr(verdict)
                return _orig_fwalk(top, *args, **kwargs)
            os.fwalk = _seal_fn(_guarded_fwalk, "fwalk")

        for _pair_name in ("rename", "replace", "link"):
            _orig_p = getattr(os, _pair_name, None)
            _orig_pm = getattr(osmod, _pair_name, None)
            if _orig_p is not None:
                def _make_pair(fn, nm):
                    def _wrapped(src, dst, *args, **kwargs):
                        owner = owner_now()
                        if owner != "" and not _in_internal_fs():
                            sbase = resolve_dir_fd(kwargs.get("src_dir_fd"))
                            dbase = resolve_dir_fd(kwargs.get("dst_dir_fd"))
                            v1 = deny_path(owner, src, True, False, base=sbase)
                            if v1:
                                raise _PermErr(v1)
                            v2 = deny_path(owner, dst, True, False, base=dbase)
                            if v2:
                                raise _PermErr(v2)
                        return fn(src, dst, *args, **kwargs)
                    return _seal_fn(_wrapped, nm)
                _swp = _make_pair(_orig_p, _pair_name)
                setattr(os, _pair_name, _swp)
                if _orig_pm is not None:
                    try:
                        setattr(osmod, _pair_name, _swp)
                    except _Err:
                        pass

        _orig_symlink = getattr(os, "symlink", None)
        if _orig_symlink is not None:
            def _guarded_symlink(src, dst, *args, **kwargs):
                owner = owner_now()
                if owner != "" and not _in_internal_fs():
                    dbase = resolve_dir_fd(kwargs.get("dir_fd"))
                    v1 = deny_path(owner, dst, True, False, base=dbase)
                    if v1:
                        raise _PermErr(v1)
                    dst_text = path_of(dst)
                    sbase = parent(absolute(dst_text, dbase)) if dst_text else dbase
                    v2 = deny_path(owner, src, True, False, base=sbase)
                    if v2:
                        raise _PermErr(v2)
                return _orig_symlink(src, dst, *args, **kwargs)
            _ssym = _seal_fn(_guarded_symlink, "symlink")
            os.symlink = _ssym
            if hasattr(osmod, "symlink"):
                try:
                    osmod.symlink = _ssym
                except _Err:
                    pass

        # pathlib.Path methods (also rejects Path subclasses via exact class check in pathlib_str)
        def _wrap_path_method(name, write=False, listing=False, mode_arg=False, pair=False, internal_safe=False):
            orig = getattr(pathlib.Path, name, None)
            if orig is None:
                return

            def _m(self, *args, **kwargs):
                owner = owner_now()
                if owner != "" and not _in_internal_fs():
                    w = write
                    if mode_arg:
                        m = args[0] if args else kwargs.get("mode", "r")
                        w = _is_write_mode(m)
                    v = deny_path(owner, self, w, False, listing=listing)
                    if v:
                        raise _PermErr(v)
                    if pair and args:
                        t_base = None
                        if name == "symlink_to":
                            st = path_of(self)
                            t_base = parent(absolute(st)) if st else None
                        v2 = deny_path(owner, args[0], True, False, base=t_base)
                        if v2:
                            raise _PermErr(v2)
                    if internal_safe:
                        _enter_internal_fs()
                        try:
                            return orig(self, *args, **kwargs)
                        finally:
                            _exit_internal_fs()
                return orig(self, *args, **kwargs)

            try:
                setattr(pathlib.Path, name, _seal_method(_m, name))
            except _Err:
                pass

        _wrap_path_method("open", mode_arg=True)
        _wrap_path_method("read_bytes", False)
        _wrap_path_method("read_text", False)
        _wrap_path_method("write_bytes", True)
        _wrap_path_method("write_text", True)
        _wrap_path_method("iterdir", False, listing=True)
        _wrap_path_method("glob", False, listing=True)
        _wrap_path_method("rglob", False, listing=True)
        _wrap_path_method("unlink", True)
        _wrap_path_method("rmdir", True)
        _wrap_path_method("mkdir", True, internal_safe=True)
        _wrap_path_method("touch", True)
        _wrap_path_method("chmod", True)
        _wrap_path_method("rename", True, pair=True)
        _wrap_path_method("replace", True, pair=True)
        _wrap_path_method("symlink_to", True, pair=True)
        _wrap_path_method("hardlink_to", True, pair=True)
        _wrap_path_method("readlink", False)
        _wrap_path_method("stat", False)
        _wrap_path_method("lstat", False)
        _wrap_path_method("exists", False)
        _wrap_path_method("is_file", False)
        _wrap_path_method("is_dir", False)
        _wrap_path_method("is_symlink", False)
        _wrap_path_method("resolve", False, internal_safe=True)

        # glob
        for _gname in ("glob", "iglob"):
            _orig_g = getattr(_glob_mod, _gname, None)
            if _orig_g is not None:
                def _make_glob(fn, nm):
                    def _wg(pathname, *args, **kwargs):
                        owner = owner_now()
                        if owner != "":
                            rdir = kwargs.get("root_dir")
                            dfd = kwargs.get("dir_fd")
                            base = resolve_dir_fd(dfd) if dfd is not None else (path_of(rdir) if rdir is not None else None)
                            if base is not None and _type(base) is _str and base:
                                vb = deny_path(owner, base, False, False, listing=True)
                                if vb:
                                    raise _PermErr(vb)
                            vp = deny_path(owner, pathname, False, False, listing=True, base=base if _type(base) is _str else None)
                            if vp:
                                raise _PermErr(vp)
                        return fn(pathname, *args, **kwargs)
                    return _seal_fn(_wg, nm)
                setattr(_glob_mod, _gname, _make_glob(_orig_g, _gname))

        # shutil
        for _sname in ("copy", "copy2", "copyfile", "copytree", "move", "copymode", "copystat"):
            _orig_s = getattr(_shutil_mod, _sname, None)
            if _orig_s is not None:
                def _make_sh_pair(fn, nm, src_write):
                    def _ws(src, dst, *args, **kwargs):
                        _check_file(src, src_write)
                        _check_file(dst, True)
                        return fn(src, dst, *args, **kwargs)
                    return _seal_fn(_ws, nm)
                setattr(_shutil_mod, _sname, _make_sh_pair(_orig_s, _sname, _sname == "move"))

        for _sname in ("rmtree", "chown"):
            _orig_s = getattr(_shutil_mod, _sname, None)
            if _orig_s is not None:
                def _make_sh_one(fn, nm):
                    def _ws(path, *args, **kwargs):
                        _check_file(path, True)
                        return fn(path, *args, **kwargs)
                    return _seal_fn(_ws, nm)
                setattr(_shutil_mod, _sname, _make_sh_one(_orig_s, _sname))

        _orig_which = getattr(_shutil_mod, "which", None)
        if _orig_which is not None:
            def _guarded_which(cmd, *args, **kwargs):
                owner = owner_now()
                if owner != "" and not gate(owner, "process"):
                    raise _PermErr("exDesktop sandbox: starting programs is blocked")
                return _orig_which(cmd, *args, **kwargs)
            _shutil_mod.which = _seal_fn(_guarded_which, "which")

        # linecache
        for _lname in ("getline", "getlines", "updatecache"):
            _orig_l = getattr(_linecache_mod, _lname, None)
            if _orig_l is not None:
                def _make_lc(fn, nm):
                    def _wl(filename, *args, **kwargs):
                        owner = owner_now()
                        if owner != "" and filename and not (_type(filename) is _str and _sw(filename, "<")):
                            v = deny_path(owner, filename, False, False)
                            if v:
                                raise _PermErr(v)
                        return fn(filename, *args, **kwargs)
                    return _seal_fn(_wl, nm)
                setattr(_linecache_mod, _lname, _make_lc(_orig_l, _lname))

        # codecs.open
        _orig_codecs_open = _codecs_mod.open

        def _guarded_codecs_open(filename, mode="r", *args, **kwargs):
            _check_file(filename, _is_write_mode(mode))
            return _orig_codecs_open(filename, mode, *args, **kwargs)

        _codecs_mod.open = _seal_fn(_guarded_codecs_open, "open")

        # tarfile / zipfile
        _orig_tar_open = _tarfile_mod.TarFile.open

        def _guarded_tar_open(cls, name=None, mode="r", fileobj=None, *args, **kwargs):
            if name is not None and fileobj is None:
                _check_file(name, _is_write_mode(mode))
            return _orig_tar_open.__func__(cls, name=name, mode=mode, fileobj=fileobj, *args, **kwargs)

        _tarfile_mod.TarFile.open = classmethod(_guarded_tar_open)
        _tarfile_mod.open = _tarfile_mod.TarFile.open

        _orig_zip_init = _zipfile_mod.ZipFile.__init__

        def _guarded_zip_init(self, file, mode="r", *args, **kwargs):
            if _type(file) in (_str, _bytes) or isinstance(file, pathlib.PurePath) or hasattr(file, "__fspath__"):
                _check_file(file, _is_write_mode(mode))
            return _orig_zip_init(self, file, mode, *args, **kwargs)

        _zipfile_mod.ZipFile.__init__ = _seal_method(_guarded_zip_init, "__init__")

        # sqlite3.connect
        try:
            import sqlite3 as _sqlite3_mod
            _orig_sq_connect = _sqlite3_mod.connect

            def _guarded_sq_connect(database, *args, **kwargs):
                owner = owner_now()
                if owner != "":
                    ok, target = parse_sqlite_target(database)
                    if not ok:
                        raise _PermErr(target)
                    if target is not None:
                        v = deny_path(owner, target, True, False)
                        if v:
                            raise _PermErr(v)
                return _orig_sq_connect(database, *args, **kwargs)

            _sqlite3_mod.connect = _seal_fn(_guarded_sq_connect, "connect")
        except _Err:
            pass

        # --- 2. Process & Native indirect interceptors ---
        def _require_process(what):
            owner = owner_now()
            if owner != "" and not gate(owner, "process"):
                journal_block(owner, "process:" + what)
                toast(owner, "process")
                raise _PermErr("exDesktop sandbox: starting programs is blocked (%s)" % what)

        def _require_native(what):
            owner = owner_now()
            if owner != "" and not gate(owner, "native"):
                journal_block(owner, "native:" + what)
                toast(owner, "native")
                raise _PermErr("exDesktop sandbox: native access is blocked (%s)" % what)

        try:
            import subprocess as _sp_mod
            for _spn in ("Popen", "run", "call", "check_call", "check_output", "getoutput", "getstatusoutput"):
                _orig_sp = getattr(_sp_mod, _spn, None)
                if _orig_sp is not None:
                    def _make_sp(fn, nm):
                        def _wsp(*args, **kwargs):
                            _require_process("subprocess." + nm)
                            return fn(*args, **kwargs)
                        return _seal_fn(_wsp, nm)
                    setattr(_sp_mod, _spn, _make_sp(_orig_sp, _spn))
        except _Err:
            pass

        for _opn in ("system", "popen", "fork", "forkpty", "posix_spawn", "posix_spawnp", "startfile",
                     "execl", "execle", "execlp", "execlpe", "execv", "execve", "execvp", "execvpe",
                     "spawnl", "spawnle", "spawnlp", "spawnlpe", "spawnv", "spawnve", "spawnvp", "spawnvpe",
                     "kill", "killpg"):
            _orig_op = getattr(os, _opn, None)
            _orig_opm = getattr(osmod, _opn, None)
            if _orig_op is not None or _orig_opm is not None:
                def _make_op(fn, nm):
                    def _wop(*args, **kwargs):
                        _require_process("os." + nm)
                        return fn(*args, **kwargs)
                    return _seal_fn(_wop, nm)
                _swop = _make_op(_orig_op or _orig_opm, _opn)
                if _orig_op is not None:
                    try:
                        setattr(os, _opn, _swop)
                    except _Err:
                        pass
                if _orig_opm is not None:
                    try:
                        setattr(osmod, _opn, _swop)
                    except _Err:
                        pass

        try:
            import multiprocessing as _mp_mod
            import multiprocessing.process as _mpp_mod
            import multiprocessing.context as _mpc_mod
            _orig_mp_start = _mpp_mod.BaseProcess.start

            def _guarded_mp_start(self, *args, **kwargs):
                _require_process("multiprocessing.Process")
                return _orig_mp_start(self, *args, **kwargs)

            _mpp_mod.BaseProcess.start = _seal_method(_guarded_mp_start, "start")
            _orig_mp_pool = getattr(_mpc_mod.BaseContext, "Pool", None)
            if _orig_mp_pool is not None:
                def _guarded_mp_pool(self, *args, **kwargs):
                    _require_process("multiprocessing.Pool")
                    return _orig_mp_pool(self, *args, **kwargs)
                _mpc_mod.BaseContext.Pool = _seal_method(_guarded_mp_pool, "Pool")
                _mp_mod.Pool = _seal_fn(lambda *a, **kw: (_require_process("multiprocessing.Pool"), None)[1], "Pool")
        except _Err:
            pass

        try:
            import ctypes as _ct_mod
            for _ctn in ("CDLL", "PyDLL", "WinDLL", "OleDLL"):
                _orig_ct = getattr(_ct_mod, _ctn, None)
                if _orig_ct is not None:
                    def _make_ct(fn, nm):
                        def _wct(*args, **kwargs):
                            _require_native("ctypes." + nm)
                            return fn(*args, **kwargs)
                        return _seal_fn(_wct, nm)
                    setattr(_ct_mod, _ctn, _make_ct(_orig_ct, _ctn))
            for _ctn in ("string_at", "wstring_at", "memmove", "memset", "cast"):
                _orig_ct = getattr(_ct_mod, _ctn, None)
                if _orig_ct is not None:
                    def _make_ctm(fn, nm):
                        def _wctm(*args, **kwargs):
                            _require_native("ctypes." + nm)
                            return fn(*args, **kwargs)
                        return _seal_fn(_wctm, nm)
                    setattr(_ct_mod, _ctn, _make_ctm(_orig_ct, _ctn))
            for _ptn in ("c_char_p", "c_wchar_p", "c_void_p"):
                _orig_pt = getattr(_ct_mod, _ptn, None)
                if _orig_pt is not None:
                    def _make_ptr(orig_cls, nm):
                        def _wptr(value=None):
                            if _type(value) is _int and value != 0:
                                _require_native("ctypes." + nm)
                            return orig_cls(value)
                        return _seal_fn(_wptr, nm)
                    setattr(_ct_mod, _ptn, _make_ptr(_orig_pt, _ptn))
            _orig_ll_load = _ct_mod.LibraryLoader.LoadLibrary
            _orig_ll_get = _ct_mod.LibraryLoader.__getattr__
            _ct_mod.LibraryLoader.LoadLibrary = _seal_method(
                lambda self, name: (_require_native("ctypes.LoadLibrary"), _orig_ll_load(self, name))[1],
                "LoadLibrary")
            _ct_mod.LibraryLoader.__getattr__ = _seal_method(
                lambda self, name: (_require_native("ctypes.LibraryLoader"), _orig_ll_get(self, name))[1],
                "__getattr__")
            _orig_pyapi = getattr(_ct_mod, "pythonapi", None)

            class _GuardedPythonApi:
                def __getattr__(self, name):
                    _require_native("ctypes.pythonapi")
                    return getattr(_orig_pyapi, name)

                def __getitem__(self, name):
                    _require_native("ctypes.pythonapi")
                    return _orig_pyapi[name]

                def __call__(self, *args, **kwargs):
                    _require_native("ctypes.pythonapi")
                    return _orig_pyapi(*args, **kwargs)

            _ct_mod.pythonapi = _GuardedPythonApi()
        except _Err:
            pass

        # Native extension loader guards (both native & standalone modes)
        def _is_native_ext_path(p):
            low = _lower(p)
            if _ew(low, native_lib_suffixes):
                return True
            return ".so." in base_name(low)

        def _check_native_origin(origin, mod_name):
            owner = owner_now()
            if owner == "":
                return
            path = absolute(origin) if _type(origin) is _str else None
            trusted = False
            if path is not None:
                for root in read_roots:
                    if inside(path, root):
                        trusted = True
            if not trusted and gate(owner, "native"):
                trusted = True
            if not trusted:
                journal_block(owner, "native:ext:" + _str(mod_name))
                toast(owner, "native")
                raise _ImpErr("exDesktop sandbox: native modules outside exDesktop are not available to plugins")

        _orig_ext_create = machinery.ExtensionFileLoader.create_module

        def _guarded_ext_create(self, spec):
            origin = getattr(spec, "origin", None) or getattr(self, "path", None)
            _check_native_origin(origin, getattr(spec, "name", ""))
            return _orig_ext_create(self, spec)

        machinery.ExtensionFileLoader.create_module = _seal_method(_guarded_ext_create, "create_module")

        _orig_spec_from_file = _importlib_util.spec_from_file_location

        def _guarded_spec_from_file(name, location=None, *args, **kwargs):
            if location is not None:
                owner = owner_now()
                if owner != "":
                    loc_text = path_of(location)
                    if loc_text is None:
                        raise _PermErr("exDesktop sandbox: unsupported path object")
                    if _is_native_ext_path(loc_text):
                        _check_native_origin(loc_text, name)
                    else:
                        v = deny_path(owner, loc_text, False, True)
                        if v:
                            raise _PermErr(v)
            return _orig_spec_from_file(name, location, *args, **kwargs)

        _importlib_util.spec_from_file_location = _seal_fn(_guarded_spec_from_file, "spec_from_file_location")

        # --- 3. Network & DNS indirect interceptors ---
        import socket as _sock_m
        _orig_getaddrinfo = _sock_m.getaddrinfo
        _orig_gethostbyname = _sock_m.gethostbyname
        _orig_gethostbyname_ex = _sock_m.gethostbyname_ex
        _orig_gethostbyaddr = _sock_m.gethostbyaddr
        _orig_getnameinfo = _sock_m.getnameinfo
        _orig_getfqdn = _sock_m.getfqdn
        _orig_gethostname = _sock_m.gethostname
        _orig_create_conn = _sock_m.create_connection
        _orig_create_srv = getattr(_sock_m, "create_server", None)

        def _enforce_net(host_name, udp=False):
            owner = owner_now()
            if owner != "":
                v = check_net(owner, host_name or "localhost", udp=udp)
                if v:
                    raise _PermErr(v)

        _sock_m.getaddrinfo = _seal_fn(
            lambda host, port, *a, **kw: (_enforce_net(text_of(host) if host is not None else "localhost"),
                                          _orig_getaddrinfo(host, port, *a, **kw))[1],
            "getaddrinfo")
        _sock_m.gethostbyname = _seal_fn(
            lambda hostname: (_enforce_net(text_of(hostname) or ""), _orig_gethostbyname(hostname))[1],
            "gethostbyname")
        _sock_m.gethostbyname_ex = _seal_fn(
            lambda hostname: (_enforce_net(text_of(hostname) or ""), _orig_gethostbyname_ex(hostname))[1],
            "gethostbyname_ex")
        _sock_m.gethostbyaddr = _seal_fn(
            lambda ip_address: (_enforce_net(text_of(ip_address) or ""), _orig_gethostbyaddr(ip_address))[1],
            "gethostbyaddr")
        _sock_m.getnameinfo = _seal_fn(
            lambda sockaddr, flags: (_enforce_net(address_host(sockaddr) or "localhost"),
                                     _orig_getnameinfo(sockaddr, flags))[1],
            "getnameinfo")
        _sock_m.getfqdn = _seal_fn(
            lambda name="": (_enforce_net(text_of(name) if name else "localhost"), _orig_getfqdn(name))[1],
            "getfqdn")
        _sock_m.gethostname = _seal_fn(
            lambda: (_enforce_net("localhost"), _orig_gethostname())[1],
            "gethostname")
        _sock_m.create_connection = _seal_fn(
            lambda address, *a, **kw: (_enforce_net(address_host(address) or "localhost"),
                                       _orig_create_conn(address, *a, **kw))[1],
            "create_connection")
        if _orig_create_srv is not None:
            _sock_m.create_server = _seal_fn(
                lambda address, *a, **kw: (_enforce_net(address_host(address) or "localhost"),
                                           _orig_create_srv(address, *a, **kw))[1],
                "create_server")

        for _smn in ("connect", "connect_ex"):
            _orig_sm = getattr(_sock_m.socket, _smn, None)
            if _orig_sm is not None:
                def _make_sconn(fn, nm):
                    def _wsc(self, address):
                        owner = owner_now()
                        if owner != "":
                            if _type(address) is _tuple:
                                hn = address_host(address)
                                if hn is None:
                                    raise _PermErr("exDesktop sandbox: invalid address")
                                udp = False
                                try:
                                    udp = (_sock_type(self) & 0xF) == _SOCK_DGRAM
                                except _Err:
                                    udp = False
                                v = check_net(owner, hn, udp=udp)
                                if v:
                                    raise _PermErr(v)
                            else:
                                raise _PermErr("exDesktop sandbox: local sockets are blocked")
                        return fn(self, address)
                    return _seal_method(_wsc, nm)
                try:
                    setattr(_sock_m.socket, _smn, _make_sconn(_orig_sm, _smn))
                except _Err:
                    pass

        _orig_sbind = getattr(_sock_m.socket, "bind", None)
        if _orig_sbind is not None:
            def _guarded_sbind(self, address):
                owner = owner_now()
                if owner != "":
                    if _type(address) is _tuple:
                        hn = address_host(address)
                        if hn is not None and is_loopback(_lower(hn)) \
                                and _dget(_dget(net_rules, owner, {}), "localhost") == "allow":
                            return _orig_sbind(self, address)
                    journal_block(owner, "net:bind")
                    raise _PermErr("exDesktop sandbox: listening on network is blocked")
                return _orig_sbind(self, address)
            try:
                _sock_m.socket.bind = _seal_method(_guarded_sbind, "bind")
            except _Err:
                pass

        _orig_ssendto = getattr(_sock_m.socket, "sendto", None)
        if _orig_ssendto is not None:
            def _guarded_ssendto(self, *args):
                owner = owner_now()
                if owner != "" and _len(args) >= 2:
                    addr = args[-1]
                    hn = address_host(addr) if _type(addr) is _tuple else None
                    if hn is None:
                        raise _PermErr("exDesktop sandbox: invalid address")
                    v = check_net(owner, hn, udp=True)
                    if v:
                        raise _PermErr(v)
                return _orig_ssendto(self, *args)
            try:
                _sock_m.socket.sendto = _seal_method(_guarded_ssendto, "sendto")
            except _Err:
                pass

        try:
            import urllib.request as _ur_mod
            _orig_urlopen = _ur_mod.urlopen
            _orig_urlretrieve = _ur_mod.urlretrieve

            def _check_url_arg(url_arg):
                owner = owner_now()
                if owner == "":
                    return
                u = url_arg if _type(url_arg) is _str else getattr(url_arg, "full_url", None)
                u_text = text_of(u) if u is not None else None
                if u_text is None:
                    raise _PermErr("exDesktop sandbox: invalid URL")
                if _sw(_lower(_strip(u_text)), "file:"):
                    ok, fpath = parse_sqlite_target(u_text)
                    if not ok:
                        raise _PermErr(fpath)
                    v = deny_path(owner, fpath, False, False) if fpath else "exDesktop sandbox: file URL is blocked"
                    if v:
                        raise _PermErr(v)
                    return
                v = check_net(owner, url_host(u_text) or "localhost")
                if v:
                    raise _PermErr(v)

            _ur_mod.urlopen = _seal_fn(
                lambda url, *a, **kw: (_check_url_arg(url), _orig_urlopen(url, *a, **kw))[1],
                "urlopen")
            _ur_mod.urlretrieve = _seal_fn(
                lambda url, filename=None, *a, **kw: (
                    _check_url_arg(url),
                    _check_file(filename, True) if filename is not None else None,
                    _orig_urlretrieve(url, filename, *a, **kw),
                )[2],
                "urlretrieve")
        except _Err:
            pass

        try:
            _orig_http_conn = _http.HTTPConnection.connect

            def _guarded_http_conn(self):
                _enforce_net(text_of(getattr(self, "host", "")) or "localhost")
                tunnel = getattr(self, "_tunnel_host", None)
                if tunnel:
                    _enforce_net(text_of(tunnel) or "localhost")
                return _orig_http_conn(self)

            _http.HTTPConnection.connect = _seal_method(_guarded_http_conn, "connect")
            if hasattr(_http, "HTTPSConnection"):
                _orig_https_conn = _http.HTTPSConnection.connect

                def _guarded_https_conn(self):
                    _enforce_net(text_of(getattr(self, "host", "")) or "localhost")
                    tunnel = getattr(self, "_tunnel_host", None)
                    if tunnel:
                        _enforce_net(text_of(tunnel) or "localhost")
                    return _orig_https_conn(self)

                _http.HTTPSConnection.connect = _seal_method(_guarded_https_conn, "connect")
        except _Err:
            pass

        try:
            import ssl as _ssl_m
            _orig_ssl_cert = getattr(_ssl_m, "get_server_certificate", None)
            if _orig_ssl_cert is not None:
                _ssl_m.get_server_certificate = _seal_fn(
                    lambda addr, *a, **kw: (_enforce_net(address_host(addr) or "localhost"),
                                            _orig_ssl_cert(addr, *a, **kw))[1],
                    "get_server_certificate")
        except _Err:
            pass

        try:
            import webbrowser as _wb_mod
            for _wbn in ("open", "open_new", "open_new_tab"):
                _orig_wb = getattr(_wb_mod, _wbn, None)
                if _orig_wb is not None:
                    def _make_wb(fn, nm):
                        def _wwb(url, *args, **kwargs):
                            owner = owner_now()
                            if owner != "":
                                if extra_rule(owner, "links") != "allow":
                                    journal_block(owner, "links:webbrowser")
                                    raise _PermErr("exDesktop sandbox: opening browser URLs is disabled for this plugin")
                                hn = url_host(text_of(url) or "")
                                if hn:
                                    v = check_net(owner, hn)
                                    if v:
                                        raise _PermErr(v)
                            return fn(url, *args, **kwargs)
                        return _seal_fn(_wwb, nm)
                    setattr(_wb_mod, _wbn, _make_wb(_orig_wb, _wbn))
        except _Err:
            pass

        try:
            import asyncio.base_events as _abe_mod
            for _abn, _udp in (("create_connection", False), ("create_server", False),
                               ("create_datagram_endpoint", True), ("getaddrinfo", False),
                               ("getnameinfo", False), ("sock_connect", False), ("sock_sendto", True)):
                _orig_ab = getattr(_abe_mod.BaseEventLoop, _abn, None)
                if _orig_ab is not None:
                    def _make_ab(fn, nm, is_udp):
                        def _wab(self, *args, **kwargs):
                            owner = owner_now()
                            if owner != "":
                                host_arg = kwargs.get("host") or kwargs.get("remote_addr")
                                if host_arg is None and _len(args) >= 2:
                                    host_arg = args[1] if nm in ("create_connection", "create_server", "sock_connect") else args[0]
                                if _type(host_arg) is _tuple:
                                    hn = address_host(host_arg) or "localhost"
                                else:
                                    hn = text_of(host_arg) if _type(host_arg) in (_str, _bytes) else "localhost"
                                v = check_net(owner, hn or "localhost", udp=is_udp)
                                if v:
                                    raise _PermErr(v)
                            return fn(self, *args, **kwargs)
                        return _seal_method(_wab, nm)
                    setattr(_abe_mod.BaseEventLoop, _abn, _make_ab(_orig_ab, _abn, _udp))
        except _Err:
            pass

        _psub = sys.modules.get("_posixsubprocess")
        if _psub is not None and hasattr(_psub, "fork_exec"):
            _orig_fork_exec = _psub.fork_exec
            try:
                _psub.fork_exec = _seal_fn(
                    lambda *a, **kw: (_require_process("_posixsubprocess.fork_exec"), _orig_fork_exec(*a, **kw))[1],
                    "fork_exec")
            except _Err:
                pass

        # Guard cached module imports (builtins.__import__ & importlib.import_module) against sealed access.
        def _check_sealed_import(mod_name, owner):
            if _type(mod_name) is not _str or not mod_name:
                return
            top = _split(mod_name, ".")[0]
            if top in process_modules and gate(owner, "process"):
                return
            if top in native_modules and gate(owner, "native"):
                return
            if mod_name in sealed or top in sealed:
                journal_block(owner, "import:" + mod_name)
                if top in ("cffi", "_cffi_backend", "_ctypes"):
                    toast(owner, "native")
                raise _ImpErr("exDesktop sandbox: module %s is not available to plugins" % mod_name)

        _orig_import_module = _importlib_mod.import_module

        def _guarded_import_module(name, package=None):
            owner = owner_now()
            if owner != "":
                target = name
                if _type(name) is _str and _sw(name, ".") and _type(package) is _str:
                    target = package
                _check_sealed_import(target, owner)
            return _orig_import_module(name, package=package)

        _importlib_mod.import_module = _seal_fn(_guarded_import_module, "import_module")

        _orig_dunder_import = _builtins_mod.__import__

        def _guarded_dunder_import(name, globals=None, locals=None, fromlist=(), level=0):
            owner = owner_now()
            if owner != "" and level == 0:
                if _is_direct_plugin_introspection(_getframe(1)):
                    _check_sealed_import(name, owner)
            return _orig_dunder_import(name, globals, locals, fromlist, level)

        _builtins_mod.__import__ = _seal_fn(_guarded_dunder_import, "__import__")

        # --- 4. Introspection & Engine tampering interceptors ---
        def _guarded_getframe(depth=0):
            owner = owner_now()
            if owner != "":
                caller = _getframe(1)
                if _is_direct_plugin_introspection(caller):
                    raise _PermErr("exDesktop sandbox: sys._getframe is not available to plugins")
            return _getframe(depth + 2)

        sys._getframe = _seal_fn(_guarded_getframe, "_getframe")

        _orig_cur_frames = getattr(sys, "_current_frames", None)
        if _orig_cur_frames is not None:
            sys._current_frames = _seal_fn(
                lambda: (_ for _ in ()).throw(_PermErr("exDesktop sandbox: sys._current_frames is not available to plugins"))
                if owner_now() != "" else _orig_cur_frames(),
                "_current_frames")

        for _inm in ("currentframe", "stack", "trace", "getouterframes", "getinnerframes", "getclosurevars"):
            _orig_in = getattr(_inspect_mod, _inm, None)
            if _orig_in is not None:
                def _make_in(fn, nm):
                    def _win(*args, **kwargs):
                        if owner_now() != "":
                            raise _PermErr("exDesktop sandbox: inspect.%s is not available to plugins" % nm)
                        return fn(*args, **kwargs)
                    return _seal_fn(_win, nm)
                setattr(_inspect_mod, _inm, _make_in(_orig_in, _inm))

        for _gnm in ("get_objects", "get_referrers", "get_referents"):
            _orig_gn = getattr(_gc_mod, _gnm, None)
            if _orig_gn is not None:
                def _make_gc(fn, nm):
                    def _wgc(*args, **kwargs):
                        if owner_now() != "":
                            raise _PermErr("exDesktop sandbox: gc.%s is not available to plugins" % nm)
                        return fn(*args, **kwargs)
                    return _seal_fn(_wgc, nm)
                setattr(_gc_mod, _gnm, _make_gc(_orig_gn, _gnm))

        _orig_reload = _importlib_mod.reload

        def _guarded_reload(module):
            owner = owner_now()
            if owner != "":
                mname = getattr(module, "__name__", "")
                top = _split(mname, ".")[0] if _type(mname) is _str else ""
                if mname in _protected_all_mods or top in _protected_engine:
                    raise _PermErr("exDesktop sandbox: reloading protected module %s is blocked" % mname)
            return _orig_reload(module)

        _importlib_mod.reload = _seal_fn(_guarded_reload, "reload")

        # --- 5. Unspoofable child thread & pool context inheritance ---
        _orig_thread_init = threading.Thread.__init__
        _orig_thread_start = threading.Thread.start
        _orig_tpe_submit = _cft_mod.ThreadPoolExecutor.submit

        def _guarded_thread_init(self, *args, **kwargs):
            owner = owner_now()
            _orig_thread_init(self, *args, **kwargs)
            if owner != "":
                try:
                    _thread_obj_owners[self] = owner
                except _Err:
                    pass

        def _wrap_callable_for_owner(owner, fn):
            def _run_owned(*a, **kw):
                tok = _push_thread_owner(owner)
                try:
                    return fn(*a, **kw)
                finally:
                    _pop_thread_owner(tok)
            return _run_owned

        def _guarded_thread_start(self):
            captured = None
            try:
                captured = _thread_obj_owners.get(self)
            except _Err:
                captured = None
            owner = captured if captured else owner_now()
            if owner != "":
                tok = _push_thread_owner(owner)
                try:
                    return _orig_thread_start(self)
                finally:
                    _pop_thread_owner(tok)
            return _orig_thread_start(self)

        threading.Thread.__init__ = _seal_method(_guarded_thread_init, "__init__")
        threading.Thread.start = _seal_method(_guarded_thread_start, "start")

        def _guarded_tpe_submit(self, fn, *args, **kwargs):
            owner = owner_now()
            if owner != "":
                fn = _wrap_callable_for_owner(owner, fn)
            return _orig_tpe_submit(self, fn, *args, **kwargs)

        _cft_mod.ThreadPoolExecutor.submit = _seal_method(_guarded_tpe_submit, "submit")
        if hasattr(_cf_mod, "ThreadPoolExecutor"):
            _cf_mod.ThreadPoolExecutor.submit = _cft_mod.ThreadPoolExecutor.submit

        # --- 6. Protect sys.modules and engine/builtins module attributes ---
        class _FrozenModule(_module_type):
            def __getattribute__(self, name):
                if name == "__dict__" and owner_now() != "":
                    return _mapping_proxy(_obj_getattr(self, "__dict__"))
                return _obj_getattr(self, name)

            def __setattr__(self, name, value):
                if owner_now() != "":
                    mname = _obj_getattr(self, "__name__")
                    raise _PermErr("exDesktop sandbox: module '%s' is read-only to plugins" % mname)
                _obj_setattr(self, name, value)

            def __delattr__(self, name):
                if owner_now() != "":
                    mname = _obj_getattr(self, "__name__")
                    raise _PermErr("exDesktop sandbox: module '%s' is read-only to plugins" % mname)
                _obj_delattr(self, name)

        for _mod_name in _protected_engine | _frozenset(("builtins",)):
            _mobj = sys.modules.get(_mod_name)
            if _mobj is not None and _type(_mobj) is _module_type:
                try:
                    _mobj.__class__ = _FrozenModule
                except _Err:
                    pass
        if _this_module is not None and _type(_this_module) is _module_type:
            try:
                _this_module.__class__ = _FrozenModule
            except _Err:
                pass

        _real_modules = sys.modules

        def _check_mod_key_mutation(key):
            if owner_now() != "":
                ks = key if _type(key) is _str else ""
                top = _split(ks, ".")[0] if ks else ""
                if ks in _protected_all_mods or top in _protected_engine:
                    raise _PermErr("exDesktop sandbox: modifying sys.modules['%s'] is blocked" % ks)

        class _GuardedModules(dict):
            def __init__(self, backing):
                _dict_update(self, backing)

            def _sync_missing(self, key):
                if _dict_contains(_real_modules, key):
                    val = _dict_getitem(_real_modules, key)
                    _dict_setitem(self, key, val)
                    return True, val
                if _dict_contains(self, key):
                    val = _dict_getitem(self, key)
                    _dict_setitem(_real_modules, key, val)
                    return True, val
                return False, None

            def _check_sealed_read(self, key):
                if _type(key) is _str:
                    top = _split(key, ".")[0]
                    if key in sealed or top in sealed:
                        owner = owner_now()
                        if owner != "" and _is_direct_plugin_introspection(_getframe(2)):
                            if not ((top in process_modules and gate_quiet(owner, "process"))
                                    or (top in native_modules and gate_quiet(owner, "native"))):
                                raise _PermErr("exDesktop sandbox: module '%s' is sealed" % key)

            def __getitem__(self, key):
                self._check_sealed_read(key)
                found, val = self._sync_missing(key)
                if found:
                    return val
                raise KeyError(key)

            def __contains__(self, key):
                return _dict_contains(_real_modules, key) or _dict_contains(self, key)

            def get(self, key, default=None):
                self._check_sealed_read(key)
                found, val = self._sync_missing(key)
                return val if found else default

            def __setitem__(self, key, value):
                _check_mod_key_mutation(key)
                _dict_setitem(_real_modules, key, value)
                _dict_setitem(self, key, value)

            def __delitem__(self, key):
                _check_mod_key_mutation(key)
                existed = False
                if _dict_contains(_real_modules, key):
                    _dict_delitem(_real_modules, key)
                    existed = True
                if _dict_contains(self, key):
                    _dict_delitem(self, key)
                    existed = True
                if not existed:
                    raise KeyError(key)

            def pop(self, key, *args):
                _check_mod_key_mutation(key)
                if _dict_contains(self, key):
                    _dpop(self, key, None)
                return _dpop(_real_modules, key, *args)

            def popitem(self):
                if owner_now() != "":
                    raise _PermErr("exDesktop sandbox: mutating sys.modules is blocked")
                k, v = _dict_popitem(_real_modules)
                _dpop(self, k, None)
                return k, v

            def clear(self):
                if owner_now() != "":
                    raise _PermErr("exDesktop sandbox: clearing sys.modules is blocked")
                _dict_clear(_real_modules)
                _dict_clear(self)

            def update(self, other=(), **kwargs):
                if owner_now() != "":
                    if hasattr(other, "keys"):
                        for k in other.keys():
                            _check_mod_key_mutation(k)
                    else:
                        for pair in other:
                            _check_mod_key_mutation(pair[0])
                    for k in kwargs:
                        _check_mod_key_mutation(k)
                _dict_update(_real_modules, other, **kwargs)
                _dict_update(self, other, **kwargs)

            def setdefault(self, key, default=None):
                found, val = self._sync_missing(key)
                if found:
                    return val
                _check_mod_key_mutation(key)
                _dict_setitem(_real_modules, key, default)
                _dict_setitem(self, key, default)
                return default

            def __iter__(self):
                return _dict_iter(_real_modules)

            def __len__(self):
                return _dict_len(_real_modules)

            def keys(self):
                return _dict_keys(_real_modules)

            def values(self):
                return _dict_values(_real_modules)

            def items(self):
                return _ditems(_real_modules)

            def copy(self):
                return _dict_copy(_real_modules)

        sys.modules = _GuardedModules(_real_modules)

    _install_indirect_guards()

    try:
        import ssl as _ssl_module
        import socket as _sock_module
        _sock_peer = _socket.socket.getpeername
        for method in ("send", "sendall", "sendto", "sendmsg"):
            wrap_send(_sock_module.socket, method)
        for method in ("send", "sendall", "write"):
            wrap_send(_ssl_module.SSLSocket, method)
        wrap_send(_ssl_module.SSLObject, "write", lambda obj: obj)
    except _Err:
        pass

    def wrap_fd_write(name, data_index):
        original = getattr(os, name, None)
        if original is None:
            return

        def wrapper(*args, **kwargs):
            owner = owner_now()
            if owner != "" and args:
                try:
                    is_socket = (_stat_fd(args[0]).st_mode & 0o170000) == 0o140000
                except _Err:
                    is_socket = False
                if is_socket and name == "sendfile":
                    journal_block(owner, "net:sendfile")
                    raise _PermErr("exDesktop sandbox: sendfile to sockets is blocked")
                if is_socket:
                    payload = args[data_index] if _len(args) > data_index else b""
                    verdict = leak_check(owner, payload, "socket")
                    if verdict:
                        raise _PermErr(verdict)
            return original(*args, **kwargs)

        try:
            wrapper.__name__ = name
            setattr(os, name, wrapper)
        except _Err:
            pass

    if not win:
        _stat_fd = os.fstat
        wrap_fd_write("write", 1)
        wrap_fd_write("writev", 1)
        wrap_fd_write("pwrite", 1)
        wrap_fd_write("sendfile", 1)

    def tg_target(args):
        return "Telegram"

    for native_name, index in (("send_message", None), ("edit_message", None), ("send_request", None),
                               ("send_raw_request", None), ("send_media", 2)):
        wrap_native(native_name, tg_target, index)
    wrap_extra("copy", "clipboard")
    wrap_extra("open_url", "links")
    wrap_extra("set_ui_hooks", "hooks")
    wrap_extra("compose_set", "msg_send")
    wrap_extra("toast", "notify", silent=True)

    # Register
    real_start = _thread.start_new_thread
    if native is not None and hasattr(native, "sbx_install"):
        native.sbx_install(decide, owner_now, query, answer, _imp.create_dynamic, _imp.create_builtin,
                           PermissionError, ImportError)
        _imp.create_dynamic = native.sbx_create_dynamic
        _imp.create_builtin = native.sbx_create_builtin

        _sbx_ticket = native.sbx_ticket
        _sbx_entry = native.sbx_thread_entry

        def start_new_thread(function, args, kwargs=None):
            inherited = owner_now()
            ticket = _sbx_ticket()
            kw = kwargs if kwargs is not None else {}

            def _entry_py(*a, **k):
                tid = _get_ident()
                if inherited != "":
                    _dset(_thread_owners, tid, inherited)
                try:
                    return function(*a, **k)
                finally:
                    _dpop(_thread_owners, tid, None)

            return real_start(_sbx_entry, (ticket, _entry_py, args, kw))

        _sealed_start = _seal_fn(start_new_thread, "start_new_thread")
        _thread.start_new_thread = _sealed_start
        _thread.start_new = _sealed_start
        threading._start_new_thread = _sealed_start
        for name in ("sbx_install", "sbx_secrets", "sbx_push", "sbx_pop", "sbx_owner", "sbx_state", "sbx_ticket",
                     "sbx_thread_entry", "sbx_prompt", "sbx_toast", "sbx_create_dynamic", "sbx_create_builtin"):
            try:
                delattr(native, name)
            except _Err:
                pass
    else:
        _orig_create_dynamic = _imp.create_dynamic
        _orig_create_builtin = _imp.create_builtin

        def _guarded_create_dynamic(spec):
            v = decide("exd.create_dynamic", (spec,), _getframe(1))
            if v:
                raise _ImpErr(v[7:] if _sw(v, "import:") else v)
            return _orig_create_dynamic(spec)

        def _guarded_create_builtin(spec):
            v = decide("exd.create_builtin", (spec,), _getframe(1))
            if v:
                raise _ImpErr(v[7:] if _sw(v, "import:") else v)
            return _orig_create_builtin(spec)

        _imp.create_dynamic = _seal_fn(_guarded_create_dynamic, "create_dynamic")
        _imp.create_builtin = _seal_fn(_guarded_create_builtin, "create_builtin")

        def start_new_thread_standalone(function, args, kwargs=None):
            inherited = owner_now()
            kw = kwargs if kwargs is not None else {}

            def _child_entry():
                tid = _get_ident()
                _dset(_thread_owners, tid, inherited)
                try:
                    return function(*args, **kw)
                finally:
                    _dpop(_thread_owners, tid, None)

            return real_start(_child_entry, ())

        _sealed_start = _seal_fn(start_new_thread_standalone, "start_new_thread")
        _thread.start_new_thread = _sealed_start
        _thread.start_new = _sealed_start
        threading._start_new_thread = _sealed_start

        watched = read_events | write_events | pair_events | process_events | internals | net_name_events \
            | connect_events | _frozenset((
                "open", "import", "compile", "sqlite3.connect", "socket.connect", "socket.bind",
                "socket.sendto", "socket.sendmsg", "socket.getnameinfo", "socket.gethostname",
                "urllib.Request", "http.client.connect", "os.symlink", "shutil.make_archive",
                "shutil.unpack_archive", "webbrowser.open", "object.__getattr__",
            ))
        _watched_prefixes = ("ctypes.", "winreg.", "_winapi.", "msvcrt.", "fcntl.", "exd.")
        _watched_first = _frozenset(("c", "w", "_", "m", "f", "e"))
        local_depth = {}

        def hook(event, args):
            # Instant O(1) zero-allocation early exit before any stack/realpath work.
            if event not in watched:
                if not event or event[0] not in _watched_first or not _sw(event, _watched_prefixes):
                    return
            elif event == "object.__getattr__":
                if _len(args) < 2 or args[1] not in _blocked_obj_attrs:
                    return
            tid = _get_ident()
            if _dget(local_depth, tid, 0):
                return
            _dset(local_depth, tid, 1)
            try:
                verdict = decide(event, args, _getframe(1))
            finally:
                _dpop(local_depth, tid, None)
            if verdict:
                if _sw(verdict, "import:"):
                    raise _ImpErr(verdict[7:])
                raise _PermErr(verdict)

        sys.addaudithook(hook)
    log("installed")
    return None

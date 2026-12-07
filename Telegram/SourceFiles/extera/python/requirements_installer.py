import hashlib
import io
import json
import os
import re
import stat
import sys
import threading
import urllib.parse
import urllib.request
import zipfile

_lock = threading.RLock()
_target = None
_failed = {}

_NAME_RE = re.compile(r"^\s*([A-Za-z0-9][A-Za-z0-9._-]*)")
_SHA256_RE = re.compile(r"^[0-9a-fA-F]{64}$")
_ALLOWED_HOSTS = frozenset({"files.pythonhosted.org", "pypi.org"})
_MAX_METADATA_BYTES = 8 * 1024 * 1024
_MAX_WHEEL_BYTES = 64 * 1024 * 1024
_MAX_EXTRACTED_BYTES = 128 * 1024 * 1024
_MAX_WHEEL_MEMBERS = 4096
_READ_CHUNK = 65536
_NATIVE_EXTS = (".so", ".pyd", ".dll", ".dylib", ".exe", ".bat", ".cmd", ".ps1", ".sh")


def _validate_pypi_url(raw_url: str) -> str:
    parsed = urllib.parse.urlparse(raw_url or "")
    host = (parsed.hostname or "").lower()
    if parsed.scheme != "https" or host not in _ALLOWED_HOSTS:
        raise RuntimeError(f"disallowed PyPI URL: {raw_url}")
    if parsed.username is not None or parsed.password is not None:
        raise RuntimeError(f"disallowed credentials in URL: {raw_url}")
    return raw_url


class _SafeRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        resolved = urllib.parse.urljoin(req.full_url, newurl)
        _validate_pypi_url(resolved)
        return super().redirect_request(req, fp, code, msg, headers, resolved)


_opener = urllib.request.build_opener(_SafeRedirectHandler())


def _fetch_bounded(url: str, timeout: int, max_bytes: int) -> bytes:
    _validate_pypi_url(url)
    request = urllib.request.Request(url, headers={"User-Agent": "MoltenGram-Desktop"})
    with _opener.open(request, timeout=timeout) as response:
        final_url = getattr(response, "geturl", lambda: url)()
        _validate_pypi_url(final_url)
        content_len = response.headers.get("Content-Length")
        if content_len:
            try:
                if int(content_len) > max_bytes:
                    raise RuntimeError(f"response exceeds limit ({max_bytes} bytes)")
            except ValueError:
                pass
        buf = bytearray()
        while True:
            chunk = response.read(_READ_CHUNK)
            if not chunk:
                break
            buf.extend(chunk)
            if len(buf) > max_bytes:
                raise RuntimeError(f"response exceeds limit ({max_bytes} bytes)")
        return bytes(buf)


def _is_native_or_so(name_lower: str) -> bool:
    base = name_lower.rsplit("/", 1)[-1]
    return base.endswith(_NATIVE_EXTS) or ".so." in base


def _safe_extract_wheel(data: bytes, target_dir: str, allow_native: bool):
    real_target = os.path.realpath(target_dir)
    os.makedirs(real_target, exist_ok=True)
    total_extracted = 0
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        infos = archive.infolist()
        if len(infos) > _MAX_WHEEL_MEMBERS:
            raise RuntimeError("wheel contains too many files")
        for info in infos:
            mode = (info.external_attr >> 16) & 0o170000
            if stat.S_ISLNK(mode):
                raise RuntimeError(f"wheel contains symlink: {info.filename}")
            raw_name = info.filename
            if "\x00" in raw_name:
                raise RuntimeError("wheel member contains NUL byte")
            norm_name = raw_name.replace("\\", "/")
            if norm_name.startswith("/") or ":" in norm_name:
                raise RuntimeError(f"unsafe wheel path: {raw_name}")
            parts = [p for p in norm_name.split("/") if p and p != "."]
            if any(p == ".." for p in parts):
                raise RuntimeError(f"unsafe wheel traversal path: {raw_name}")
            if not parts:
                continue
            lower_name = "/".join(parts).lower()
            if lower_name.endswith(".pth"):
                raise RuntimeError(f"blocked .pth startup file in wheel: {raw_name}")
            dest = os.path.realpath(os.path.join(real_target, *parts))
            try:
                if os.path.commonpath([real_target, dest]) != real_target:
                    raise RuntimeError(f"wheel path escapes target: {raw_name}")
            except ValueError:
                raise RuntimeError(f"wheel path escapes target: {raw_name}")
            if norm_name.endswith("/") or info.is_dir():
                os.makedirs(dest, exist_ok=True)
                continue
            if dest == real_target:
                continue
            if not allow_native and _is_native_or_so(lower_name):
                raise RuntimeError(f"blocked native binary in pure-python wheel: {raw_name}")
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with archive.open(info, "r") as src, open(dest, "wb") as out:
                while True:
                    chunk = src.read(_READ_CHUNK)
                    if not chunk:
                        break
                    total_extracted += len(chunk)
                    if total_extracted > _MAX_EXTRACTED_BYTES:
                        out.close()
                        try:
                            os.unlink(dest)
                        except OSError:
                            pass
                        raise RuntimeError("wheel exceeds extracted size limit")
                    out.write(chunk)

_NATIVE_ALLOWED = {
    "numpy", "pillow", "lxml", "pyyaml", "charset-normalizer", "regex", "orjson", "ujson", "msgpack",
    "cryptography", "aiohttp", "multidict", "yarl", "frozenlist", "propcache", "brotli", "zstandard",
    "websockets", "markupsafe", "pydantic-core", "rapidfuzz", "levenshtein", "google-crc32c", "ruamel-yaml-clib",
    "simplejson", "xxhash", "mmh3", "bcrypt", "argon2-cffi-bindings", "pynacl", "tiktoken", "jiter", "rpds-py",
    "wrapt", "greenlet", "cython", "pycryptodome", "pycryptodomex", "uvloop", "httptools", "lz4", "tokenizers",
}


def configure(target: str):
    global _target
    _target = target
    os.makedirs(target, exist_ok=True)
    if target not in sys.path:
        sys.path.append(target)


def _normalize(name: str) -> str:
    return re.sub(r"[-_.]+", "-", name).lower()


def _installed(name: str) -> bool:
    try:
        from importlib import metadata
        metadata.distribution(name)
        return True
    except Exception:
        pass
    norm = _normalize(name).replace("-", "_")
    if _target and os.path.isdir(_target):
        for entry in os.listdir(_target):
            if entry.lower().endswith(".dist-info"):
                if _normalize(entry.rsplit("-", 1)[0]).replace("-", "_") == norm:
                    return True
    return False


def _wheel_score(filename: str) -> int:
    name = filename.lower()
    if not name.endswith(".whl"):
        return -1
    tags = name[:-4].split("-")[-3:]
    python, abi, platform = tags if len(tags) == 3 else ("", "", "")
    if platform == "any" and abi == "none":
        return 3 if "py3" in python else 1
    py_tag = f"cp{sys.version_info.major}{sys.version_info.minor}"
    compatible = py_tag in python or abi == "abi3"
    if not compatible:
        return -1
    import platform as _platform
    machine = _platform.machine().lower()
    if machine in ("amd64", "x64"):
        machine = "x86_64"
    if machine == "aarch64":
        machine = "arm64"
    if sys.platform == "win32" and "win_amd64" in platform:
        return 4
    if sys.platform.startswith("linux") and "manylinux" in platform \
            and (machine in platform or (machine == "arm64" and "aarch64" in platform)):
        return 4
    if sys.platform == "darwin" and "macosx" in platform \
            and (machine in platform or "universal2" in platform):
        return 4
    return -1


def _marker_ok(marker: str) -> bool:
    if not marker:
        return True
    if "extra" in marker:
        return False
    try:
        from packaging.markers import Marker
        return Marker(marker).evaluate()
    except Exception:
        return True


def _install_one(spec: str, depth: int = 0):
    match = _NAME_RE.match(spec or "")
    if not match:
        return
    name = match.group(1)
    if _installed(name) or depth > 6:
        return
    if name in _failed:
        raise RuntimeError(_failed[name])
    url = f"https://pypi.org/pypi/{urllib.parse.quote(name, safe='')}/json"
    info = json.loads(_fetch_bounded(url, timeout=20, max_bytes=_MAX_METADATA_BYTES).decode("utf-8"))
    files = sorted(
        info.get("urls") or [],
        key=lambda f: _wheel_score(f.get("filename", "")),
        reverse=True)
    files = [f for f in files if _wheel_score(f.get("filename", "")) >= 0]
    if not files:
        _failed[name] = f"no compatible wheel for {name}"
        raise RuntimeError(_failed[name])
    wheel = files[0]
    score = _wheel_score(wheel.get("filename", ""))
    allow_native = (score == 4 and _normalize(name) in _NATIVE_ALLOWED)
    if score == 4 and not allow_native:
        _failed[name] = f"{name} contains native code and is not allowed for plugins"
        raise RuntimeError(_failed[name])
    expected_sha = ((wheel.get("digests") or {}).get("sha256") or "").strip()
    if not _SHA256_RE.match(expected_sha):
        _failed[name] = f"{name} wheel is missing valid sha256 digest"
        raise RuntimeError(_failed[name])
    wheel_url = wheel.get("url") or ""
    data = _fetch_bounded(wheel_url, timeout=60, max_bytes=_MAX_WHEEL_BYTES)
    actual_sha = hashlib.sha256(data).hexdigest()
    if actual_sha.lower() != expected_sha.lower():
        _failed[name] = f"{name} wheel sha256 digest mismatch"
        raise RuntimeError(_failed[name])
    _safe_extract_wheel(data, _target, allow_native=allow_native)
    for requirement in info.get("info", {}).get("requires_dist") or []:
        spec_part, _, marker = requirement.partition(";")
        if _marker_ok(marker.strip()):
            _install_one(spec_part, depth + 1)


def missing(requirements) -> list:
    if not _target or not requirements:
        return []
    result = []
    for spec in requirements:
        match = _NAME_RE.match(str(spec or ""))
        if match and not _installed(match.group(1)) and match.group(1) not in _failed:
            result.append(str(spec))
    return result


def ensure(requirements) -> list:
    if not _target or not requirements:
        return []
    errors = []
    with _lock:
        for spec in requirements:
            try:
                _install_one(str(spec))
            except Exception as e:
                errors.append(f"{spec}: {e}")
    import importlib
    importlib.invalidate_caches()
    return errors

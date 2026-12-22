import hashlib
import hmac
import io
import json
import os
import platform as _platform
import re
import sys
import threading
import urllib.request
import zipfile
from typing import Dict, Iterable, List, Optional, Set, Tuple

_lock = threading.RLock()
_target: Optional[str] = None
_failed: Dict[str, str] = {}

_MAX_WHEEL_BYTES = 250 * 1024 * 1024
_MAX_METADATA_BYTES = 16 * 1024 * 1024
_MAX_EXTRACTED_BYTES = 512 * 1024 * 1024
_STREAM_CHUNK_BYTES = 64 * 1024
_MAX_DEPTH = 6
_MANIFEST_NAME = "manifest.json"
_FILES_MANIFEST_NAME = ".files_manifest.json"
_DEFAULT_PLUGIN_ID = "__global__"

_NAME_RE = re.compile(r"^\s*([A-Za-z0-9][A-Za-z0-9._-]*)")
_SHA256_RE = re.compile(r"^[0-9a-fA-F]{64}$")
_CP_TAG_RE = re.compile(r"^cp(\d)(\d+)$")
_CONSTRAINT_RE = re.compile(r"^\s*(===|==|~=|!=|<=|>=|<|>)\s*(.+?)\s*$")
_PEP440_RE = re.compile(
    r"^\s*v?"
    r"(?:(?P<epoch>[0-9]+)!)?"
    r"(?P<release>[0-9]+(?:\.[0-9]+)*)"
    r"(?P<pre>[-_.]?(?P<pre_l>alpha|a|beta|b|preview|pre|c|rc)[-_.]?(?P<pre_n>[0-9]+)?)?"
    r"(?P<post>(?:-(?P<post_n1>[0-9]+))|(?:[-_.]?(?P<post_l>post|rev|r)[-_.]?(?P<post_n2>[0-9]+)?))?"
    r"(?P<dev>[-_.]?(?P<dev_l>dev)[-_.]?(?P<dev_n>[0-9]+)?)?"
    r"(?:\+(?P<local>[a-z0-9]+(?:[-_.][a-z0-9]+)*))?"
    r"\s*$",
    re.IGNORECASE,
)

_NATIVE_ALLOWED = {
    "numpy", "pillow", "lxml", "pyyaml", "charset-normalizer", "regex", "orjson", "ujson", "msgpack",
    "cryptography", "aiohttp", "multidict", "yarl", "frozenlist", "propcache", "brotli", "zstandard",
    "websockets", "markupsafe", "pydantic-core", "rapidfuzz", "levenshtein", "google-crc32c", "ruamel-yaml-clib",
    "simplejson", "xxhash", "mmh3", "bcrypt", "argon2-cffi-bindings", "pynacl", "tiktoken", "jiter", "rpds-py",
    "wrapt", "greenlet", "cython", "pycryptodome", "pycryptodomex", "uvloop", "httptools", "lz4", "tokenizers",
}

_PRE_ORDER = {
    "a": 0, "alpha": 0,
    "b": 1, "beta": 1,
    "c": 2, "pre": 2, "preview": 2, "rc": 2,
}


class _Version:
    """Minimal pure-stdlib PEP 440 version parser and comparator."""

    def __init__(self, raw: str):
        text = str(raw or "").strip()
        match = _PEP440_RE.match(text)
        if not match:
            raise ValueError(f"invalid PEP 440 version: {raw!r}")
        self.raw = text
        self.epoch = int(match.group("epoch") or 0)
        self.release = tuple(int(p) for p in match.group("release").split("."))
        pre_l = match.group("pre_l")
        if pre_l:
            self.pre: Optional[Tuple[int, int]] = (
                _PRE_ORDER[pre_l.lower()],
                int(match.group("pre_n") or 0),
            )
        else:
            self.pre = None
        post_n1 = match.group("post_n1")
        post_l = match.group("post_l")
        if post_n1 is not None:
            self.post: Optional[int] = int(post_n1)
        elif post_l is not None:
            self.post = int(match.group("post_n2") or 0)
        else:
            self.post = None
        dev_l = match.group("dev_l")
        self.dev: Optional[int] = int(match.group("dev_n") or 0) if dev_l else None
        local = match.group("local")
        self.local: Optional[Tuple[Tuple[int, object], ...]] = (
            tuple((0, int(p)) if p.isdigit() else (1, p.lower()) for p in re.split(r"[-_.]", local))
            if local else None
        )

    @property
    def is_prerelease(self) -> bool:
        return self.pre is not None or self.dev is not None

    def _trimmed_release(self) -> Tuple[int, ...]:
        rel = list(self.release)
        while len(rel) > 1 and rel[-1] == 0:
            rel.pop()
        return tuple(rel)

    def _cmp_key(self):
        # Ordering per PEP 440:
        # dev-only < pre+dev < pre < final < post+dev < post
        rel = self._trimmed_release()
        if self.pre is None and self.post is None and self.dev is not None:
            pre_key = (-1, -1)
            post_key = (-1, -1)
            dev_key = (0, self.dev)
        elif self.pre is not None:
            pre_key = (0, self.pre[0], self.pre[1])
            post_key = (-1, -1)
            dev_key = (0, self.dev) if self.dev is not None else (1, 0)
        elif self.post is not None:
            pre_key = (1, 0)
            post_key = (1, self.post)
            dev_key = (0, self.dev) if self.dev is not None else (1, 0)
        else:
            pre_key = (1, 0)
            post_key = (0, 0)
            dev_key = (1, 0)
        local_key = (1, self.local) if self.local is not None else (0, ())
        return (self.epoch, rel, pre_key, post_key, dev_key, local_key)

    def __eq__(self, other: object) -> bool:
        return isinstance(other, _Version) and self._cmp_key() == other._cmp_key()

    def __lt__(self, other: "_Version") -> bool:
        return self._cmp_key() < other._cmp_key()

    def __le__(self, other: "_Version") -> bool:
        return self._cmp_key() <= other._cmp_key()

    def __gt__(self, other: "_Version") -> bool:
        return self._cmp_key() > other._cmp_key()

    def __ge__(self, other: "_Version") -> bool:
        return self._cmp_key() >= other._cmp_key()

    def __repr__(self) -> str:
        return f"_Version({self.raw!r})"


def _parse_version(raw: str) -> Optional[_Version]:
    try:
        return _Version(raw)
    except ValueError:
        return None


def _split_specifier(spec: str) -> Tuple[str, str]:
    text = (spec or "").strip()
    match = _NAME_RE.match(text)
    if not match:
        return "", ""
    name = match.group(1)
    rest = text[match.end():].strip()
    # Strip extras bracket like pkg[extra1,extra2]>=1.0
    if rest.startswith("["):
        end = rest.find("]")
        if end >= 0:
            rest = rest[end + 1:].strip()
    # Strip surrounding parentheses if present, e.g. pkg (>=1.0,<2.0)
    if rest.startswith("(") and rest.endswith(")"):
        rest = rest[1:-1].strip()
    return name, rest


def _parse_constraints(constraint_str: str) -> List[Tuple[str, str]]:
    clauses: List[Tuple[str, str]] = []
    if not constraint_str:
        return clauses
    for part in constraint_str.split(","):
        item = part.strip()
        if not item:
            continue
        match = _CONSTRAINT_RE.match(item)
        if not match:
            continue
        clauses.append((match.group(1), match.group(2).strip()))
    return clauses


def _prefix_match(version: _Version, prefix_raw: str) -> bool:
    if "!" in prefix_raw:
        ep_s, rest = prefix_raw.split("!", 1)
        try:
            ep = int(ep_s)
        except ValueError:
            return False
    else:
        ep, rest = 0, prefix_raw
    if version.epoch != ep:
        return False
    parts = [p for p in rest.split(".") if p]
    if not parts:
        return False
    try:
        nums = tuple(int(p) for p in parts)
    except ValueError:
        return False
    padded = version.release + (0,) * max(0, len(nums) - len(version.release))
    return padded[:len(nums)] == nums


def _version_satisfies(version: _Version, clauses: List[Tuple[str, str]]) -> bool:
    for op, rhs in clauses:
        if op == "===":
            if version.raw.strip() != rhs:
                return False
            continue
        if op in ("==", "!=") and rhs.endswith(".*"):
            matched = _prefix_match(version, rhs[:-2])
            if op == "==" and not matched:
                return False
            if op == "!=" and matched:
                return False
            continue
        target = _parse_version(rhs)
        if target is None:
            return False
        if op == "==":
            if version != target:
                return False
        elif op == "!=":
            if version == target:
                return False
        elif op == ">=":
            if version < target:
                return False
        elif op == "<=":
            if version > target:
                return False
        elif op == ">":
            if version <= target:
                return False
        elif op == "<":
            if version >= target:
                return False
        elif op == "~=":
            if len(target.release) < 2:
                return False
            if version < target:
                return False
            upper_parts = list(target.release[:-1])
            upper_parts[-1] += 1
            upper_raw = (f"{target.epoch}!" if target.epoch else "") + ".".join(str(x) for x in upper_parts)
            upper = _Version(upper_raw)
            if version >= upper:
                return False
    return True


def _constraints_allow_prerelease(clauses: List[Tuple[str, str]]) -> bool:
    for op, rhs in clauses:
        if op in ("===", "!="):
            continue
        if rhs.endswith(".*"):
            continue
        target = _parse_version(rhs)
        if target is not None and target.is_prerelease:
            return True
    return False


def configure(target: str):
    global _target
    _target = os.path.realpath(target)
    os.makedirs(_target, exist_ok=True)
    if _target not in sys.path:
        sys.path.append(_target)


def _normalize(name: str) -> str:
    return re.sub(r"[-_.]+", "-", name).lower()


def _manifest_path() -> str:
    return os.path.join(_target or "", _MANIFEST_NAME)


def _files_manifest_path() -> str:
    return os.path.join(_target or "", _FILES_MANIFEST_NAME)


def _read_json_file(path: str) -> dict:
    try:
        with open(path, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def _write_json_atomic(path: str, data: dict):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp_path = f"{path}.tmp.{os.getpid()}.{threading.get_ident()}"
    with open(tmp_path, "w", encoding="utf-8") as handle:
        json.dump(data, handle, indent=2, sort_keys=True)
    os.replace(tmp_path, path)


def _load_manifest() -> Dict[str, Dict[str, str]]:
    raw = _read_json_file(_manifest_path())
    result: Dict[str, Dict[str, str]] = {}
    for plugin_id, pkgs in raw.items():
        if isinstance(plugin_id, str) and isinstance(pkgs, dict):
            result[plugin_id] = {
                _normalize(str(k)): str(v)
                for k, v in pkgs.items()
                if isinstance(k, str) and isinstance(v, str)
            }
    return result


def _save_manifest(manifest: Dict[str, Dict[str, str]]):
    _write_json_atomic(_manifest_path(), manifest)


def _load_files_manifest() -> Dict[str, List[str]]:
    raw = _read_json_file(_files_manifest_path())
    result: Dict[str, List[str]] = {}
    for pkg, files in raw.items():
        if isinstance(pkg, str) and isinstance(files, list):
            result[_normalize(pkg)] = [str(f) for f in files if isinstance(f, str)]
    return result


def _save_files_manifest(files_manifest: Dict[str, List[str]]):
    _write_json_atomic(_files_manifest_path(), files_manifest)


def _record_plugin_package(plugin_id: str, norm_name: str, version: str):
    if not _target or not plugin_id:
        return
    manifest = _load_manifest()
    plugin_map = manifest.setdefault(plugin_id, {})
    plugin_map[norm_name] = version
    _save_manifest(manifest)


def _installed_version(name: str) -> Optional[str]:
    norm = _normalize(name).replace("-", "_")
    if _target and os.path.isdir(_target):
        for entry in os.listdir(_target):
            if entry.lower().endswith(".dist-info"):
                stem = entry[:-len(".dist-info")]
                if "-" in stem:
                    dist_name, dist_ver = stem.rsplit("-", 1)
                    if _normalize(dist_name).replace("-", "_") == norm:
                        return dist_ver
    try:
        from importlib import metadata
        return metadata.version(name)
    except Exception:
        pass
    return None


def _installed(name: str, constraint_str: str = "") -> bool:
    version_str = _installed_version(name)
    if version_str is None:
        return False
    clauses = _parse_constraints(constraint_str)
    if not clauses:
        return True
    parsed = _parse_version(version_str)
    if parsed is None:
        return False
    return _version_satisfies(parsed, clauses)


def _abi3_compatible(py_tags: List[str]) -> bool:
    major = sys.version_info.major
    minor = sys.version_info.minor
    py_generic = f"py{major}"
    cp_generic = f"cp{major}"
    for tag in py_tags:
        if tag in (py_generic, cp_generic):
            return True
        match = _CP_TAG_RE.match(tag)
        if match:
            tag_major = int(match.group(1))
            tag_minor = int(match.group(2))
            if tag_major == major and tag_minor <= minor:
                return True
    return False


def _wheel_score(filename: str) -> int:
    name = filename.lower()
    if not name.endswith(".whl"):
        return -1
    parts = name[:-4].split("-")
    if len(parts) < 5:
        return -1
    python_tag, abi_tag, platform_tag = parts[-3], parts[-2], parts[-1]
    py_tags = python_tag.split(".")
    abi_tags = abi_tag.split(".")
    plat_tags = platform_tag.split(".")

    if "any" in plat_tags and "none" in abi_tags:
        if f"py{sys.version_info.major}" in py_tags:
            return 3
        return -1

    cp_tag = f"cp{sys.version_info.major}{sys.version_info.minor}"
    exact_cp = cp_tag in py_tags and (cp_tag in abi_tags or "none" in abi_tags)
    abi3_ok = "abi3" in abi_tags and _abi3_compatible(py_tags)
    if not (exact_cp or abi3_ok):
        return -1

    machine = _platform.machine().lower()
    if machine in ("amd64", "x64"):
        machine = "x86_64"
    if machine == "aarch64":
        machine = "arm64"

    for plat in plat_tags:
        if sys.platform == "win32":
            if machine == "arm64" and "win_arm64" in plat:
                return 4
            if machine == "x86_64" and "win_amd64" in plat:
                return 4
        elif sys.platform.startswith("linux"):
            if ("manylinux" in plat or "musllinux" in plat) and (
                machine in plat or (machine == "arm64" and "aarch64" in plat)
            ):
                return 4
        elif sys.platform == "darwin":
            if "macosx" in plat and (machine in plat or "universal2" in plat):
                return 4
    return -1


def _has_valid_sha256(file_info: dict) -> bool:
    digests = file_info.get("digests")
    if not isinstance(digests, dict):
        return False
    digest = digests.get("sha256")
    return isinstance(digest, str) and bool(_SHA256_RE.match(digest))


def _pick_wheel(files: List[dict]) -> Optional[dict]:
    candidates = []
    for entry in files:
        if not isinstance(entry, dict):
            continue
        if entry.get("yanked"):
            continue
        filename = str(entry.get("filename") or "")
        packagetype = str(entry.get("packagetype") or "")
        if packagetype and packagetype != "bdist_wheel":
            continue
        score = _wheel_score(filename)
        if score >= 0:
            candidates.append((score, entry))
    if not candidates:
        return None
    candidates.sort(key=lambda pair: pair[0], reverse=True)
    return candidates[0][1]


def _select_release(info: dict, clauses: List[Tuple[str, str]]) -> Tuple[Optional[str], Optional[dict]]:
    releases = info.get("releases")
    if not isinstance(releases, dict):
        # Fallback if a mock/response only provides top-level urls
        version = str(info.get("info", {}).get("version") or "")
        parsed = _parse_version(version) if version else None
        if parsed is None:
            return None, None
        if clauses and not _version_satisfies(parsed, clauses):
            return None, None
        wheel = _pick_wheel(info.get("urls") or [])
        if wheel is None:
            return None, None
        return version, wheel

    allow_pre = _constraints_allow_prerelease(clauses)
    candidates: List[Tuple[_Version, str, List[dict]]] = []
    pre_candidates: List[Tuple[_Version, str, List[dict]]] = []

    for ver_str, files in releases.items():
        if not isinstance(files, list) or not files:
            continue
        # Skip releases where all files are yanked
        non_yanked = [f for f in files if isinstance(f, dict) and not f.get("yanked")]
        if not non_yanked:
            continue
        parsed = _parse_version(ver_str)
        if parsed is None:
            continue
        if clauses and not _version_satisfies(parsed, clauses):
            continue
        if parsed.is_prerelease and not allow_pre:
            pre_candidates.append((parsed, ver_str, non_yanked))
        else:
            candidates.append((parsed, ver_str, non_yanked))

    candidates.sort(key=lambda item: item[0], reverse=True)
    for _, ver_str, files in candidates:
        wheel = _pick_wheel(files)
        if wheel is not None:
            return ver_str, wheel

    if not allow_pre:
        pre_candidates.sort(key=lambda item: item[0], reverse=True)
        for _, ver_str, files in pre_candidates:
            wheel = _pick_wheel(files)
            if wheel is not None:
                return ver_str, wheel

    return None, None


def _fetch_json(url: str, timeout: int = 20) -> dict:
    request = urllib.request.Request(url, headers={"User-Agent": "MoltenGram"})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        total = 0
        chunks = []
        while True:
            chunk = response.read(_STREAM_CHUNK_BYTES)
            if not chunk:
                break
            total += len(chunk)
            if total > _MAX_METADATA_BYTES:
                raise RuntimeError("PyPI metadata exceeds size limit")
            chunks.append(chunk)
    return json.loads(b"".join(chunks).decode("utf-8"))


def _download_verified(url: str, expected_sha256: str, timeout: int = 60) -> bytes:
    if not isinstance(expected_sha256, str) or not _SHA256_RE.match(expected_sha256):
        raise RuntimeError("wheel is missing a valid SHA-256 digest in PyPI metadata")
    request = urllib.request.Request(url, headers={"User-Agent": "MoltenGram"})
    hasher = hashlib.sha256()
    chunks = []
    total = 0
    with urllib.request.urlopen(request, timeout=timeout) as response:
        while True:
            chunk = response.read(_STREAM_CHUNK_BYTES)
            if not chunk:
                break
            total += len(chunk)
            if total > _MAX_WHEEL_BYTES:
                raise RuntimeError(
                    f"wheel exceeds maximum allowed size ({_MAX_WHEEL_BYTES} bytes)"
                )
            hasher.update(chunk)
            chunks.append(chunk)
    actual = hasher.hexdigest()
    if not hmac.compare_digest(actual.lower(), expected_sha256.lower()):
        raise RuntimeError(
            f"SHA-256 mismatch for wheel (expected {expected_sha256.lower()}, got {actual.lower()})"
        )
    return b"".join(chunks)


def _is_symlink_info(info: zipfile.ZipInfo) -> bool:
    mode = (info.external_attr >> 16) & 0o170000
    return mode == 0o120000


def _safe_extract_wheel(data: bytes, target_dir: str) -> List[str]:
    target_root = os.path.realpath(target_dir)
    os.makedirs(target_root, exist_ok=True)
    extracted_files: List[str] = []
    total_extracted = 0

    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for info in archive.infolist():
            if _is_symlink_info(info):
                raise RuntimeError(f"refusing to extract symlink entry: {info.filename!r}")
            member = info.filename.replace("\\", "/")
            if not member or member.startswith("/") or "\x00" in member:
                raise RuntimeError(f"refusing unsafe archive entry: {info.filename!r}")
            if re.match(r"^[A-Za-z]:", member):
                raise RuntimeError(f"refusing drive-qualified archive entry: {info.filename!r}")
            parts = member.split("/")
            if ".." in parts:
                raise RuntimeError(f"refusing path-traversal archive entry: {info.filename!r}")

            dest = os.path.realpath(os.path.join(target_root, *parts))
            if dest != target_root and not dest.startswith(target_root + os.sep):
                raise RuntimeError(f"zip slip blocked for entry: {info.filename!r}")

            if info.is_dir():
                os.makedirs(dest, exist_ok=True)
                continue

            if dest == target_root:
                continue

            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with archive.open(info, "r") as src, open(dest, "wb") as dst:
                while True:
                    chunk = src.read(_STREAM_CHUNK_BYTES)
                    if not chunk:
                        break
                    total_extracted += len(chunk)
                    if total_extracted > _MAX_EXTRACTED_BYTES:
                        raise RuntimeError(
                            f"extracted wheel exceeds maximum allowed size ({_MAX_EXTRACTED_BYTES} bytes)"
                        )
                    dst.write(chunk)
            rel_path = os.path.relpath(dest, target_root)
            extracted_files.append(rel_path)

    return extracted_files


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


def _install_one(spec: str, plugin_id: str, depth: int = 0, visited: Optional[Set[str]] = None):
    name, constraint_str = _split_specifier(spec)
    if not name or depth > _MAX_DEPTH:
        return
    norm_name = _normalize(name)
    if visited is None:
        visited = set()
    if norm_name in visited:
        return
    visited.add(norm_name)

    if _installed(name, constraint_str):
        installed_ver = _installed_version(name)
        if installed_ver and _target:
            # Record in refcount manifest only if the package actually lives inside _target
            if _package_in_target(norm_name):
                _record_plugin_package(plugin_id, norm_name, installed_ver)
        return

    fail_key = f"{norm_name}:{constraint_str}"
    if fail_key in _failed:
        raise RuntimeError(_failed[fail_key])

    clauses = _parse_constraints(constraint_str)
    info = _fetch_json(f"https://pypi.org/pypi/{name}/json", timeout=20)
    version, wheel = _select_release(info, clauses)
    if not version or wheel is None:
        _failed[fail_key] = f"no compatible non-yanked wheel for {spec}"
        raise RuntimeError(_failed[fail_key])

    filename = str(wheel.get("filename") or "")
    if _wheel_score(filename) == 4 and norm_name not in _NATIVE_ALLOWED:
        _failed[fail_key] = f"{name} contains native code and is not allowed for plugins"
        raise RuntimeError(_failed[fail_key])

    if not _has_valid_sha256(wheel):
        _failed[fail_key] = f"missing or invalid SHA-256 digest for {filename}"
        raise RuntimeError(_failed[fail_key])

    expected_sha256 = wheel["digests"]["sha256"]
    data = _download_verified(wheel["url"], expected_sha256, timeout=60)
    extracted = _safe_extract_wheel(data, _target or "")

    files_manifest = _load_files_manifest()
    files_manifest[norm_name] = extracted
    _save_files_manifest(files_manifest)
    _record_plugin_package(plugin_id, norm_name, version)

    # Fetch release-specific metadata so transitive deps match the chosen version.
    requires_dist = info.get("info", {}).get("requires_dist")
    if info.get("info", {}).get("version") != version:
        try:
            ver_info = _fetch_json(f"https://pypi.org/pypi/{name}/{version}/json", timeout=20)
            requires_dist = ver_info.get("info", {}).get("requires_dist")
        except Exception:
            requires_dist = info.get("info", {}).get("requires_dist")

    for requirement in requires_dist or []:
        spec_part, _, marker = str(requirement).partition(";")
        if _marker_ok(marker.strip()):
            _install_one(spec_part, plugin_id, depth + 1, visited)


def _package_in_target(norm_name: str) -> bool:
    if not _target or not os.path.isdir(_target):
        return False
    norm_u = norm_name.replace("-", "_")
    for entry in os.listdir(_target):
        if entry.lower().endswith(".dist-info"):
            stem = entry[:-len(".dist-info")]
            if "-" in stem and _normalize(stem.rsplit("-", 1)[0]).replace("-", "_") == norm_u:
                return True
    files_manifest = _load_files_manifest()
    return norm_name in files_manifest


def _remove_package_files(norm_name: str, files_manifest: Dict[str, List[str]]):
    if not _target:
        return
    target_root = os.path.realpath(_target)
    rel_paths = files_manifest.pop(norm_name, [])
    dirs_to_prune: Set[str] = set()
    for rel in rel_paths:
        if not rel or rel.startswith("/") or ".." in rel.replace("\\", "/").split("/"):
            continue
        dest = os.path.realpath(os.path.join(target_root, rel))
        if not dest.startswith(target_root + os.sep):
            continue
        try:
            if os.path.isfile(dest) or os.path.islink(dest):
                os.unlink(dest)
                dirs_to_prune.add(os.path.dirname(dest))
        except OSError:
            pass
    for directory in sorted(dirs_to_prune, key=len, reverse=True):
        cur = directory
        while cur.startswith(target_root + os.sep):
            try:
                os.rmdir(cur)
            except OSError:
                break
            cur = os.path.dirname(cur)


def missing(requirements: Iterable) -> list:
    if not _target or not requirements:
        return []
    result = []
    for spec in requirements:
        text = str(spec or "")
        name, constraint_str = _split_specifier(text)
        if not name:
            continue
        fail_key = f"{_normalize(name)}:{constraint_str}"
        if not _installed(name, constraint_str) and fail_key not in _failed:
            result.append(text)
    return result


def ensure(requirements: Iterable, plugin_id: str = _DEFAULT_PLUGIN_ID) -> list:
    if not _target or not requirements:
        return []
    owner = str(plugin_id or _DEFAULT_PLUGIN_ID)
    errors = []
    with _lock:
        visited: Set[str] = set()
        for spec in requirements:
            try:
                _install_one(str(spec), owner, 0, visited)
            except Exception as e:
                errors.append(f"{spec}: {e}")
    import importlib
    importlib.invalidate_caches()
    return errors


def uninstall(plugin_id: str) -> list:
    if not _target or not plugin_id:
        return []
    removed: List[str] = []
    with _lock:
        manifest = _load_manifest()
        owner_pkgs = manifest.pop(str(plugin_id), None)
        if not owner_pkgs:
            return []
        still_used: Set[str] = set()
        for pkgs in manifest.values():
            still_used.update(pkgs.keys())
        files_manifest = _load_files_manifest()
        for norm_name in sorted(owner_pkgs.keys()):
            if norm_name in still_used:
                continue
            _remove_package_files(norm_name, files_manifest)
            removed.append(norm_name)
        _save_manifest(manifest)
        _save_files_manifest(files_manifest)
    import importlib
    importlib.invalidate_caches()
    return removed

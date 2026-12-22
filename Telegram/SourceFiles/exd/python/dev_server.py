"""Clean-room loopback-only developer TCP server for desktop plugin tooling.

Strictly opt-in: this module never starts a socket listener on import.
Call start(plugins_dir=..., callbacks=...) explicitly to launch it.
"""

import base64
import json
import os
import secrets
import socketserver
import threading
from typing import Any, Callable, Dict, Optional, Tuple

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 42690
TOKEN_FILENAME = ".devserver_token"
_MAX_LINE_BYTES = 16 * 1024 * 1024
_MAX_PLUGIN_FILE_BYTES = 12 * 1024 * 1024
_MAX_CONNECTIONS = 8
_CLIENT_TIMEOUT_SECONDS = 30.0
_ALLOWED_EXTENSIONS = (".py", ".plugin", ".elyx", ".eaf")
_DEBUGGER_MIN_PORT = 1024
_DEBUGGER_MAX_PORT = 65535

_state_lock = threading.RLock()
_server: Optional["_DevTCPServer"] = None
_thread: Optional[threading.Thread] = None
_active_token: Optional[str] = None
_active_plugins_dir: Optional[str] = None
_callbacks: Dict[str, Callable[..., Any]] = {}
_debugger_active = False


def _ensure_token(token_path: str) -> str:
    parent = os.path.dirname(os.path.realpath(token_path))
    os.makedirs(parent, exist_ok=True)
    token = secrets.token_hex(32)
    flags = os.O_WRONLY | os.O_CREAT | os.O_TRUNC
    fd = os.open(token_path, flags, 0o600)
    try:
        os.write(fd, (token + "\n").encode("ascii"))
    finally:
        os.close(fd)
    try:
        os.chmod(token_path, 0o600)
    except OSError:
        pass
    return token


def _validate_plugin_filename(filename: Any) -> str:
    if not isinstance(filename, str):
        raise ValueError("filename must be a string")
    name = filename.strip()
    if not name or len(name) > 180:
        raise ValueError("invalid filename length")
    if name.startswith(".") or "/" in name or "\\" in name or "\x00" in name or ":" in name:
        raise ValueError("unsafe filename")
    if ".." in name:
        raise ValueError("path traversal rejected")
    if not name.lower().endswith(_ALLOWED_EXTENSIONS):
        raise ValueError("unsupported plugin file extension")
    return name


def _resolve_plugin_path(plugins_dir: str, filename: str) -> str:
    safe_name = _validate_plugin_filename(filename)
    root = os.path.realpath(plugins_dir)
    os.makedirs(root, exist_ok=True)
    candidate = os.path.join(root, safe_name)
    if os.path.islink(candidate):
        raise ValueError("refusing symlink target")
    dest = os.path.realpath(candidate)
    if not dest.startswith(root + os.sep) or os.path.dirname(dest) != root:
        raise ValueError("path traversal rejected")
    return dest


def _read_bounded_line(sock) -> Tuple[Optional[bytes], bool]:
    """Read one LF-terminated line up to _MAX_LINE_BYTES.

    Returns (line_bytes, too_large). Returns (None, False) on clean EOF.
    """
    buf = bytearray()
    while True:
        chunk = sock.recv(65536)
        if not chunk:
            if not buf:
                return None, False
            return bytes(buf), False
        nl = chunk.find(b"\n")
        if nl >= 0:
            buf.extend(chunk[:nl])
            if len(buf) > _MAX_LINE_BYTES:
                return None, True
            return bytes(buf), False
        buf.extend(chunk)
        if len(buf) > _MAX_LINE_BYTES:
            return None, True


def _send_json(sock, payload: Dict[str, Any]):
    encoded = (json.dumps(payload, ensure_ascii=False) + "\n").encode("utf-8")
    sock.sendall(encoded)


def _handle_command(req: Dict[str, Any]) -> Dict[str, Any]:
    global _debugger_active
    command = req.get("command")
    if not isinstance(command, str) or not command:
        return {"ok": False, "error": "missing command"}

    token = req.get("token")
    with _state_lock:
        expected = _active_token
        plugins_dir = _active_plugins_dir
        callbacks = dict(_callbacks)

    if not expected or not isinstance(token, str) or not secrets.compare_digest(token, expected):
        return {"ok": False, "error": "unauthorized"}

    if command == "ping":
        return {"ok": True, "command": "ping", "version": "1.0"}

    if command == "get_plugins":
        cb = callbacks.get("get_plugins")
        if cb is None:
            return {"ok": False, "error": "get_plugins callback unavailable"}
        return {"ok": True, "plugins": cb()}

    if command in ("enable_plugin", "disable_plugin", "reload_plugin"):
        plugin_id = req.get("id")
        if not isinstance(plugin_id, str) or not plugin_id.strip():
            return {"ok": False, "error": "missing plugin id"}
        cb = callbacks.get(command)
        if cb is None:
            return {"ok": False, "error": f"{command} callback unavailable"}
        result = cb(plugin_id.strip())
        return {"ok": True, "command": command, "id": plugin_id.strip(), "result": result}

    if command == "write_plugin":
        if not plugins_dir:
            return {"ok": False, "error": "plugins_dir not configured"}
        try:
            dest = _resolve_plugin_path(plugins_dir, req.get("filename"))
        except ValueError as exc:
            return {"ok": False, "error": str(exc)}
        content_b64 = req.get("content_b64")
        content_str = req.get("content")
        if content_b64 is not None:
            if not isinstance(content_b64, str):
                return {"ok": False, "error": "content_b64 must be a string"}
            if len(content_b64) > (_MAX_PLUGIN_FILE_BYTES * 4) // 3 + 4:
                return {"ok": False, "error": "plugin file exceeds size limit"}
            try:
                raw = base64.b64decode(content_b64.encode("ascii"), validate=True)
            except Exception:
                return {"ok": False, "error": "invalid base64 content"}
        elif isinstance(content_str, str):
            raw = content_str.encode("utf-8")
        else:
            return {"ok": False, "error": "missing content or content_b64"}
        if len(raw) > _MAX_PLUGIN_FILE_BYTES:
            return {"ok": False, "error": "plugin file exceeds size limit"}
        tmp_path = f"{dest}.tmp.{os.getpid()}.{threading.get_ident()}"
        try:
            fd = os.open(tmp_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            try:
                os.write(fd, raw)
            finally:
                os.close(fd)
            os.replace(tmp_path, dest)
        except OSError as exc:
            try:
                if os.path.exists(tmp_path):
                    os.unlink(tmp_path)
            except OSError:
                pass
            return {"ok": False, "error": f"write failed: {exc}"}
        cb = callbacks.get("write_plugin")
        cb_result = cb(dest, req) if cb is not None else None
        return {
            "ok": True,
            "command": "write_plugin",
            "filename": os.path.basename(dest),
            "bytes": len(raw),
            "result": cb_result,
        }

    if command == "remove_plugin":
        if not plugins_dir:
            return {"ok": False, "error": "plugins_dir not configured"}
        filename = req.get("filename")
        if filename is not None:
            try:
                dest = _resolve_plugin_path(plugins_dir, filename)
            except ValueError as exc:
                return {"ok": False, "error": str(exc)}
            removed = False
            if os.path.isfile(dest) and not os.path.islink(dest):
                os.unlink(dest)
                removed = True
            cb = callbacks.get("remove_plugin")
            cb_result = cb(dest, req) if cb is not None else None
            return {
                "ok": True,
                "command": "remove_plugin",
                "filename": os.path.basename(dest),
                "removed": removed,
                "result": cb_result,
            }
        plugin_id = req.get("id")
        if not isinstance(plugin_id, str) or not plugin_id.strip():
            return {"ok": False, "error": "missing filename or plugin id"}
        cb = callbacks.get("remove_plugin")
        if cb is None:
            return {"ok": False, "error": "remove_plugin callback unavailable"}
        return {
            "ok": True,
            "command": "remove_plugin",
            "id": plugin_id.strip(),
            "result": cb(plugin_id.strip(), req),
        }

    if command == "start_debugger":
        host = req.get("host", DEFAULT_HOST)
        port = req.get("port", 5678)
        if host != DEFAULT_HOST:
            return {"ok": False, "error": "debugger host must be 127.0.0.1"}
        if isinstance(port, bool) or not isinstance(port, int) \
                or not (_DEBUGGER_MIN_PORT <= port <= _DEBUGGER_MAX_PORT):
            return {"ok": False, "error": "debugger port must be an integer in 1024-65535"}
        cb = callbacks.get("start_debugger")
        if cb is not None:
            result = cb(host, port)
            with _state_lock:
                _debugger_active = bool(result) if isinstance(result, bool) else True
            return {"ok": True, "command": "start_debugger", "host": host, "port": port, "result": result}
        try:
            import debugpy  # type: ignore
            listen = getattr(debugpy, "listen", None)
            if not callable(listen):
                return {"ok": False, "error": "debugpy backend unavailable"}
            listen((host, port))
            with _state_lock:
                _debugger_active = True
            return {"ok": True, "command": "start_debugger", "host": host, "port": port}
        except Exception as exc:
            return {"ok": False, "error": f"debugger unavailable: {exc}"}

    if command == "stop_debugger":
        cb = callbacks.get("stop_debugger")
        with _state_lock:
            was_active = _debugger_active
            _debugger_active = False
        if cb is not None:
            result = cb()
            return {"ok": True, "command": "stop_debugger", "stopped": True, "result": result}
        return {"ok": True, "command": "stop_debugger", "stopped": was_active}

    return {"ok": False, "error": f"unknown command: {command}"}


class _DevRequestHandler(socketserver.BaseRequestHandler):
    def handle(self):
        srv: "_DevTCPServer" = self.server  # type: ignore[assignment]
        if not srv.conn_semaphore.acquire(blocking=False):
            try:
                _send_json(self.request, {"ok": False, "error": "too many connections"})
            except OSError:
                pass
            return
        try:
            self.request.settimeout(_CLIENT_TIMEOUT_SECONDS)
            line, too_large = _read_bounded_line(self.request)
            if too_large:
                _send_json(self.request, {"ok": False, "error": "request line exceeds 16 MB limit"})
                return
            if not line:
                return
            try:
                req = json.loads(line.decode("utf-8"))
            except (UnicodeDecodeError, ValueError):
                _send_json(self.request, {"ok": False, "error": "invalid JSON"})
                return
            if not isinstance(req, dict):
                _send_json(self.request, {"ok": False, "error": "request must be a JSON object"})
                return
            try:
                response = _handle_command(req)
            except Exception as exc:
                response = {"ok": False, "error": f"internal error: {exc}"}
            _send_json(self.request, response)
        except OSError:
            pass
        finally:
            srv.conn_semaphore.release()


class _DevTCPServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self, server_address, handler_class):
        self.conn_semaphore = threading.BoundedSemaphore(_MAX_CONNECTIONS)
        super().__init__(server_address, handler_class)


def start(
    plugins_dir: str,
    callbacks: Optional[Dict[str, Callable[..., Any]]] = None,
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    token_path: Optional[str] = None,
) -> int:
    """Start the opt-in loopback dev server and return the bound TCP port."""
    if host != DEFAULT_HOST:
        raise ValueError("dev_server may only bind to 127.0.0.1")
    if isinstance(port, bool) or not isinstance(port, int) or not (0 <= port <= 65535):
        raise ValueError("port must be an integer in 0-65535")

    real_plugins_dir = os.path.realpath(str(plugins_dir))
    os.makedirs(real_plugins_dir, exist_ok=True)
    resolved_token_path = token_path or os.path.join(real_plugins_dir, TOKEN_FILENAME)

    with _state_lock:
        global _server, _thread, _active_token, _active_plugins_dir, _callbacks
        if _server is not None:
            return _server.server_address[1]
        token = _ensure_token(resolved_token_path)
        srv = _DevTCPServer((DEFAULT_HOST, port), _DevRequestHandler)
        bound_port = srv.server_address[1]
        thread = threading.Thread(target=srv.serve_forever, name="molten-dev-server", daemon=True)
        _server = srv
        _thread = thread
        _active_token = token
        _active_plugins_dir = real_plugins_dir
        _callbacks = dict(callbacks or {})
        thread.start()
        return bound_port


def stop():
    """Stop the dev server if running. Safe to call multiple times."""
    with _state_lock:
        global _server, _thread, _active_token, _active_plugins_dir, _callbacks, _debugger_active
        srv = _server
        thread = _thread
        _server = None
        _thread = None
        _active_token = None
        _active_plugins_dir = None
        _callbacks = {}
        _debugger_active = False
    if srv is not None:
        try:
            srv.shutdown()
        except Exception:
            pass
        try:
            srv.server_close()
        except Exception:
            pass
    if thread is not None and thread.is_alive():
        thread.join(timeout=2.0)


def is_running() -> bool:
    with _state_lock:
        return _server is not None


def get_token() -> Optional[str]:
    with _state_lock:
        return _active_token


def get_address() -> Optional[Tuple[str, int]]:
    with _state_lock:
        if _server is None:
            return None
        addr = _server.server_address
        return (str(addr[0]), int(addr[1]))

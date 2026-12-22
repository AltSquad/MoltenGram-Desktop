"""Standalone CLI for MoltenHook plugin translation, scaffolding, linting, and packing.

Usage:
    python3 -m molten_hook input.plugin -o out.plugin --report
    python3 -m molten_hook scaffold my_plugin [-o my_plugin.plugin]
    python3 -m molten_hook lint path/to/plugin.plugin [--json] [--strict]
    python3 -m molten_hook pack path/to/dir -o out.elyx [--json]
"""

from __future__ import annotations

import argparse
import ast
import json
import os
import re
import sys
import zipfile
from typing import Any, Dict, List, Optional, Tuple

from . import ENGINE_VERSION, get_engine, translate_file, translate_source


_PLUGIN_ID_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_-]{1,31}$")
_SKIP_DIRS = {"__pycache__", ".git", ".hg", ".svn", ".venv", "venv"}
_SKIP_FILES = {".DS_Store", "Thumbs.db", ".devserver_token"}
_SKIP_EXTS = (".pyc", ".pyo")


def _parse_simple_yaml(text: str) -> Dict[str, Any]:
    """Minimal safe stdlib YAML key:value parser for refmap/metainfo validation."""
    result: Dict[str, Any] = {}
    current_list_key: Optional[str] = None
    for raw_line in text.splitlines():
        stripped = raw_line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if stripped.startswith("- ") and current_list_key is not None:
            item = stripped[2:].strip().strip("'\"")
            existing = result.get(current_list_key)
            if isinstance(existing, list):
                existing.append(item)
            continue
        if ":" not in raw_line:
            continue
        key, value = raw_line.split(":", 1)
        key = key.strip()
        value = value.strip()
        if " #" in value and not (value.startswith(("'", '"')) and value.endswith(("'", '"'))):
            value = value.split(" #", 1)[0].strip()
        if not key:
            continue
        if value == "":
            result[key] = []
            current_list_key = key
            continue
        current_list_key = None
        if (value.startswith('"') and value.endswith('"')) or (value.startswith("'") and value.endswith("'")):
            result[key] = value[1:-1]
        elif value.lower() in ("true", "yes"):
            result[key] = True
        elif value.lower() in ("false", "no"):
            result[key] = False
        elif value.lower() in ("null", "none", "~"):
            result[key] = None
        elif value.startswith("[") and value.endswith("]"):
            inner = value[1:-1].strip()
            result[key] = [p.strip().strip("'\"") for p in inner.split(",") if p.strip()] if inner else []
        else:
            result[key] = value
    return result


def _parse_structured_file(path: str) -> Dict[str, Any]:
    with open(path, "r", encoding="utf-8-sig") as handle:
        text = handle.read()
    if path.lower().endswith(".json"):
        data = json.loads(text)
    else:
        data = _parse_simple_yaml(text)
    if not isinstance(data, dict):
        raise ValueError(f"{os.path.basename(path)} must contain a mapping")
    return {str(k): v for k, v in data.items()}


def _extract_ast_metadata(source: str) -> Dict[str, Any]:
    tree = ast.parse(source)
    keys = {
        "__id__",
        "__name__",
        "__description__",
        "__author__",
        "__version__",
        "__icon__",
        "__sdk_version__",
        "__app_version__",
        "__min_version__",
        "__requirements__",
        "__permissions__",
    }
    meta: Dict[str, Any] = {}
    for stmt in tree.body:
        target_name: Optional[str] = None
        value_node: Optional[ast.AST] = None
        if isinstance(stmt, ast.Assign) and len(stmt.targets) == 1 and isinstance(stmt.targets[0], ast.Name):
            target_name = stmt.targets[0].id
            value_node = stmt.value
        elif isinstance(stmt, ast.AnnAssign) and isinstance(stmt.target, ast.Name) and stmt.value is not None:
            target_name = stmt.target.id
            value_node = stmt.value
        if target_name in keys and value_node is not None:
            try:
                meta[target_name] = ast.literal_eval(value_node)
            except Exception:
                pass
    return meta


def _find_root_file(directory: str, candidates: Tuple[str, ...]) -> Optional[str]:
    for name in candidates:
        full = os.path.join(directory, name)
        if os.path.isfile(full):
            return full
    return None


def _cmd_scaffold(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        prog="molten_hook scaffold",
        description="Generate a minimal MoltenGram-compatible .plugin template.",
    )
    parser.add_argument("plugin_id", help="Plugin identifier (letters, digits, _, -)")
    parser.add_argument("-o", "--output", default=None, help="Output file path (default: <plugin_id>.plugin)")
    parser.add_argument("--name", default=None, help="Human-readable plugin name")
    parser.add_argument("--author", default="Developer", help="Plugin author")
    parser.add_argument("--description", default="MoltenGram plugin template.", help="Short plugin description")
    parser.add_argument("--plugin-version", default="1.0.0", help="Initial semantic version")
    parser.add_argument("--force", action="store_true", help="Overwrite existing output file")
    args = parser.parse_args(argv)

    plugin_id = str(args.plugin_id).strip()
    if not _PLUGIN_ID_RE.match(plugin_id):
        print(
            f"MoltenHook error: invalid plugin_id {plugin_id!r}; expected ^[A-Za-z][A-Za-z0-9_-]{{1,31}}$",
            file=sys.stderr,
        )
        return 1

    display_name = args.name or plugin_id.replace("_", " ").replace("-", " ").title()
    class_base = "".join(part.capitalize() for part in re.split(r"[_-]+", plugin_id) if part) or "Sample"
    class_name = f"{class_base}Plugin"
    out_path = args.output or f"{plugin_id}.plugin"
    if os.path.exists(out_path) and not args.force:
        print(f"MoltenHook error: output file already exists: {out_path} (use --force to overwrite)", file=sys.stderr)
        return 1

    template = (
        f'__id__ = {plugin_id!r}\n'
        f'__name__ = {display_name!r}\n'
        f'__description__ = {args.description!r}\n'
        f'__author__ = {args.author!r}\n'
        f'__version__ = {args.plugin_version!r}\n'
        '__sdk_version__ = ">=1.4.0"\n'
        '\n'
        'from base_plugin import BasePlugin\n'
        'from ui.settings import Header, Switch\n'
        '\n'
        '\n'
        f'class {class_name}(BasePlugin):\n'
        '    def on_plugin_load(self):\n'
        '        self.log("Plugin loaded")\n'
        '\n'
        '    def on_plugin_unload(self):\n'
        '        self.log("Plugin unloaded")\n'
        '\n'
        '    def create_settings(self):\n'
        '        return [\n'
        f'            Header(text={display_name!r}),\n'
        '            Switch(key="enabled", text="Enable plugin", default=True),\n'
        '        ]\n'
    )

    out_dir = os.path.dirname(os.path.abspath(out_path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as handle:
        handle.write(template)
    print(f"Created plugin template: {out_path}")
    return 0


def _lint_archive(path: str) -> Tuple[Dict[str, Any], int]:
    errors: List[str] = []
    warnings: List[str] = []
    info: Dict[str, Any] = {}
    try:
        with zipfile.ZipFile(path, "r") as zf:
            names = set(zf.namelist())
            for member in zf.infolist():
                if member.flag_bits & 1:
                    errors.append("Encrypted archives are not supported.")
                    break
                norm = member.filename.replace("\\", "/")
                if norm.startswith("/") or ".." in norm.split("/"):
                    errors.append(f"Unsafe archive entry path: {member.filename}")
            ref_name = next((c for c in ("refmap.yml", "refmap.yaml", "refmap.json") if c in names), None)
            if not ref_name:
                errors.append("Missing refmap.yml / refmap.yaml / refmap.json at archive root.")
                return {"path": path, "format": "elyx", "ok": False, "errors": errors, "warnings": warnings}, 1
            ref_raw = zf.read(ref_name).decode("utf-8-sig", "replace")
            refmap = json.loads(ref_raw) if ref_name.endswith(".json") else _parse_simple_yaml(ref_raw)
            main_entry = str(refmap.get("main") or "main.py").replace("\\", "/").strip("/")
            meta_entry = str(refmap.get("metainfo") or "").replace("\\", "/").strip("/")
            if not meta_entry:
                meta_entry = next((c for c in ("metainfo.yml", "metainfo.yaml", "metainfo.json") if c in names), "")
            if not meta_entry or meta_entry not in names:
                errors.append("Missing metainfo file referenced by refmap.")
            else:
                meta_raw = zf.read(meta_entry).decode("utf-8-sig", "replace")
                meta = json.loads(meta_raw) if meta_entry.endswith(".json") else _parse_simple_yaml(meta_raw)
                norm_meta = {str(k).strip("_") if str(k).startswith("__") else str(k): v for k, v in meta.items()}
                info["metadata"] = norm_meta
                pid = str(norm_meta.get("id") or "")
                if not _PLUGIN_ID_RE.match(pid):
                    errors.append(f"Invalid or missing plugin id in {meta_entry}: {pid!r}")
                if not norm_meta.get("name"):
                    warnings.append(f"Missing name field in {meta_entry}.")
                if not norm_meta.get("version"):
                    warnings.append(f"Missing version field in {meta_entry}.")
            if main_entry not in names:
                errors.append(f"Missing entry module {main_entry!r}.")
            else:
                src = zf.read(main_entry).decode("utf-8", "replace")
                try:
                    ast.parse(src, filename=main_entry)
                    compile(src, main_entry, "exec")
                except SyntaxError as exc:
                    errors.append(f"Syntax error in {main_entry}:{exc.lineno}: {exc.msg}")
                else:
                    _, report = translate_source(src, filename=main_entry)
                    info["report"] = report.to_dict()
                    warnings.extend(report.warnings)
    except (OSError, zipfile.BadZipFile, ValueError) as exc:
        errors.append(str(exc))

    ok = not errors
    payload = {"path": path, "format": "elyx", "ok": ok, "errors": errors, "warnings": warnings, **info}
    return payload, (0 if ok else 1)


def _cmd_lint(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        prog="molten_hook lint",
        description="Validate plugin syntax, metadata, and MoltenHook compatibility report.",
    )
    parser.add_argument("path", help="Plugin file (.plugin, .py, .elyx, .eaf) to lint")
    parser.add_argument("--json", action="store_true", help="Print lint results as JSON")
    parser.add_argument("--strict", action="store_true", help="Exit with code 2 if unsupported symbols exist")
    args = parser.parse_args(argv)

    if not os.path.isfile(args.path):
        print(f"MoltenHook error: file not found: {args.path}", file=sys.stderr)
        return 1

    low = args.path.lower()
    if low.endswith((".elyx", ".eaf", ".zip")):
        payload, code = _lint_archive(args.path)
        unsupported = int((payload.get("report") or {}).get("unsupported_count", 0))
    else:
        errors: List[str] = []
        warnings: List[str] = []
        meta: Dict[str, Any] = {}
        report_dict: Dict[str, Any] = {}
        unsupported = 0
        try:
            with open(args.path, "r", encoding="utf-8", errors="replace") as handle:
                source = handle.read()
        except OSError as exc:
            print(f"MoltenHook error: {exc}", file=sys.stderr)
            return 1

        try:
            ast.parse(source, filename=args.path)
            compile(source, args.path, "exec")
        except SyntaxError as exc:
            errors.append(f"Syntax error at line {exc.lineno}: {exc.msg}")
        else:
            meta = _extract_ast_metadata(source)
            pid = meta.get("__id__")
            if not isinstance(pid, str) or not _PLUGIN_ID_RE.match(pid):
                errors.append(f"Missing or invalid __id__: {pid!r}")
            if not meta.get("__name__"):
                warnings.append("Missing __name__ metadata field.")
            if not meta.get("__version__"):
                warnings.append("Missing __version__ metadata field.")
            if not meta.get("__description__"):
                warnings.append("Missing __description__ metadata field.")
            if not meta.get("__author__"):
                warnings.append("Missing __author__ metadata field.")

            _, report = translate_source(
                source,
                plugin_id=pid if isinstance(pid, str) else "",
                filename=args.path,
            )
            report_dict = report.to_dict()
            unsupported = report.unsupported_count
            warnings.extend(report.warnings)

        ok = not errors
        code = 0 if ok else 1
        payload = {
            "path": args.path,
            "format": "plugin",
            "ok": ok,
            "errors": errors,
            "warnings": warnings,
            "metadata": meta,
            "report": report_dict,
        }

    if code == 0 and args.strict and unsupported > 0:
        code = 2

    if args.json:
        print(json.dumps(payload, indent=2))
    else:
        status = "OK" if payload["ok"] else "FAIL"
        print(f"MoltenHook Lint [{status}]: {args.path}")
        meta_out = payload.get("metadata") or {}
        if meta_out:
            pid_val = meta_out.get("__id__") or meta_out.get("id") or ""
            ver_val = meta_out.get("__version__") or meta_out.get("version") or ""
            print(f"  Plugin: {pid_val} (version={ver_val})")
        rep = payload.get("report") or {}
        if rep:
            print(
                f"  Compatibility: mapped={rep.get('translated_count', 0)} "
                f"adapted={rep.get('adapted_count', 0)} "
                f"unsupported={rep.get('unsupported_count', 0)}"
            )
        for err in payload["errors"]:
            print(f"  ERROR: {err}")
        for warn in payload["warnings"]:
            print(f"  WARN: {warn}")
    return code


def _cmd_pack(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        prog="molten_hook pack",
        description="Safely package a plugin directory into an .elyx ZIP archive.",
    )
    parser.add_argument("directory", help="Source plugin directory containing refmap.yml and metainfo.yml")
    parser.add_argument("-o", "--output", required=True, help="Output .elyx / .eaf archive path")
    parser.add_argument("--json", action="store_true", help="Print pack result as JSON")
    args = parser.parse_args(argv)

    src_dir = os.path.realpath(args.directory)
    if not os.path.isdir(src_dir):
        print(f"MoltenHook error: directory not found: {args.directory}", file=sys.stderr)
        return 1

    ref_path = _find_root_file(src_dir, ("refmap.yml", "refmap.yaml", "refmap.json"))
    if not ref_path:
        print("MoltenHook error: missing refmap.yml (or refmap.yaml / refmap.json) at directory root", file=sys.stderr)
        return 1

    try:
        refmap = _parse_structured_file(ref_path)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"MoltenHook error: invalid refmap: {exc}", file=sys.stderr)
        return 1

    meta_rel = str(refmap.get("metainfo") or "").replace("\\", "/").strip("/")
    meta_path = os.path.join(src_dir, meta_rel) if meta_rel else _find_root_file(
        src_dir, ("metainfo.yml", "metainfo.yaml", "metainfo.json")
    )
    if not meta_path or not os.path.isfile(meta_path):
        print("MoltenHook error: missing metainfo.yml (or metainfo.yaml / metainfo.json)", file=sys.stderr)
        return 1
    meta_real = os.path.realpath(meta_path)
    if not (meta_real == src_dir or meta_real.startswith(src_dir + os.sep)):
        print("MoltenHook error: metainfo path escapes source directory", file=sys.stderr)
        return 1

    try:
        metainfo = _parse_structured_file(meta_real)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"MoltenHook error: invalid metainfo: {exc}", file=sys.stderr)
        return 1

    norm_meta = {str(k).strip("_") if str(k).startswith("__") else str(k): v for k, v in metainfo.items()}
    plugin_id = str(norm_meta.get("id") or "")
    if not _PLUGIN_ID_RE.match(plugin_id):
        print(f"MoltenHook error: invalid or missing id in metainfo: {plugin_id!r}", file=sys.stderr)
        return 1

    main_rel = str(refmap.get("main") or "main.py").replace("\\", "/").strip("/")
    if not main_rel or main_rel.startswith("/") or ".." in main_rel.split("/"):
        print(f"MoltenHook error: unsafe main entry path in refmap: {main_rel!r}", file=sys.stderr)
        return 1
    main_real = os.path.realpath(os.path.join(src_dir, *main_rel.split("/")))
    if not main_real.startswith(src_dir + os.sep) or not os.path.isfile(main_real):
        print(f"MoltenHook error: main entry module missing or outside directory: {main_rel!r}", file=sys.stderr)
        return 1

    try:
        with open(main_real, "r", encoding="utf-8", errors="replace") as handle:
            main_src = handle.read()
        ast.parse(main_src, filename=main_rel)
    except SyntaxError as exc:
        print(f"MoltenHook error: syntax error in {main_rel}:{exc.lineno}: {exc.msg}", file=sys.stderr)
        return 1

    out_real = os.path.realpath(args.output)
    out_dir = os.path.dirname(out_real)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)

    packed: List[str] = []
    skipped_symlinks: List[str] = []
    entries: List[Tuple[str, str]] = []
    for root, dirs, files in os.walk(src_dir, followlinks=False):
        dirs[:] = sorted(d for d in dirs if d not in _SKIP_DIRS)
        for fname in sorted(files):
            if fname in _SKIP_FILES or fname.endswith(_SKIP_EXTS):
                continue
            full = os.path.join(root, fname)
            if os.path.islink(full):
                skipped_symlinks.append(os.path.relpath(full, src_dir).replace("\\", "/"))
                continue
            real_file = os.path.realpath(full)
            if real_file == out_real:
                continue
            if not real_file.startswith(src_dir + os.sep):
                print(f"MoltenHook error: refusing file outside source directory: {full}", file=sys.stderr)
                return 1
            arcname = os.path.relpath(full, src_dir).replace("\\", "/")
            if arcname.startswith("/") or ".." in arcname.split("/"):
                print(f"MoltenHook error: unsafe archive member path: {arcname}", file=sys.stderr)
                return 1
            entries.append((real_file, arcname))

    entries.sort(key=lambda pair: pair[1])
    with zipfile.ZipFile(out_real, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for real_file, arcname in entries:
            zf.write(real_file, arcname)
            packed.append(arcname)

    payload = {
        "ok": True,
        "plugin_id": plugin_id,
        "output": out_real,
        "file_count": len(packed),
        "files": packed,
        "skipped_symlinks": skipped_symlinks,
    }
    if args.json:
        print(json.dumps(payload, indent=2))
    else:
        print(f"Packed {plugin_id} ({len(packed)} files) -> {out_real}")
    return 0


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="molten_hook",
        description="MoltenHook Android-to-Desktop plugin translator.",
        epilog="Subcommands: scaffold <plugin_id>, lint <path>, pack <dir> -o <out.elyx>",
    )
    parser.add_argument("input", nargs="?", help="Input Android plugin file (.plugin or .py)")
    parser.add_argument("-o", "--output", default=None, help="Output file path for translated plugin")
    parser.add_argument("--report", action="store_true", help="Print translation report")
    parser.add_argument("--json", action="store_true", help="Format report as JSON")
    parser.add_argument("--strict", action="store_true", help="Exit with code 2 if unsupported symbols remain")
    parser.add_argument("--stats", action="store_true", help="Print HookEngine statistics JSON")
    parser.add_argument("--version", action="store_true", help="Print MoltenHook version and exit")
    return parser


def main(argv: Optional[List[str]] = None) -> int:
    raw_argv = list(sys.argv[1:] if argv is None else argv)
    if raw_argv and raw_argv[0] in ("scaffold", "lint", "pack") and not os.path.isfile(raw_argv[0]):
        cmd = raw_argv[0]
        rest = raw_argv[1:]
        if cmd == "scaffold":
            return _cmd_scaffold(rest)
        if cmd == "lint":
            return _cmd_lint(rest)
        return _cmd_pack(rest)

    parser = _build_parser()
    args = parser.parse_args(raw_argv)

    if args.version:
        print(f"MoltenHook {ENGINE_VERSION}")
        return 0

    if args.stats:
        print(json.dumps(get_engine().stats(), indent=2))
        if not args.input:
            return 0

    if not args.input:
        parser.print_usage(sys.stderr)
        return 1

    try:
        translated, report = translate_file(args.input, args.output)
    except OSError as exc:
        print(f"MoltenHook error: {exc}", file=sys.stderr)
        return 1

    if not args.output:
        sys.stdout.write(translated)
        if translated and not translated.endswith("\n"):
            sys.stdout.write("\n")

    if args.report:
        report_stream = sys.stdout if args.output else sys.stderr
        if args.json:
            report_stream.write(json.dumps(report.to_dict(), indent=2) + "\n")
        else:
            report_stream.write(report.format_text() + "\n")

    if args.strict and report.unsupported_count > 0:
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

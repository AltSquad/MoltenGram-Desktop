"""Standalone CLI for MoltenHook plugin translation.

Usage:
    python3 -m molten_hook input.plugin -o out.plugin --report
"""

from __future__ import annotations

import argparse
import json
import sys
from typing import List, Optional

from . import ENGINE_VERSION, get_engine, translate_file


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="molten_hook",
        description="MoltenHook Android-to-Desktop plugin translator.",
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
    parser = _build_parser()
    args = parser.parse_args(argv)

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

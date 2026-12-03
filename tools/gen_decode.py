#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The driver-template authors
"""Write docs/decode.json, the names a host needs to decode the driver's errors (Python 3.9+, standard library only).

    python3 -I tools/gen_decode.py                # write docs/decode.json for the repository this file is in
    python3 -I tools/gen_decode.py --check        # exit 1 when docs/decode.json is not what the headers give
    python3 -I tools/gen_decode.py --root DIR

A driver reports a failure as numbers: the `Error` in its `Result`, and an `ErrorContext` (error, evidence, where,
observed, expected, attempts, sequence) from `LastErrorContext()`. This reads the names behind the numbers from the
headers and writes them to one JSON file, shipped with each release:

- `error`: every `Error` enumerator and its `///<` comment, from `inc/<name>_types.hpp`;
- `evidence`: every `Evidence` enumerator and its comment, from `inc/<name>_error_types.hpp`;
- `context`: the `ErrorContext` fields in order, with their C type and comment;
- `registers`: each register constant whose comment starts `NAME (R`, `NAME (W` or `NAME (R/W`, from
  `inc/<name>_registers.hpp` when the driver has one, so `where` can be named.

The name is `name:` in driver.yml, the version comes from `cmake/<name>_build_settings.cmake`. The file is generated:
never edit it by hand; run this after changing a header and before a release.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

OUTPUT = Path("docs") / "decode.json"
ENUMERATOR_RE = re.compile(r"^\s*([A-Z][A-Za-z0-9]*)\s*=\s*(0x[0-9A-Fa-f]+|\d+)U?\s*,\s*///<\s*(.*?)\s*$")
FIELD_RE = re.compile(r"^\s*(u?int(?:8|16|32|64)_t)\s+([a-z_][a-z0-9_]*)\s*(?:\{[^}]*\})?\s*;\s*///<\s*(.*?)\s*$")
REGISTER_RE = re.compile(
    r"inline\s+constexpr\s+uint(?:8|16|32)_t\s+k[A-Za-z0-9]+\s*=\s*(0x[0-9A-Fa-f]+|\d+)U?\s*;\s*///<\s*"
    r"([A-Z][A-Z0-9_]*)\s*\((?:R|W|R/W)\)\s*:?\s*([^\n]*)")
VERSION_RE = re.compile(r"set\(\s*[A-Z0-9_]+_VERSION_(MAJOR|MINOR|PATCH)\s+(\d+)\s*\)")


def fail(message: str) -> None:
    print(f"gen_decode: {message}", file=sys.stderr)
    sys.exit(2)


def block(text: str, opener: str) -> list[str]:
    """The lines between `opener ... {` and the `};` that starts a line."""
    start = text.find(opener)
    if start < 0:
        return []
    body_start = text.index("{", start) + 1
    body_end = text.index("\n};", body_start)
    return text[body_start:body_end].splitlines()


def enumerators(text: str, opener: str) -> dict[str, dict[str, str]]:
    found: dict[str, dict[str, str]] = {}
    # clang-format may break a long enumerator after its `=`: join it back first.
    body = re.sub(r"=\s*\n\s*", "= ", "\n".join(block(text, opener)))
    for line in body.splitlines():
        match = ENUMERATOR_RE.match(line)
        if match:
            found[str(int(match.group(2), 0))] = {"name": match.group(1), "doc": match.group(3)}
    return found


def driver_name(root: Path) -> str:
    meta = root / "driver.yml"
    if meta.is_file():
        for line in meta.read_text(encoding="utf-8").splitlines():
            match = re.match(r"name:\s*([a-z0-9_]+)\s*$", line)
            if match:
                return match.group(1)
    settings = sorted((root / "cmake").glob("*_build_settings.cmake"))
    if len(settings) == 1:
        return settings[0].name[: -len("_build_settings.cmake")]
    fail("no driver name: driver.yml has no `name:` and cmake/ has no single *_build_settings.cmake")
    return ""


def build(root: Path) -> dict[str, object]:
    name = driver_name(root)
    types = root / "inc" / f"{name}_types.hpp"
    errors = root / "inc" / f"{name}_error_types.hpp"
    for path in (types, errors):
        if not path.is_file():
            fail(f"missing {path.relative_to(root)}")
    error_text = errors.read_text(encoding="utf-8")
    version = {}
    settings = root / "cmake" / f"{name}_build_settings.cmake"
    if settings.is_file():
        version = dict(VERSION_RE.findall(settings.read_text(encoding="utf-8")))
    context = []
    for line in block(error_text, "struct ErrorContext"):
        match = FIELD_RE.match(line)
        if match:
            context.append({"field": match.group(2), "type": match.group(1), "doc": match.group(3)})
    decode: dict[str, object] = {
        "generated_by": "tools/gen_decode.py: do not edit",
        "name": name,
        "version": ".".join(version.get(part, "0") for part in ("MAJOR", "MINOR", "PATCH")),
        "error": enumerators(types.read_text(encoding="utf-8"), "enum class [[nodiscard]] Error"),
        "evidence": enumerators(error_text, "enum class Evidence"),
        "context": context,
        "no_register": "0xFFFF",
    }
    registers_header = root / "inc" / f"{name}_registers.hpp"
    if registers_header.is_file():
        registers: dict[str, dict[str, str]] = {}
        for address, reg_name, doc in REGISTER_RE.findall(registers_header.read_text(encoding="utf-8")):
            registers.setdefault(f"0x{int(address, 0):02X}", {"name": reg_name, "doc": doc.strip()})
        decode["registers"] = registers
    if not decode["error"] or not decode["evidence"] or len(context) != 8:
        fail("could not read the Error or Evidence enumerators or the eight ErrorContext fields")
    return decode


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--check", action="store_true", help="fail when docs/decode.json is out of date")
    args = parser.parse_args()
    root = args.root.resolve()
    text = json.dumps(build(root), indent=2, ensure_ascii=False) + "\n"
    target = root / OUTPUT
    if args.check:
        current = target.read_text(encoding="utf-8") if target.is_file() else ""
        if current != text:
            print(f"gen_decode: {OUTPUT} is out of date: run python3 -I tools/gen_decode.py", file=sys.stderr)
            return 1
        print(f"gen_decode: {OUTPUT} is current")
        return 0
    target.write_text(text, encoding="utf-8")
    print(f"gen_decode: wrote {OUTPUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

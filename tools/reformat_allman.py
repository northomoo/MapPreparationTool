#!/usr/bin/env python3
"""Reformat C++ sources: 2-space indent, Allman braces (best-effort)."""
from __future__ import annotations

import re
import sys
from pathlib import Path


def convert_indent_4_to_2(text: str) -> str:
  lines = text.splitlines(keepends=True)
  out = []
  for line in lines:
    m = re.match(r"^( *)(.*)$", line, re.DOTALL)
    if not m:
      out.append(line)
      continue
    spaces, rest = m.group(1), m.group(2)
    # Assume original was 4-space; convert leading spaces to 2-space levels.
    level = len(spaces) // 4
    rem = len(spaces) % 4
    out.append(("  " * level) + (" " * rem) + rest)
  return "".join(out)


def allmanize(text: str) -> str:
  """Move trailing '{' onto its own line (Allman), preserving indent."""
  lines = text.splitlines()
  out = []
  for line in lines:
    # Skip preprocessor / comments-only / already Allman-ish
    stripped = line.lstrip()
    if not stripped or stripped.startswith("#") or stripped.startswith("//"):
      out.append(line)
      continue
    # Match: <code> {   or <code> { // comment
    m = re.match(r"^(\s*)(.+?)\s*\{\s*(//.*)?$", line)
    if not m:
      out.append(line)
      continue
    indent, code, comment = m.group(1), m.group(2).rstrip(), m.group(3) or ""
    # Don't touch braces that are only "{" or string-ish fragile cases
    if code in ("{", "}", "};") or code.endswith("\\"):
      out.append(line)
      continue
    # Keep initializer lists like `= {` and enum one-liners with `};` later — skip `= {`
    if re.search(r"=\s*$", code) or code.endswith("="):
      out.append(line)
      continue
    if code.endswith("=") or re.search(r"\{\s*$", code):
      out.append(line)
      continue
    # Skip array/struct init: ends with = already handled; also skip `return {`
    if re.search(r"\breturn\b", code) and not code.endswith(")"):
      # might be return Foo{ — leave
      if "{" not in code:
        pass
    out.append(f"{indent}{code}")
    brace = f"{indent}{{"
    if comment:
      brace += f" {comment}"
    out.append(brace)
  return "\n".join(out) + ("\n" if text.endswith("\n") else "")


def process(path: Path) -> None:
  raw = path.read_text(encoding="utf-8")
  text = convert_indent_4_to_2(raw)
  text = allmanize(text)
  path.write_text(text, encoding="utf-8", newline="\n")
  print(f"reformatted {path}")


def main() -> int:
  roots = [Path(p) for p in sys.argv[1:]]
  if not roots:
    roots = [Path("core"), Path("ui"), Path("app")]
  for root in roots:
    for path in root.rglob("*"):
      if path.suffix in {".h", ".cpp", ".hpp", ".cc"} and path.is_file():
        process(path)
  return 0


if __name__ == "__main__":
  raise SystemExit(main())

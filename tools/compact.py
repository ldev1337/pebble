#!/usr/bin/env python3
"""Pack simple C enum members into aligned horizontal columns."""
from __future__ import annotations
import argparse
import re
from pathlib import Path

IDENT = re.compile(r"[A-Za-z_]\w*")
ENTRY = re.compile(r"([A-Za-z_]\w*)\s*(?:=\s*(.+))?\Z", re.S)


def skip_quoted(s: str, i: int) -> int:
    q = s[i]
    i += 1
    while i < len(s):
        if s[i] == "\\":
            i += 2
        elif s[i] == q:
            return i + 1
        else:
            i += 1
    return len(s)


def skip_trivia(s: str, i: int) -> int:
    while i < len(s):
        if s[i].isspace():
            i += 1
        elif s.startswith("//", i):
            j = s.find("\n", i + 2)
            i = len(s) if j < 0 else j + 1
        elif s.startswith("/*", i):
            j = s.find("*/", i + 2)
            i = len(s) if j < 0 else j + 2
        else:
            break
    return i


def enum_ranges(s: str):
    i, n = 0, len(s)
    while i < n:
        if s.startswith("//", i):
            j = s.find("\n", i + 2); i = n if j < 0 else j + 1; continue
        if s.startswith("/*", i):
            j = s.find("*/", i + 2); i = n if j < 0 else j + 2; continue
        if s[i] in "\"'":
            i = skip_quoted(s, i); continue
        m = re.match(r"enum\b", s[i:])
        if not m:
            i += 1; continue
        start = i
        j = skip_trivia(s, i + 4)
        # Optional enum tag / attributes; find the body before a semicolon.
        while j < n and s[j] not in "{;":
            if s.startswith("//", j):
                k = s.find("\n", j + 2); j = n if k < 0 else k + 1
            elif s.startswith("/*", j):
                k = s.find("*/", j + 2); j = n if k < 0 else k + 2
            elif s[j] in "\"'":
                j = skip_quoted(s, j)
            else:
                j += 1
        if j >= n or s[j] != "{":
            i = start + 4; continue
        op = j
        depth, j = 1, j + 1
        while j < n and depth:
            if s.startswith("//", j):
                k = s.find("\n", j + 2); j = n if k < 0 else k + 1; continue
            if s.startswith("/*", j):
                k = s.find("*/", j + 2); j = n if k < 0 else k + 2; continue
            if s[j] in "\"'":
                j = skip_quoted(s, j); continue
            if s[j] == "{": depth += 1
            elif s[j] == "}": depth -= 1
            j += 1
        if depth == 0:
            yield op, j - 1, start
            i = j
        else:
            break


def split_members(body: str):
    parts, start = [], 0
    par = bra = brack = 0
    i = 0
    while i < len(body):
        if body.startswith("//", i):
            return None
        if body.startswith("/*", i):
            return None
        if body[i] in "\"'":
            i = skip_quoted(body, i); continue
        c = body[i]
        if c == "(": par += 1
        elif c == ")": par -= 1
        elif c == "[": brack += 1
        elif c == "]": brack -= 1
        elif c == "{": bra += 1
        elif c == "}": bra -= 1
        elif c == "," and par == bra == brack == 0:
            parts.append(body[start:i].strip()); start = i + 1
        i += 1
    tail = body[start:].strip()
    trailing = not tail
    if tail:
        parts.append(tail)
    if not parts or any(not p or p.startswith("#") for p in parts):
        return None
    entries = []
    for p in parts:
        m = ENTRY.fullmatch(p)
        if not m:
            return None
        name, expr = m.groups()
        entries.append(name if expr is None else f"{name} = {' '.join(expr.split())}")
    return entries, trailing


def pack(entries: list[str], trailing: bool, indent: str, limit: int) -> str:
    if len(entries) < 3:
        return "\n" + indent + "    " + (", ".join(entries) + ("," if trailing else "")) + "\n" + indent
    pad = indent + "    "
    best = 1
    for cols in range(1, min(len(entries), 12) + 1):
        rows = [entries[i:i + cols] for i in range(0, len(entries), cols)]
        widths = [max(len(row[c]) + (1 if (r * cols + c < len(entries) - 1 or trailing) else 0)
                      for r, row in enumerate(rows) if c < len(row)) for c in range(cols)]
        width = len(pad) + sum(widths) + 2 * (cols - 1)
        if width <= limit:
            best = cols
        else:
            break
    cols = best
    rows = [entries[i:i + cols] for i in range(0, len(entries), cols)]
    widths = [max(len(row[c]) + (1 if (r * cols + c < len(entries) - 1 or trailing) else 0)
                  for r, row in enumerate(rows) if c < len(row)) for c in range(cols)]
    out = []
    for r, row in enumerate(rows):
        cells = []
        for c, entry in enumerate(row):
            idx = r * cols + c
            comma = "," if idx < len(entries) - 1 or trailing else ""
            cell = entry + comma
            if c < len(row) - 1:
                cell = cell.ljust(widths[c])
            cells.append(cell)
        out.append(pad + "  ".join(cells))
    return "\n" + "\n".join(out) + "\n" + indent


def format_text(s: str, limit: int) -> str:
    changes = []
    for op, cl, enum_start in enum_ranges(s):
        body = s[op + 1:cl]
        # Skip preprocessor-heavy or otherwise unusual enums.
        if "#" in body or "\\\n" in body:
            continue
        parsed = split_members(body)
        if not parsed:
            continue
        entries, trailing = parsed
        line_start = s.rfind("\n", 0, enum_start) + 1
        line_prefix = s[line_start:enum_start]
        indent = re.match(r"[ \t]*", line_prefix).group()
        replacement = pack(entries, trailing, indent, limit)
        changes.append((op + 1, cl, replacement))
    for a, b, repl in reversed(changes):
        s = s[:a] + repl + s[b:]
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("paths", nargs="+", type=Path)
    ap.add_argument("--width", type=int, default=120)
    args = ap.parse_args()
    files = []
    for p in args.paths:
        if p.is_dir():
            files.extend(x for x in p.rglob("*") if x.suffix in {".c", ".h"})
        elif p.suffix in {".c", ".h"}:
            files.append(p)
    for p in sorted(set(files)):
        old = p.read_text()
        new = format_text(old, args.width)
        if new != old:
            p.write_text(new)
            print(p)


if __name__ == "__main__":
    main()

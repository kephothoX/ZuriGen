#!/usr/bin/env python3
"""Rebuild the navigation in README.md, ZURIGEN.md and QUICK_START.md.

    python tools/docs_nav.py          # rewrite navigation, then check every link
    python tools/docs_nav.py --check  # only check; exit 1 if anything is stale or broken

For each document it maintains, between HTML comment markers:
  * a navigation bar under the title linking the three documents,
  * a "Table of contents" at the top listing every ## and ### heading,
  * a "Back to the table of contents" link at the end of every top-level section.

Run it again after editing headings; it is idempotent.  Anchors follow
GitHub's rules, and every #anchor and relative file link is verified.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = [  # (file, label shown in the navigation bar)
    ("README.md", "Overview"),
    ("ZURIGEN.md", "What is ZuriGen?"),
    ("QUICK_START.md", "Quick start"),
    ("ARCHITECTURE.md", "Architecture"),
    ("SIMULATION.md", "Simulation"),
    ("MOMENTICSIDE.md", "Momentics IDE"),
    ("CODELABS.md", "Codelabs"),
    ("HOW_TO_RUN_ON_QEMU.md", "Run on QEMU"),
]
TOC_TITLE = "Table of contents"
BACK = "[↑ Back to the table of contents](#table-of-contents)"
OLD_BACKS = {"[↑ Back to contents](#contents)", BACK}
NAV_START, NAV_END = "<!-- nav:start -->", "<!-- nav:end -->"
TOC_START, TOC_END = "<!-- toc:start -->", "<!-- toc:end -->"


def slug(heading: str) -> str:
    """GitHub-style anchor for a heading text."""
    text = re.sub(r"[`*_]|\[([^\]]*)\]\([^)]*\)", lambda m: m.group(1) or "", heading)
    text = text.strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)          # keep letters, digits, _, -, space
    return text.replace(" ", "-")


def headings(lines: list[str]) -> list[tuple[int, int, str]]:
    """(line index, level, text) for ## and ### outside code fences."""
    found, in_code = [], False
    for i, line in enumerate(lines):
        if line.startswith("```"):
            in_code = not in_code
            continue
        m = re.match(r"^(#{2,3}) (.+?)\s*$", line)
        if m and not in_code:
            found.append((i, len(m.group(1)), m.group(2)))
    return found


def strip_generated(lines: list[str]) -> list[str]:
    """Remove everything this script added previously."""
    out, skip = [], False
    for line in lines:
        if line in (NAV_START, TOC_START):
            skip = True
            continue
        if line in (NAV_END, TOC_END):
            skip = False
            continue
        if skip or line in OLD_BACKS:
            continue
        out.append(line)
    # collapse runs of blank lines left behind
    text = re.sub(r"\n{3,}", "\n\n", "\n".join(out))
    return text.split("\n")


def remove_legacy_contents(lines: list[str]) -> list[str]:
    """QUICK_START.md once had a hand-written '**Contents**' list; drop it."""
    if "**Contents**" not in lines:
        return lines
    i = lines.index("**Contents**")
    j = i + 1
    while j < len(lines) and (not lines[j].strip() or re.match(r"^\d+\. \[", lines[j])):
        j += 1
    return lines[:i] + lines[j:]


def build(name: str) -> str:
    path = ROOT / name
    lines = path.read_text(encoding="utf-8").replace("\r\n", "\n").rstrip("\n").split("\n")
    lines = remove_legacy_contents(strip_generated(lines))
    lines = [l for l in lines if l not in ("## Contents", f"## {TOC_TITLE}")]

    # 1. Navigation bar directly under the H1 title.
    nav = " · ".join(f"**{label}**" if f == name else f"[{label}]({f})" for f, label in DOCS)
    assert lines[0].startswith("# "), f"{name}: first line must be the # title"
    lines[1:1] = ["", NAV_START, f"<sub>{nav}</sub>", NAV_END]

    # 2. Contents, placed just before the first ## section (and its --- rule).
    hs = headings(lines)
    seen: dict[str, int] = {slug(TOC_TITLE): 1}
    toc = []
    for _, level, text in hs:
        base = slug(text)
        anchor = base if base not in seen else f"{base}-{seen[base]}"
        seen[base] = seen.get(base, 0) + 1
        toc.append(("  " if level == 3 else "") + f"- [{text}](#{anchor})")
    # The table of contents goes at the very top, right under the navigation
    # bar, so it is the first thing a reader sees.  A '---' rule that used to
    # separate the intro from the first section is dropped; the generated
    # block brings its own.
    first = hs[0][0]
    k = first - 1
    while k > 0 and not lines[k].strip():
        k -= 1
    if lines[k] == "---":
        del lines[k]
    insert_at = lines.index(NAV_END) + 1
    # The whole section (heading, list, rule) sits inside the markers so the
    # next run removes all of it before regenerating.
    lines[insert_at:insert_at] = ["", TOC_START, "", f"## {TOC_TITLE}", "", *toc, "", "---", "", TOC_END, ""]

    # 3. "Back to contents" at the end of every top-level section.
    out: list[str] = []
    sections_seen = 0
    for i, line in enumerate(lines):
        is_section = line.startswith("## ") and line != f"## {TOC_TITLE}" and \
            i in {h[0] + 0 for h in headings(lines) if h[1] == 2}
        if is_section:
            if sections_seen:
                # put the link before a trailing '---' rule if there is one
                tail = len(out)
                while tail > 0 and not out[tail - 1].strip():
                    tail -= 1
                pos = tail - 1 if tail and out[tail - 1] == "---" else tail
                out[pos:pos] = ["", BACK, ""]
            sections_seen += 1
        out.append(line)
    out += ["", BACK]

    text = re.sub(r"\n{3,}", "\n\n", "\n".join(out)).rstrip("\n") + "\n"
    return text


def check_links() -> list[str]:
    """Every #anchor and relative link in the three documents must resolve."""
    problems = []
    anchors: dict[str, set[str]] = {}
    for name, _ in DOCS:
        lines = (ROOT / name).read_text(encoding="utf-8").split("\n")
        seen: dict[str, int] = {}
        found = set()
        for _, _, text in headings(lines) + [(0, 1, l[2:]) for l in lines[:1]]:
            base = slug(text)
            found.add(base if base not in seen else f"{base}-{seen[base]}")
            seen[base] = seen.get(base, 0) + 1
        anchors[name] = found
    for name, _ in DOCS:
        text = (ROOT / name).read_text(encoding="utf-8")
        text = re.sub(r"```.*?```", "", text, flags=re.S)
        for target in re.findall(r"\]\(([^)\s]+)\)", text):
            if re.match(r"^[a-z]+:", target):
                continue  # http(s), mailto
            file, _, anchor = target.partition("#")
            file = file or name
            if not (ROOT / file).exists():
                problems.append(f"{name}: missing file {file}")
            elif anchor and file in anchors and anchor not in anchors[file]:
                problems.append(f"{name}: no heading for #{anchor} in {file}")
    return problems


def main() -> int:
    check_only = "--check" in sys.argv
    stale = []
    for name, _ in DOCS:
        path = ROOT / name
        new = build(name)
        if path.read_text(encoding="utf-8").replace("\r\n", "\n") != new:
            if check_only:
                stale.append(name)
            else:
                path.write_text(new, encoding="utf-8", newline="\n")
                print(f"updated {name}")
    problems = check_links() + [f"{n}: navigation is out of date" for n in stale]
    for p in problems:
        print("PROBLEM:", p)
    print("links OK" if not problems else f"{len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())

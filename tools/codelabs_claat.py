#!/usr/bin/env python3
"""Publish the ZuriGen codelabs in the QNX codelab format (Google claat).

    python tools/codelabs_claat.py                 # write sources, render pages
    python tools/codelabs_claat.py --check         # verify sources and landing page are current
    python tools/codelabs_claat.py --claat PATH    # claat binary (default: claat on PATH)

For every lab in codelabs/curriculum.json it:

  1. turns the lab's README.md into a claat Markdown source in codelabs/claat/<id>.md,
     with the metadata block the QNX codelabs use (id, title, summary, categories,
     tags, platforms, published, status, authors, feedback_link): every "## " heading
     becomes one step with a Duration, links point at the files on GitHub, and an
     overview step says how to get the code;
  2. renders it with `claat export -f html` into docs/codelabs/<id>/index.html, where
     each step has its own address (index.html#0, #1, ...);
  3. writes the landing page docs/codelabs/index.html, grouped by level, plus
     docs/index.html and docs/.nojekyll for GitHub Pages (Settings -> Pages ->
     Deploy from a branch: main, /docs).

The README files stay the only thing to edit; rerun this script after changing one.
The rendered pages depend on the claat version, so --check covers the generated
Markdown sources and the landing page, not claat's HTML.
"""
from __future__ import annotations

import argparse
import html
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODELABS = ROOT / "codelabs"
SOURCES = CODELABS / "claat"
DOCS = ROOT / "docs"
OUT = DOCS / "codelabs"

REPO = "https://github.com/kephothoX/ZuriGen"
BLOB = REPO + "/blob/main"
TREE = REPO + "/tree/main"
AUTHORS = "Kephotho Solutions"
PUBLISHED = "2026-12-14"   # set once when first published; never change it

LEVEL_TAG = {  # curriculum level -> the one QNX tag
    "newbie": "beginner", "beginner": "beginner",
    "intermediate": "intermediate", "advanced": "advanced", "capstone": "advanced",
}
LEVEL_LABEL = {
    "newbie": "Getting started", "beginner": "Beginner", "intermediate": "Intermediate",
    "advanced": "Advanced", "capstone": "Capstone",
}
LEVEL_ORDER = ["newbie", "beginner", "intermediate", "advanced", "capstone"]


def slug(text: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def lab_id(lab: dict) -> str:
    # "07-fixed-priority" -> "zurigen-07-fixed-priority"
    return "zurigen-" + slug(lab["dir"])


def platforms(lab: dict) -> str:
    on = lab.get("runs_on", [])
    names = []
    if "qnx" in on:
        names.append("QEMU")
    if "host" in on:
        names.append("Windows, Linux")
    return ", ".join(names)


def categories(lab: dict) -> str:
    return "Robotics & Medical, Getting Started" if lab["level"] == "newbie" else \
        ("Robotics & Medical, QNX OS" if "qnx" in lab.get("runs_on", []) else "Robotics & Medical")


def minutes(readme: str) -> int:
    m = re.search(r"Time:\*\*\s*about\s+(\d+)\s*(minute|hour)", readme)
    if not m:
        return 45
    n = int(m.group(1))
    return n * 60 if m.group(2) == "hour" else n


# ── Markdown rewriting ──────────────────────────────────────────────────────

def protect_text(line: str) -> str:
    """Escape '<' outside inline code so placeholders like <your key> survive."""
    parts = re.split(r"(`[^`]*`)", line)
    return "".join(p if p.startswith("`") else p.replace("<", "&lt;") for p in parts)


def rewrite_links(line: str, lab_dir: str) -> str:
    """Relative links -> files on GitHub (claat pages live outside the source tree)."""
    def fix(m: re.Match) -> str:
        text, target = m.group(1), m.group(2)
        if re.match(r"^[a-z]+:|^#", target):
            return m.group(0)
        path, _, anchor = target.partition("#")
        resolved = (CODELABS / lab_dir / path).resolve()
        try:
            rel = resolved.relative_to(ROOT).as_posix()
        except ValueError:
            return m.group(0)
        base = TREE if resolved.is_dir() else BLOB
        return f"[{text}]({base}/{rel}{'#' + anchor if anchor else ''})"
    return re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", fix, line)


def split_steps(readme: str) -> tuple[str, str, list[tuple[str, list[str]]]]:
    """Return (title, intro lines, [(step heading, body lines)]), ignoring code fences."""
    lines = readme.replace("\r\n", "\n").split("\n")
    title, intro, steps, current, fence = "", [], [], None, False
    for line in lines:
        if line.startswith("```"):
            fence = not fence
        if not fence and line.startswith("# ") and not title:
            title = line[2:].strip()
            continue
        if not fence and line.startswith("## "):
            current = (line[3:].strip(), [])
            steps.append(current)
            continue
        (current[1] if current else intro).append(line)
    return title, "\n".join(intro), steps


def convert_body(lines: list[str], lab_dir: str) -> list[str]:
    out, fence = [], False
    for line in lines:
        if line.startswith("```"):
            fence = not fence
            out.append(line)
            continue
        out.append(line if fence else protect_text(rewrite_links(line, lab_dir)))
    # trim blank edges
    while out and not out[0].strip():
        out.pop(0)
    while out and not out[-1].strip():
        out.pop()
    return out


def step_name(heading: str) -> str:
    # "Step 2 — Run it, with a script or from Momentics" -> "Run it, with a script or from Momentics"
    return re.sub(r"^Step\s+\d+\s*[—:-]\s*", "", heading).strip() or heading


def summary_of(intro: str) -> str:
    # The goal can wrap onto following lines; it ends at a blank line or the next **Label:**.
    m = re.search(r"\*\*Goal:\*\*\s*(.+?)(?=\n\s*\n|\n\*\*|\Z)", intro, re.S)
    text = " ".join(m.group(1).split()) if m else "A hands-on ZuriGen codelab."
    text = re.sub(r"`([^`]*)`", r"\1", text)
    return text[0].upper() + text[1:]


def build_source(lab: dict) -> str:
    readme = (CODELABS / lab["dir"] / "README.md").read_text(encoding="utf-8")
    title, intro, steps = split_steps(readme)
    title = re.sub(r"^Lab\s+(\d+)\s*[—:-]\s*", r"ZuriGen Lab \1: ", title)
    total = minutes(readme)

    # Word counts decide how the lab's estimated time is shared between steps.
    bodies = [convert_body(b, lab["dir"]) for _, b in steps]
    words = [max(1, sum(len(l.split()) for l in b)) for b in bodies]
    share = [max(2, round(total * w / sum(words))) for w in words]

    meta = [
        f"id: {lab_id(lab)}",
        f"title: {title}",
        f"summary: {summary_of(intro)}",
        f"categories: {categories(lab)}",
        f"tags: {LEVEL_TAG[lab['level']]}",
    ]
    if platforms(lab):
        meta.append(f"platforms: {platforms(lab)}")
    meta += [
        f"published: {PUBLISHED}",
        "featured: false",
        "status: published",
        f"authors: {AUTHORS}",
        f"feedback_link: {REPO}/issues",
    ]

    out = meta + ["", f"# {title}", "", "## Overview", "Duration: 3:00", ""]
    out += convert_body(intro.split("\n"), lab["dir"])
    out += [
        "",
        "### Get the code",
        "",
        "Every ZuriGen lab works on a copy of the ZuriGen repository:",
        "",
        "```bash",
        f"git clone {REPO}.git",
        "cd ZuriGen",
        "```",
        "",
        f"This lab's files are in [codelabs/{lab['dir']}]({TREE}/codelabs/{lab['dir']}). "
        f"New to ZuriGen? Start with [Lab 00]({REPO}/blob/main/codelabs/00-environment/README.md) "
        f"and the [quick start]({BLOB}/QUICK_START.md).",
        "",
        "ZuriGen is a simulation: nothing in these labs controls a physical robot.",
    ]
    for (heading, _), body, mins in zip(steps, bodies, share):
        out += ["", f"## {step_name(heading)}", f"Duration: {mins}:00", ""] + body
    return "\n".join(out) + "\n"


# ── Landing page ────────────────────────────────────────────────────────────

LANDING_CSS = """\
:root { color-scheme: light; --bg:#f3f5f9; --surface:#fff; --ink:#0f172a; --ink-2:#334155;
  --muted:#64748b; --line:#e2e8f0; --accent:#2563eb; --accent-bg:#eff6ff; }
* { box-sizing: border-box; }
body { margin: 0; font: 15px/1.55 system-ui, -apple-system, "Segoe UI", Roboto, Arial, sans-serif;
  color: var(--ink); background: var(--bg); }
.band { padding: 6px 16px; text-align: center; font-size: 12px; letter-spacing: .08em;
  color: #422006; background: repeating-linear-gradient(-45deg,#fde68a 0 14px,#fcd34d 14px 28px); }
header, main, footer { max-width: 1180px; margin: 0 auto; padding: 0 20px; }
header { padding-top: 36px; padding-bottom: 8px; }
h1 { margin: 0 0 6px; font-size: clamp(26px, 3.4vw, 36px); letter-spacing: -.01em; }
.lead { margin: 0; max-width: 760px; color: var(--ink-2); }
.links { display: flex; flex-wrap: wrap; gap: 8px; margin: 18px 0 0; }
.links a { padding: 6px 13px; border-radius: 999px; font-weight: 600; font-size: 13px;
  text-decoration: none; color: var(--accent); background: var(--accent-bg); border: 1px solid #bfdbfe; }
h2 { margin: 34px 0 12px; font-size: 13px; letter-spacing: .08em; text-transform: uppercase; color: var(--muted); }
.grid { display: grid; gap: 14px; grid-template-columns: repeat(auto-fill, minmax(280px, 1fr)); }
.card { display: grid; gap: 8px; align-content: start; padding: 18px; border-radius: 14px;
  text-decoration: none; color: inherit; background: var(--surface); border: 1px solid var(--line);
  box-shadow: 0 1px 2px rgb(15 23 42 / .05), 0 4px 16px rgb(15 23 42 / .05);
  transition: transform .12s, box-shadow .12s, border-color .12s; }
.card:hover { transform: translateY(-2px); border-color: #93c5fd;
  box-shadow: 0 10px 30px rgb(15 23 42 / .12); }
.card h3 { margin: 0; font-size: 16px; }
.card p { margin: 0; font-size: 13.5px; color: var(--ink-2); }
.meta { display: flex; flex-wrap: wrap; gap: 6px; }
.tag { padding: 2px 9px; border-radius: 999px; font-size: 11.5px; font-weight: 650;
  color: var(--ink-2); background: #f1f5f9; border: 1px solid var(--line); }
.tag.level { color: var(--accent); background: var(--accent-bg); border-color: #bfdbfe; }
footer { padding-top: 36px; padding-bottom: 40px; font-size: 13px; color: var(--muted); }
footer a { color: var(--accent); }
@media (prefers-reduced-motion: reduce) { .card { transition: none; } }
"""


def landing(labs: list[dict], sources: dict[str, str]) -> str:
    groups = []
    for level in LEVEL_ORDER:
        cards = []
        for lab in (l for l in labs if l["level"] == level):
            src = sources[lab["id"]]
            title = re.search(r"^title: (.+)$", src, re.M).group(1)
            summary = re.search(r"^summary: (.+)$", src, re.M).group(1)
            mins = sum(int(m) for m in re.findall(r"^Duration: (\d+):00$", src, re.M))
            plat = platforms(lab)
            tags = [f'<span class="tag level">{LEVEL_LABEL[level]}</span>',
                    f'<span class="tag">{mins} min</span>']
            if plat:
                tags.append(f'<span class="tag">{html.escape(plat)}</span>')
            cards.append(
                f'<a class="card" href="{lab_id(lab)}/index.html">'
                f'<h3>{html.escape(title)}</h3><p>{html.escape(summary)}</p>'
                f'<div class="meta">{"".join(tags)}</div></a>')
        if cards:
            groups.append(f'<section><h2>{LEVEL_LABEL[level]}</h2>'
                          f'<div class="grid">{"".join(cards)}</div></section>')
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ZuriGen codelabs: QNX 8.0 hands-on labs</title>
  <meta name="description" content="Hands-on QNX 8.0 codelabs built around ZuriGen, a safety supervisor for simulated hospital delivery robots.">
  <link rel="stylesheet" href="landing.css">
</head>
<body>
  <div class="band">SIMULATION ONLY: NO PHYSICAL ROBOT CONTROL</div>
  <header>
    <h1>ZuriGen codelabs</h1>
    <p class="lead">Hands-on labs that teach QNX 8.0 through a real project: a safety supervisor for
    simulated hospital delivery robots. Each lab has starter code with the important parts left for you,
    a solution, and a checker that fails until your code is right. Labs that run on QNX use a QEMU
    virtual machine, from QNX Momentics IDE or from a script.</p>
    <nav class="links">
      <a href="{REPO}">Source on GitHub</a>
      <a href="{BLOB}/QUICK_START.md">Quick start</a>
      <a href="{BLOB}/HOW_TO_RUN_ON_QEMU.md">Run on QEMU</a>
      <a href="{BLOB}/MOMENTICSIDE.md">Momentics IDE</a>
    </nav>
  </header>
  <main>
    {"".join(groups)}
  </main>
  <footer>
    Generated from the lab READMEs in <a href="{TREE}/codelabs">codelabs/</a> by
    <code>tools/codelabs_claat.py</code>. Found a problem? <a href="{REPO}/issues">Open an issue</a>.
  </footer>
</body>
</html>
"""


ROOT_INDEX = """<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>ZuriGen</title>
  <meta http-equiv="refresh" content="0; url=codelabs/">
  <link rel="canonical" href="codelabs/">
</head>
<body>
  <p><a href="codelabs/">ZuriGen codelabs</a></p>
</body>
</html>
"""


# ── Main ────────────────────────────────────────────────────────────────────

def lf(text: str) -> bytes:
    return text.replace("\r\n", "\n").encode("utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="verify generated files are current")
    ap.add_argument("--claat", default=shutil.which("claat") or "claat", help="claat binary")
    args = ap.parse_args()

    labs = json.loads((CODELABS / "curriculum.json").read_text(encoding="utf-8"))["labs"]
    sources = {lab["id"]: build_source(lab) for lab in labs}
    wanted = {SOURCES / f"{lab_id(l)}.md": sources[l["id"]] for l in labs}
    wanted[OUT / "index.html"] = landing(labs, sources)
    wanted[OUT / "landing.css"] = LANDING_CSS
    wanted[DOCS / "index.html"] = ROOT_INDEX
    wanted[DOCS / ".nojekyll"] = ""

    if args.check:
        stale = [p for p, t in wanted.items() if not p.is_file() or p.read_bytes() != lf(t)]
        missing = [l for l in labs if not (OUT / lab_id(l) / "index.html").is_file()]
        for p in stale:
            print(f"out of date: {p.relative_to(ROOT).as_posix()} (run python tools/codelabs_claat.py)")
        for l in missing:
            print(f"not rendered: docs/codelabs/{lab_id(l)}/index.html")
        if stale or missing:
            return 1
        print(f"codelabs claat OK: {len(labs)} labs, sources and landing page current")
        return 0

    for path, text in wanted.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(lf(text))

    # Drop pages for labs that no longer exist.
    keep = {lab_id(l) for l in labs}
    for d in OUT.iterdir():
        if d.is_dir() and d.name not in keep:
            shutil.rmtree(d)
    for f in SOURCES.glob("*.md"):
        if f.stem not in keep:
            f.unlink()

    for lab in labs:
        src = SOURCES / f"{lab_id(lab)}.md"
        r = subprocess.run([args.claat, "export", "-f", "html", "-o", str(OUT), str(src)],
                           capture_output=True, text=True)
        if r.returncode != 0 or not (OUT / lab_id(lab) / "index.html").is_file():
            print(f"claat failed for {src.name}:\n{r.stdout}{r.stderr}", file=sys.stderr)
            return 1
    print(f"rendered {len(labs)} codelabs into {OUT.relative_to(ROOT).as_posix()}/")
    return 0


if __name__ == "__main__":
    sys.exit(main())

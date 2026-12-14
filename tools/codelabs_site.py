#!/usr/bin/env python3
"""Generate the step-by-step codelab web pages in codelabs/site/.

    python tools/codelabs_site.py           write codelabs/site/
    python tools/codelabs_site.py --check   fail if the files are out of date
                                            or a link does not resolve

Input:  codelabs/curriculum.json and each lab's README.md ("## Step N" headings
        become one page each).
Output: index.html, <lab>/intro.html, <lab>/step-NN.html, <lab>/done.html,
        site.css, site.js and pages.json (page list the dashboard Labs mode reads).

The pages use one external stylesheet and one external script, no inline
styles or scripts, no fonts or images from elsewhere, and only relative links,
so they open from disk (file://) and from the dashboard's /codelabs path.
Python standard library only.  SIMULATION ONLY: the labs never touch a robot.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from html import escape
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODELABS = ROOT / "codelabs"
SITE = CODELABS / "site"
DASHBOARD_CSS = ROOT / "apps" / "zg-dashboard" / "web" / "style.css"

LEVELS = [
    ("newbie", "Newbie", "No QNX or C++ experience needed. Set up the tools and check that everything works."),
    ("beginner", "Beginner", "Your first QNX programs and the safety policy, with the code mostly written for you."),
    ("intermediate", "Intermediate", "Write real parts of the system: adapters, fault handling, evidence, timers and priorities."),
    ("advanced", "Advanced", "Security, logging and tracing, and measuring latency under load."),
    ("capstone", "Capstone", "Use everything: add a new safety rule from the policy to the dashboard."),
]
RUNS_ON = {"host": "your PC", "qnx": "QNX (a VM or board)"}


# ── Markdown subset ─────────────────────────────────────────────────────────
class Renderer:
    """Turns the README markdown subset into HTML. Everything is escaped."""

    def __init__(self, lab_dir: str, known_dirs: set[str]):
        self.lab_dir = lab_dir
        self.known_dirs = known_dirs

    # inline ----------------------------------------------------------------
    def link(self, text: str, url: str) -> str:
        if re.match(r"https?://", url):
            return f'<a href="{escape(url, quote=True)}" rel="noopener">{text}</a>'
        if url.startswith("#"):
            return f'<a href="{escape(url, quote=True)}">{text}</a>'
        # A relative link to another lab's README becomes a link to its first page.
        parts = [p for p in url.split("#")[0].split("/") if p not in ("", ".")]
        if len(parts) == 2 and parts[0] == ".." and parts[1] in self.known_dirs:
            return f'<a href="../{parts[1]}/intro.html">{text}</a>'
        if len(parts) == 3 and parts[0] == ".." and parts[1] in self.known_dirs and parts[2] == "README.md":
            return f'<a href="../{parts[1]}/intro.html">{text}</a>'
        # Anything else points into the repository, which a web page cannot open.
        return text

    def inline(self, text: str) -> str:
        codes: list[str] = []

        def stash(match: re.Match) -> str:
            codes.append(f"<code>{escape(match.group(2).replace(chr(92) + '|', '|'))}</code>")
            return f"\x00{len(codes) - 1}\x00"

        text = re.sub(r"(`+)(.+?)\1", stash, text)
        text = escape(text, quote=False)
        text = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: self.link(m.group(1), m.group(2)), text)
        text = re.sub(r"\*\*(\S(?:.*?\S)?)\*\*", r"<strong>\1</strong>", text)
        text = re.sub(r"(?<![\w*])\*(\S(?:[^*]*?\S)?)\*(?![\w*])", r"<em>\1</em>", text)
        return re.sub(r"\x00(\d+)\x00", lambda m: codes[int(m.group(1))], text)

    # blocks ----------------------------------------------------------------
    FENCE = re.compile(r"^\s*```(\S*)\s*$")
    HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*$")
    ITEM = re.compile(r"^(\s*)([-*]|\d+\.)\s+(.*)$")

    def starts_block(self, line: str) -> bool:
        return bool(self.FENCE.match(line) or self.HEADING.match(line) or self.ITEM.match(line)
                    or line.lstrip().startswith(("|", ">")) or re.match(r"^\s*(---+|\*\*\*+)\s*$", line))

    def render(self, lines: list[str], shift: int = 0, tight: bool = False) -> str:
        out: list[str] = []
        i = 0
        n = len(lines)
        while i < n:
            line = lines[i]
            if not line.strip():
                i += 1
                continue
            fence = self.FENCE.match(line)
            if fence:
                indent = len(line) - len(line.lstrip())
                body = []
                i += 1
                while i < n and not self.FENCE.match(lines[i]):
                    body.append(lines[i][indent:] if lines[i][:indent].strip() == "" else lines[i])
                    i += 1
                i += 1
                lang = f' class="language-{escape(fence.group(1), quote=True)}"' if fence.group(1) else ""
                out.append(f"<pre><code{lang}>{escape(chr(10).join(body))}</code></pre>")
                continue
            heading = self.HEADING.match(line)
            if heading:
                level = min(6, max(1, len(heading.group(1)) + shift))
                out.append(f"<h{level}>{self.inline(heading.group(2))}</h{level}>")
                i += 1
                continue
            if re.match(r"^\s*(---+|\*\*\*+)\s*$", line):
                out.append("<hr>")
                i += 1
                continue
            if line.lstrip().startswith("|") and i + 1 < n and re.match(r"^\s*\|[\s:|-]+\|\s*$", lines[i + 1]):
                rows = []
                while i < n and lines[i].lstrip().startswith("|"):
                    rows.append(lines[i].strip())
                    i += 1
                out.append(self.table(rows))
                continue
            if line.lstrip().startswith(">"):
                quote = []
                while i < n and lines[i].lstrip().startswith(">"):
                    quote.append(re.sub(r"^\s*>\s?", "", lines[i]))
                    i += 1
                out.append(f"<blockquote>{self.render(quote, shift)}</blockquote>")
                continue
            item = self.ITEM.match(line)
            if item:
                i = self.list_block(lines, i, out)
                continue
            para = [line.strip()]
            i += 1
            while i < n and lines[i].strip() and not self.starts_block(lines[i]) and not lines[i].startswith("**"):
                para.append(lines[i].strip())
                i += 1
            text = self.inline(" ".join(para))
            out.append(text if tight else f"<p>{text}</p>")
        return "\n".join(out)

    def table(self, rows: list[str]) -> str:
        def cells(row: str) -> list[str]:
            row = row.strip()
            row = row[1:] if row.startswith("|") else row
            row = row[:-1] if row.endswith("|") and not row.endswith("\\|") else row
            return [c.strip() for c in re.split(r"(?<!\\)\|", row)]

        head = cells(rows[0])
        body = [cells(r) for r in rows[2:]]
        html = ["<div class=\"table-wrap\"><table>", "<thead><tr>" +
                "".join(f"<th>{self.inline(c)}</th>" for c in head) + "</tr></thead>", "<tbody>"]
        for r in body:
            html.append("<tr>" + "".join(f"<td>{self.inline(c)}</td>" for c in r) + "</tr>")
        html.append("</tbody></table></div>")
        return "\n".join(html)

    def list_block(self, lines: list[str], i: int, out: list[str]) -> int:
        first = self.ITEM.match(lines[i])
        base = len(first.group(1))
        ordered = first.group(2)[0].isdigit()
        items: list[list[str]] = []
        n = len(lines)
        while i < n:
            m = self.ITEM.match(lines[i])
            if not m or len(m.group(1)) != base or m.group(2)[0].isdigit() != ordered:
                break
            content_indent = base + len(m.group(2)) + 1
            body = [m.group(3)]
            i += 1
            while i < n:
                line = lines[i]
                if not line.strip():
                    j = i
                    while j < n and not lines[j].strip():
                        j += 1
                    if j < n and len(lines[j]) - len(lines[j].lstrip()) > base:
                        body.extend([""] * (j - i))
                        i = j
                        continue
                    break
                indent = len(line) - len(line.lstrip())
                if indent > base:
                    body.append(line[min(indent, content_indent):] if indent >= content_indent else line.lstrip())
                    i += 1
                elif self.ITEM.match(line) or self.starts_block(line):
                    break
                else:
                    body.append(line.strip())   # lazy continuation
                    i += 1
            items.append(body)
        tag = "ol" if ordered else "ul"
        html = [f"<{tag}>"]
        for body in items:
            simple = not any(self.starts_block(b) or not b.strip() for b in body)
            html.append(f"<li>{self.render(body, tight=simple)}</li>")
        html.append(f"</{tag}>")
        out.append("\n".join(html))
        return i


# ── Splitting a README into pages ───────────────────────────────────────────
def split_readme(text: str) -> tuple[list[str], list[tuple[str, int | None, list[str]]], list[str]]:
    """Return (intro lines, [(title, number, lines)] steps, finish lines)."""
    lines = text.replace("\r\n", "\n").split("\n")
    in_fence = False
    marks: list[tuple[int, str]] = []
    for idx, line in enumerate(lines):
        if re.match(r"^\s*```", line):
            in_fence = not in_fence
        elif not in_fence and line.startswith("## "):
            marks.append((idx, line[3:].strip()))
    intro_end = len(lines)
    steps: list[tuple[str, int | None, list[str]]] = []
    finish: list[str] = []
    step_marks = [(idx, title) for idx, title in marks if re.match(r"Step \d+\b", title)]
    if not step_marks:
        return lines, [], []
    intro_end = step_marks[0][0]
    for k, (idx, title) in enumerate(step_marks):
        end = step_marks[k + 1][0] if k + 1 < len(step_marks) else None
        if end is None:
            # The step runs until the next non-step "##" section.
            later = [m for m, _ in marks if m > idx]
            end = later[0] if later else len(lines)
        num = int(re.match(r"Step (\d+)", title).group(1))
        steps.append((title, num, lines[idx:end]))
    last_end = steps_end = max(
        (m for m, _ in marks if m > step_marks[-1][0]), default=len(lines))
    finish = lines[last_end:] if last_end < len(lines) else []
    return lines[:intro_end], steps, finish


# ── Page templates ──────────────────────────────────────────────────────────
BAND = ('<div class="sim-band" role="note"><strong>SIMULATION ONLY</strong>'
        '<span>These labs use a simulator and test programs. No physical robot is ever controlled.</span></div>')


def page(title: str, depth: str, page_id: str, body: str) -> str:
    return (
        '<!DOCTYPE html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n'
        '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
        '<meta name="color-scheme" content="light">\n'
        f"<title>{escape(title)} - ZuriGen codelabs</title>\n"
        f'<link rel="stylesheet" href="{depth}site.css">\n'
        f'<script src="{depth}site.js" defer></script>\n</head>\n'
        f'<body data-page="{escape(page_id, quote=True)}">\n{BAND}\n{body}\n</body>\n</html>\n')


def build() -> dict[str, str]:
    curriculum = json.loads((CODELABS / "curriculum.json").read_text(encoding="utf-8"))
    labs = curriculum["labs"]
    known = {lab["dir"] for lab in labs}
    files: dict[str, str] = {}
    pages_json: list[dict] = []

    for lab in labs:
        readme = CODELABS / lab["dir"] / "README.md"
        if not readme.is_file():
            raise SystemExit(f"missing README: {readme}")
        intro, steps, finish = split_readme(readme.read_text(encoding="utf-8"))
        title_line = next((l for l in intro if l.startswith("# ")), f"# Lab {lab['id']}")
        r = Renderer(lab["dir"], known)

        entries: list[dict] = [{"file": "intro.html", "title": "Overview", "kind": "intro",
                                "lines": intro, "shift": 0}]
        for k, (title, num, lines) in enumerate(steps):
            entries.append({"file": f"step-{num:02d}.html", "title": title.replace("`", ""), "html": r.inline(title), "kind": "step",
                            "lines": lines, "shift": -1})
        if any(l.strip() for l in finish):
            entries.append({"file": "done.html", "title": "Check your work and finish", "kind": "done",
                            "lines": ["# Check your work and finish", ""] + finish, "shift": 0})

        seen = set()
        for e in entries:
            if e["file"] in seen:
                raise SystemExit(f"{lab['dir']}: duplicate step page {e['file']}")
            seen.add(e["file"])

        nav = ['<nav class="steps" aria-label="Pages in this lab">',
               f'<p class="nav-lab">Lab {escape(lab["id"])}</p><ol>']
        for e in entries:
            pid = f"{lab['dir']}/{e['file']}"
            nav.append(f'<li data-page="{pid}"><a href="{e["file"]}">{e.get("html", escape(e["title"]))}</a> '
                       f'<span class="visit-flag" hidden>(visited)</span></li>')
        nav.append("</ol>")
        nav.append('<p><a href="../index.html">All labs</a></p></nav>')
        nav_html = "\n".join(nav)

        pages_json.append({
            "id": lab["id"], "dir": lab["dir"], "title": lab["title"],
            "pages": [{"file": f"{lab['dir']}/{e['file']}", "title": e["title"]} for e in entries],
        })

        for idx, e in enumerate(entries):
            body_html = r.render(e["lines"], shift=e["shift"])
            if e["kind"] == "intro":
                badge = (f'<p class="meta"><span class="badge">Level: {escape(dict((a, b) for a, b, _ in LEVELS)[lab["level"]])}</span> '
                         f'<span class="badge">Runs on: {escape(" and ".join(RUNS_ON[x] for x in lab["runs_on"]))}</span> '
                         f'<span class="badge">Pass marker: <code>{escape(lab["marker"])}</code></span></p>')
                body_html = body_html.replace("</h1>", "</h1>\n" + badge, 1)
            prev_link = (f'<a class="pager-link" rel="prev" href="{entries[idx - 1]["file"]}">&larr; Back: '
                         f'{entries[idx - 1].get("html", escape(entries[idx - 1]["title"]))}</a>') if idx > 0 else \
                '<a class="pager-link" rel="prev" href="../index.html">&larr; All labs</a>'
            next_link = (f'<a class="pager-link pager-next" rel="next" href="{entries[idx + 1]["file"]}">Next: '
                         f'{entries[idx + 1].get("html", escape(entries[idx + 1]["title"]))} &rarr;</a>') if idx + 1 < len(entries) else \
                '<a class="pager-link pager-next" rel="next" href="../index.html">All labs &rarr;</a>'
            where = f'Page {idx + 1} of {len(entries)}'
            main = (f'<div class="shell">\n{nav_html}\n'
                    f'<main class="content"><p class="crumbs"><a href="../index.html">Codelabs</a> / Lab {escape(lab["id"])}: '
                    f'{escape(lab["title"])}</p>\n'
                    f'<progress class="bar" value="{idx + 1}" max="{len(entries)}">{where}</progress>'
                    f'<p class="where">{where}</p>\n'
                    f'<article>\n{body_html}\n</article>\n'
                    f'<div class="pager">{prev_link}{next_link}</div>\n'
                    f'<p class="keys">Tip: the left and right arrow keys move between pages.</p>\n</main>\n</div>')
            files[f"{lab['dir']}/{e['file']}"] = page(
                f"Lab {lab['id']}: {e['title']}", "../", f"{lab['dir']}/{e['file']}", main)

    # index
    idx_parts = ['<div class="shell shell-wide"><main class="content">',
                 '<h1>ZuriGen codelabs</h1>',
                 '<p class="lead">Hands-on labs that take you from an empty machine to adding a safety rule across the whole '
                 'system. Each lab opens as short pages, one step at a time. Your place is remembered in this browser only.</p>',
                 '<p class="note">Everything here is a <strong>simulation</strong>. No lab drives a physical robot.</p>']
    for key, label, blurb in LEVELS:
        group = [l for l in labs if l["level"] == key]
        if not group:
            continue
        idx_parts.append(f'<section class="level"><h2>{label}</h2><p class="blurb">{escape(blurb)}</p><ul class="cards">')
        for lab in group:
            meta = next(p for p in pages_json if p["id"] == lab["id"])
            ids = ",".join(p["file"] for p in meta["pages"])
            runs = " and ".join(RUNS_ON[x] for x in lab["runs_on"])
            idx_parts.append(
                f'<li class="lab-card" data-lab="{escape(lab["id"])}" data-pages="{escape(ids, quote=True)}">'
                f'<h3><a href="{lab["dir"]}/intro.html">Lab {escape(lab["id"])}: {escape(lab["title"])}</a></h3>'
                f'<p class="card-meta">Runs on {escape(runs)}. {len(meta["pages"])} pages.</p>'
                f'<p class="progress-text">Not started</p></li>')
        idx_parts.append("</ul></section>")
    idx_parts.append('<p><button type="button" id="reset-progress" class="btn">Reset my progress</button></p>')
    idx_parts.append("</main></div>")
    files["index.html"] = page("All labs", "", "index", "\n".join(idx_parts))

    files["pages.json"] = json.dumps({"schema": 1, "labs": pages_json}, indent=2) + "\n"
    files["site.css"] = site_css()
    files["site.js"] = SITE_JS
    return files


def site_css() -> str:
    css = DASHBOARD_CSS.read_text(encoding="utf-8")
    start = css.index(":root {")
    end = css.index("\n}\n", start) + 3
    tokens = css[start:end]
    return ("/* Generated by tools/codelabs_site.py. Do not edit by hand.\n"
            "   The :root tokens are copied from apps/zg-dashboard/web/style.css. */\n"
            + tokens + SITE_CSS)


SITE_CSS = """*, *::before, *::after { box-sizing: border-box; }
body { margin: 0; font: 400 16px/1.6 var(--font); color: var(--ink); background: var(--bg); }
a { color: var(--accent-ink); }
a:focus-visible, button:focus-visible { outline: none; box-shadow: var(--ring); border-radius: 4px; }
.sim-band { display: flex; gap: 10px; flex-wrap: wrap; align-items: center; padding: 8px var(--pad);
  background: var(--warn-bg); color: var(--warn); border-bottom: 1px solid var(--line-2); font-size: 14px; }
.shell { display: grid; grid-template-columns: 280px minmax(0, 1fr); gap: var(--gap);
  max-width: 1200px; margin: 0 auto; padding: var(--pad); }
.shell-wide { grid-template-columns: minmax(0, 1fr); max-width: 960px; }
.steps { background: var(--surface); border: 1px solid var(--line); border-radius: var(--radius);
  box-shadow: var(--shadow); padding: var(--pad); align-self: start; position: sticky; top: 8px; }
.steps ol { margin: 0 0 12px; padding-left: 20px; }
.steps li { margin: 6px 0; font-size: 14px; }
.nav-lab { margin: 0 0 8px; font-weight: 650; color: var(--muted); text-transform: uppercase; font-size: 12px; letter-spacing: 0.05em; }
.visit-flag { color: var(--muted); font-size: 12px; }
.content { background: var(--surface); border: 1px solid var(--line); border-radius: var(--radius);
  box-shadow: var(--shadow); padding: clamp(16px, 3vw, 32px); min-width: 0; }
.crumbs, .where, .keys, .card-meta, .blurb { color: var(--muted); font-size: 14px; margin: 0 0 8px; }
.bar { width: 100%; height: 8px; accent-color: var(--accent); }
h1 { font-size: clamp(24px, 4vw, 32px); line-height: 1.2; margin: 16px 0 12px; letter-spacing: -0.01em; }
h2 { font-size: 22px; margin: 28px 0 10px; }
h3 { font-size: 18px; margin: 22px 0 8px; }
.lead { font-size: 18px; color: var(--ink-2); }
.note { background: var(--accent-bg); border: 1px solid var(--line-2); padding: 10px 14px; border-radius: var(--radius-sm); }
.meta { display: flex; flex-wrap: wrap; gap: 8px; margin: 0 0 16px; }
.badge { background: var(--surface-3); border: 1px solid var(--line-2); border-radius: 999px; padding: 2px 12px; font-size: 13px; }
code { font-family: var(--mono); font-size: 0.9em; background: var(--surface-3); padding: 1px 5px; border-radius: 5px; }
pre { background: var(--surface-2); border: 1px solid var(--line-2); border-radius: var(--radius-sm);
  padding: 12px 14px; overflow-x: auto; line-height: 1.45; }
pre code { background: none; padding: 0; font-size: 13.5px; }
blockquote { margin: 16px 0; padding: 4px 16px; border-left: 4px solid var(--line-2); background: var(--surface-2); color: var(--ink-2); }
.table-wrap { overflow-x: auto; margin: 14px 0; }
table { border-collapse: collapse; min-width: 100%; font-size: 14px; }
th, td { border: 1px solid var(--line-2); padding: 6px 10px; text-align: left; vertical-align: top; }
th { background: var(--surface-3); }
li { margin: 4px 0; }
.pager { display: flex; flex-wrap: wrap; justify-content: space-between; gap: 10px; margin-top: 28px; }
.pager-link { display: inline-block; padding: 10px 16px; border: 1px solid var(--line-2); border-radius: var(--radius-sm);
  background: var(--surface-2); text-decoration: none; font-weight: 600; }
.pager-link:hover { background: var(--accent-bg); }
.pager-next { margin-left: auto; text-align: right; }
.cards { list-style: none; padding: 0; display: grid; grid-template-columns: repeat(auto-fill, minmax(260px, 1fr)); gap: var(--gap); }
.lab-card { margin: 0; padding: var(--pad); border: 1px solid var(--line); border-radius: var(--radius); background: var(--surface-2); }
.lab-card h3 { margin: 0 0 6px; font-size: 16px; }
.progress-text { margin: 4px 0 0; font-weight: 600; }
.btn { font: inherit; padding: 8px 14px; border: 1px solid var(--line-2); border-radius: var(--radius-sm); background: var(--surface-2); cursor: pointer; }
.btn:hover { background: var(--accent-bg); }
@media (max-width: 800px) {
  .shell { grid-template-columns: minmax(0, 1fr); }
  .steps { position: static; }
  .pager-link { width: 100%; text-align: center; }
  .pager-next { margin-left: 0; }
}
"""

SITE_JS = """// Generated by tools/codelabs_site.py. Do not edit by hand.
// Remembers which pages you opened (in this browser only) and adds arrow-key paging.
"use strict";
(function () {
  const KEY = "zg-codelabs-visited";
  function load() {
    try {
      const value = JSON.parse(window.localStorage.getItem(KEY) || "[]");
      return Array.isArray(value) ? value : [];
    } catch (err) { return []; }
  }
  function save(list) {
    try { window.localStorage.setItem(KEY, JSON.stringify(list)); } catch (err) { /* private mode */ }
  }
  let visited = load();
  const page = document.body.dataset.page;
  if (page && page !== "index" && visited.indexOf(page) < 0) {
    visited.push(page);
    save(visited);
  }
  document.querySelectorAll(".steps li[data-page]").forEach(function (li) {
    if (visited.indexOf(li.dataset.page) >= 0) li.querySelector(".visit-flag").hidden = false;
  });
  document.querySelectorAll(".lab-card").forEach(function (card) {
    const pages = card.dataset.pages.split(",");
    const seen = pages.filter(function (p) { return visited.indexOf(p) >= 0; }).length;
    card.querySelector(".progress-text").textContent =
      seen === 0 ? "Not started" : seen === pages.length ? "Finished: all " + pages.length + " pages opened"
                                                         : seen + " of " + pages.length + " pages opened";
  });
  const reset = document.getElementById("reset-progress");
  if (reset) reset.addEventListener("click", function () { save([]); window.location.reload(); });
  document.addEventListener("keydown", function (event) {
    if (event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return;
    const tag = event.target && event.target.tagName;
    if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") return;
    const rel = event.key === "ArrowRight" ? "next" : event.key === "ArrowLeft" ? "prev" : null;
    const link = rel && document.querySelector('a[rel="' + rel + '"]');
    if (link) window.location.href = link.getAttribute("href");
  });
})();
"""


# ── Check and write ─────────────────────────────────────────────────────────
def check_links(files: dict[str, str]) -> list[str]:
    problems = []
    for name, text in files.items():
        if not name.endswith(".html"):
            continue
        for attr in re.findall(r'(?:href|src)="([^"]*)"', text):
            if re.match(r"(https?:|#|mailto:)", attr) or not attr:
                continue
            target = (Path(name).parent / attr.split("#")[0]).as_posix()
            norm = Path(target).as_posix()
            parts = []
            for p in norm.split("/"):
                if p == "..":
                    if parts:
                        parts.pop()
                elif p not in ("", "."):
                    parts.append(p)
            if "/".join(parts) not in files:
                problems.append(f"{name}: link does not resolve: {attr}")
        if "style=" in text or re.search(r"<script(?![^>]*\bsrc=)", text):
            problems.append(f"{name}: inline style or script")
    return problems


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="verify the generated files are current")
    args = ap.parse_args()
    files = build()
    problems = check_links(files)
    if args.check:
        existing = {p.relative_to(SITE).as_posix() for p in SITE.rglob("*") if p.is_file()} if SITE.is_dir() else set()
        for name, text in files.items():
            path = SITE / name
            if not path.is_file() or path.read_bytes() != text.encode("utf-8"):
                problems.append(f"out of date: codelabs/site/{name} (run python tools/codelabs_site.py)")
        for extra in sorted(existing - set(files)):
            problems.append(f"stale file: codelabs/site/{extra}")
        if problems:
            print("\n".join(problems))
            return 1
        print(f"codelabs site OK: {len(files)} files, links resolve")
        return 0
    if problems:
        print("\n".join(problems))
        return 1
    SITE.mkdir(parents=True, exist_ok=True)
    for stale in [p for p in SITE.rglob("*") if p.is_file() and p.relative_to(SITE).as_posix() not in files]:
        stale.unlink()
    for name, text in files.items():
        path = SITE / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("utf-8"))
    print(f"wrote {len(files)} files to {SITE}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

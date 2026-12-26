#!/usr/bin/env python3
"""Writes pkg/guides/texts.blood from pkg/guides/text/*.md. Run it after changing a guide.

A guide begins with "# Title" and "> When to read it."; TOPICS has their order.
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
TEXT = ROOT / "pkg/guides/text"
TOPICS = """start brief typography layout slides phone-screen responsive tokens images charts review feedback teamwork
import handoff pdf""".split()

there = {f.stem for f in TEXT.glob("*.md")}
if there != set(TOPICS):
    raise SystemExit(f"TOPICS and {TEXT} differ: {', '.join(sorted(there ^ set(TOPICS)))}")


def raw(text):
    marks = "#"
    while '"' + marks in text:
        marks += "#"
    return f'r{marks}"{text}"{marks}'


def row(topic):
    text = (TEXT / f"{topic}.md").read_text(encoding="utf-8")
    title, when = text.split("\n")[:2]
    if not title.startswith("# ") or not when.startswith("> "):
        raise SystemExit(f"{topic}.md has to begin with '# Title' and '> When to read it.'")
    return f'    Guide {{ topic: "{topic}", when: {raw(when[2:])}, text: {raw(text)} }},\n'


rows = "".join(map(row, TOPICS))
(ROOT / "pkg/guides/texts.blood").write_text(f"""/// The guides, carried in the program. A copy of `pkg/guides/text/*.md`, written by
/// `tools/guide_files.py`; a test compares them.
namespace guides

pub const GUIDES: [Guide; {len(TOPICS)}] = [
{rows}]
""", encoding="utf-8")

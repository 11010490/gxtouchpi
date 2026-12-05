"""MkDocs hook: the site's guide pages are the README's sections.

README.md stays the one copy of the guide (GitHub shows it, and the manager's Guide page reads it).
Each of its "## " sections becomes a page (SECTIONS), its headings one level up. Links are
rewritten for their new place: "#anchor" to the page that has the heading, docs/... to the site's
own files, other repository paths to GitHub. A README section without a page stops the build.
"""

from __future__ import annotations

import posixpath
import re
from pathlib import Path

from mkdocs.config.defaults import MkDocsConfig
from mkdocs.exceptions import PluginError
from mkdocs.structure.files import File, Files
from mkdocs.structure.pages import Page
from pymdownx.slugs import slugify

REPO = "https://github.com/11010490/gxtouchpi"
README = Path(__file__).resolve().parent.parent / "README.md"

# README "## " heading -> site page.
SECTIONS = {
    "Parts list": "start/parts.md",
    "Quick start: the GX Touch manager": "start/quick-start.md",
    "Step by step (without the manager)": "start/step-by-step.md",
    "Settings (`gxtouch.txt`)": "settings.md",
    "Keeping it updated": "updates.md",
    "Troubleshooting": "troubleshooting.md",
    "Differences from a GX Touch on the Cerbo": "differences.md",
    "Security": "security.md",
    "Licences": "licences.md",
}

# As GitHub makes heading anchors, so the README's links work on both (mkdocs.yml uses the same).
_slug = slugify(case="lower")
_LINK = re.compile(r"(\]\(|\bsrc=\")([^)\"\s]+)")
_HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*$")


def _split(text: str) -> tuple[dict[str, str], dict[str, str]]:
    """Page path -> its Markdown, and heading anchor -> page path."""
    pages: dict[str, list[str]] = {}
    anchors: dict[str, str] = {}
    current = None
    fence = False
    for line in text.splitlines():
        if line.startswith("```"):
            fence = not fence
        match = None if fence else _HEADING.match(line)
        if match and len(match[1]) == 2:
            current = SECTIONS.get(match[2])
            if current is None:
                raise PluginError(f"README.md section '## {match[2]}' has no page: add it to SECTIONS in website/hooks.py")
            pages[current] = []
        if current is None:
            continue  # the introduction: the home page says it in its own way
        if match:
            anchors[_slug(match[2], "-")] = current
            line = "#" * (len(match[1]) - 1) + " " + match[2]
        pages[current].append(line)
    missing = set(SECTIONS.values()) - pages.keys()
    if missing:
        raise PluginError(f"README.md has no section for {', '.join(sorted(missing))}: update SECTIONS in website/hooks.py")
    return {page: "\n".join(lines) + "\n" for page, lines in pages.items()}, anchors


def _rewrite(markdown: str, page: str, anchors: dict[str, str], docs: set[str]) -> str:
    here = posixpath.dirname(page)

    def target(path: str) -> str:
        if path.startswith(("http://", "https://", "mailto:")):
            return path
        if path.startswith("#"):
            owner = anchors.get(path[1:])
            if owner is None:
                raise PluginError(f"README.md links to {path}, which is no heading")
            return path if owner == page else posixpath.relpath(owner, here or ".") + path
        file, _, fragment = path.partition("#")
        if file.startswith("docs/") and file[5:] in docs:
            return posixpath.relpath(file[5:], here or ".") + (f"#{fragment}" if fragment else "")
        kind = "tree" if file.endswith("/") else "blob"
        return f"{REPO}/{kind}/main/{file}" + (f"#{fragment}" if fragment else "")

    return _LINK.sub(lambda m: m[1] + target(m[2]), markdown)


def on_files(files: Files, config: MkDocsConfig) -> Files:
    pages, anchors = _split(README.read_text(encoding="utf-8"))
    docs = {f.src_uri for f in files}
    for page, markdown in pages.items():
        files.append(File.generated(config, page, content=_rewrite(markdown, page, anchors, docs)))
    return files


_REPO_LINK = re.compile(r"(\]\(|\bsrc=\")\.\./([^)\"\s]*)")


def on_page_markdown(markdown: str, page: Page, config: MkDocsConfig, files: Files) -> str:
    if page.file.src_uri in SECTIONS.values():
        # "Edit this page" of a README section opens the README.
        page.edit_url = f"{REPO}/edit/main/README.md"
        return markdown
    # docs/*.md link to the repository with "../" (right on GitHub): README sections become their
    # pages here, anything else GitHub.
    _, anchors = _split(README.read_text(encoding="utf-8"))
    here = posixpath.dirname(page.file.src_uri)

    def target(match: re.Match) -> str:
        file, _, fragment = match[2].partition("#")
        if file == "README.md":
            owner = anchors.get(fragment) if fragment else "index.md"
            if owner is None:
                raise PluginError(f"{page.file.src_uri} links to README.md#{fragment}, which is no heading")
            return match[1] + posixpath.relpath(owner, here or ".") + (f"#{fragment}" if fragment else "")
        kind = "tree" if not file or file.endswith("/") else "blob"
        return match[1] + f"{REPO}/{kind}/main/{file}" + (f"#{fragment}" if fragment else "")

    return _REPO_LINK.sub(target, markdown)

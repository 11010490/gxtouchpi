"""The README, readable in the manager."""

from __future__ import annotations

from textual.app import ComposeResult
from textual.widgets import MarkdownViewer

from ..core import ROOT, read
from ..widgets import Page


class GuidePage(Page):
    TITLE = "Guide"
    DEFAULT_CSS = """
    GuidePage { padding: 0; }
    GuidePage MarkdownViewer { height: 1fr; }
    GuidePage MarkdownTableOfContents { width: 44; }
    """

    def compose(self) -> ComposeResult:
        yield MarkdownViewer(read(ROOT / "README.md"), show_table_of_contents=True)

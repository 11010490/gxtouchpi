"""Building blocks the pages share."""

from __future__ import annotations

import asyncio
import os
import signal
import subprocess
import time
from collections.abc import Callable
from typing import TYPE_CHECKING

from rich.table import Table
from rich.text import Text
from textual.app import ComposeResult
from textual.containers import Horizontal, Vertical, VerticalScroll
from textual.screen import ModalScreen
from textual.widgets import Button, Label, RichLog, Static

from .checks import BAD, OK, UNKNOWN, WARN, Check
from .core import ROOT

if TYPE_CHECKING:
    from .app import GxTouchApp

ICONS = {OK: ("✓", "green"), BAD: ("✗", "red"), WARN: ("!", "yellow"), UNKNOWN: ("…", "grey50")}


def icon(state: str) -> Text:
    symbol, colour = ICONS.get(state, ICONS[UNKNOWN])
    return Text(symbol, style=f"bold {colour}")


class CheckList(Static):
    """Rows of ✓/✗/! with a detail and what to do about it."""

    DEFAULT_CSS = "CheckList { height: auto; margin: 0 0 1 0; }"

    def show(self, checks: list[Check]) -> None:
        table = Table.grid(padding=(0, 1))
        table.add_column(width=1)
        table.add_column(style="bold", no_wrap=True)
        table.add_column(style="grey70")
        table.add_column(style="yellow")
        for c in checks:
            table.add_row(icon(c.state), c.title, c.detail, c.fix)
        self.update(table)


class Page(VerticalScroll):
    """A page of the manager. The app calls update_view() whenever what it
    knows changes; actions run commands in the page's CommandPanel."""

    TITLE = ""
    DEFAULT_CSS = """
    Page { padding: 0 1; }
    Page .intro { color: $text-muted; margin: 0 0 1 0; }
    Page .heading { text-style: bold; color: $accent; margin: 1 0 0 0; }
    Page .buttons { height: auto; margin: 0 0 1 0; }
    Page .buttons Button { margin: 0 1 0 0; }
    Page .form { height: auto; }
    Page .row { height: auto; }
    Page .row Label { width: 36; padding: 1 1 0 0; }
    Page .row Input, Page .row Select { width: 1fr; }
    """

    @property
    def gx(self) -> GxTouchApp:
        return self.app  # type: ignore[return-value]

    def update_view(self) -> None:
        """Show the app's current state (cheap: no commands)."""

    def on_show(self) -> None:
        self.update_view()


class ConfirmScreen(ModalScreen[bool]):
    DEFAULT_CSS = """
    ConfirmScreen { align: center middle; }
    ConfirmScreen > Vertical { width: 70; height: auto; border: thick $warning; background: $surface; padding: 1 2; }
    ConfirmScreen Label { width: 100%; margin: 0 0 1 0; }
    ConfirmScreen Horizontal { height: auto; align: right middle; }
    ConfirmScreen Button { margin: 0 0 0 1; }
    """
    BINDINGS = [("escape", "dismiss(False)", "Cancel")]

    def __init__(self, question: str, yes: str = "Yes") -> None:
        super().__init__()
        self.question, self.yes = question, yes

    def compose(self) -> ComposeResult:
        with Vertical():
            yield Label(self.question)
            with Horizontal():
                yield Button("Cancel", id="no")
                yield Button(self.yes, id="yes", variant="warning")

    def on_mount(self) -> None:
        self.query_one("#no", Button).focus()

    def on_button_pressed(self, event: Button.Pressed) -> None:
        self.dismiss(event.button.id == "yes")


class CommandPanel(Vertical):
    """Runs a command and shows its output live. One long job runs at a time
    in the whole app (a build, an update, a flash...)."""

    DEFAULT_CSS = """
    CommandPanel { height: auto; border: round $panel; margin: 1 0 0 0; }
    CommandPanel > Horizontal { height: 1; }
    CommandPanel #status { width: 1fr; padding: 0 1; color: $text-muted; }
    CommandPanel #stop { min-width: 8; height: 1; border: none; display: none; }
    CommandPanel.running #stop { display: block; }
    CommandPanel RichLog { height: 20; background: $surface; }
    """

    def __init__(self, *, id: str | None = None) -> None:
        super().__init__(id=id)
        self.proc: asyncio.subprocess.Process | None = None
        self.border_title = "Output"

    def compose(self) -> ComposeResult:
        with Horizontal():
            yield Label("Nothing running", id="status")
            yield Button("Stop", id="stop", variant="error")
        yield RichLog(wrap=True, markup=False, highlight=False, max_lines=5000)

    @property
    def log_view(self) -> RichLog:
        return self.query_one(RichLog)

    def status(self, text: str) -> None:
        self.query_one("#status", Label).update(text)

    def write(self, text: str | Text) -> None:
        self.log_view.write(text)

    async def run(self, argv: list[str], title: str, *, env: dict | None = None,
                  on_line: Callable[[str], None] | None = None) -> int:
        """Run argv, stream its output, return its exit status (-1: not started)."""
        gx = self.app
        if gx.busy:  # type: ignore[attr-defined]
            gx.notify(f"Wait until “{gx.busy}” has finished.", severity="warning")  # type: ignore[attr-defined]
            return -1
        gx.busy = title  # type: ignore[attr-defined]
        self.add_class("running")
        self.write(Text(f"── {title} ──", style="bold"))
        start = time.monotonic()
        progress = ""

        def tick() -> None:
            elapsed = int(time.monotonic() - start)
            self.status(f"{title}: {elapsed // 60}:{elapsed % 60:02d}  {progress}")

        timer = self.set_interval(1, tick)
        tick()
        rc = -1
        try:
            self.proc = await asyncio.create_subprocess_exec(
                *argv, cwd=ROOT, stdin=asyncio.subprocess.DEVNULL, stdout=asyncio.subprocess.PIPE,
                stderr=asyncio.subprocess.STDOUT, start_new_session=True,
                env={**os.environ, **env} if env else None,
            )
            assert self.proc.stdout
            pending = ""
            while chunk := await self.proc.stdout.read(65536):
                pending += chunk.decode(errors="replace")
                # \r rewrites a progress line (dd, curl): show it in the status line.
                *lines, pending = pending.split("\n")
                for line in lines:
                    line = line.rsplit("\r", 1)[-1]
                    self.write(Text.from_ansi(line))
                    if on_line:
                        on_line(line)
                if "\r" in pending:
                    progress = pending.rsplit("\r", 1)[-1].strip()[:80] or progress
            if pending.strip():
                self.write(Text.from_ansi(pending.rsplit("\r", 1)[-1]))
            rc = await self.proc.wait()
        except FileNotFoundError:
            self.write(Text(f"{argv[0]}: not installed", style="red"))
            rc = 127
        finally:
            self.proc = None
            timer.stop()
            gx.busy = None  # type: ignore[attr-defined]
            self.remove_class("running")
        elapsed = int(time.monotonic() - start)
        took = f"{elapsed // 60}:{elapsed % 60:02d}"
        if rc == 0:
            self.status(f"{title}: done ({took})")
            self.write(Text(f"✓ {title}: done", style="green"))
        else:
            self.status(f"{title}: failed ({took})")
            self.write(Text(f"✗ {title}: failed (exit status {rc})", style="red"))
        return rc

    def stop(self) -> None:
        """Stop the running command and everything it started."""
        if self.proc:
            try:
                os.killpg(self.proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass

    def on_button_pressed(self, event: Button.Pressed) -> None:
        if event.button.id == "stop":
            event.stop()
            self.stop()


def run_in_terminal(app: GxTouchApp, argv: list[str], intro: str, cwd=ROOT) -> int:
    """Hand the terminal to a command that asks questions (sudo, the YubiKey
    PIN, flash.sh's confirmation), then come back. Call from the UI thread."""
    if app.busy:
        app.notify(f"Wait until “{app.busy}” has finished.", severity="warning")
        return -1
    with app.suspend():
        print(f"\n\033[1m{intro}\033[0m\n", flush=True)
        try:
            rc = subprocess.call(argv, cwd=cwd)
        except FileNotFoundError:
            print(f"{argv[0]}: not installed")
            rc = 127
        except KeyboardInterrupt:
            rc = 130
        verdict = "Done." if rc == 0 else f"That did not work (exit status {rc})."
        try:
            input(f"\n{verdict} Press Enter to go back to the GX Touch manager. ")
        except (KeyboardInterrupt, EOFError):
            pass
    return rc

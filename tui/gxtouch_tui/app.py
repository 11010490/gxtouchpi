"""The GX Touch manager: from a fresh clone to a display that keeps itself up to date."""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

from textual.app import App, ComposeResult
from textual.binding import Binding
from textual.containers import Horizontal
from textual.widgets import ContentSwitcher, Footer, Header, Label, ListItem, ListView

from . import checks
from .core import Settings
from .pages.build import BuildPage
from .pages.cerbo import CerboPage
from .pages.computer import ComputerPage
from .pages.display import DisplayPage
from .pages.flash import FlashPage
from .pages.guide import GuidePage
from .pages.maintenance import MaintenancePage
from .pages.overview import OverviewPage
from .pages.signing import SigningPage
from .widgets import CommandPanel, ConfirmScreen, Page

PAGES: list[tuple[str, type[Page]]] = [
    ("overview", OverviewPage),
    ("computer", ComputerPage),
    ("cerbo", CerboPage),
    ("build", BuildPage),
    ("flash", FlashPage),
    ("display", DisplayPage),
    ("signing", SigningPage),
    ("maintenance", MaintenancePage),
    ("guide", GuidePage),
]


@dataclass
class AppState:
    """What the probes found; None: not known yet."""

    computer: checks.ComputerState | None = None
    build: checks.BuildState | None = None
    git: checks.GitState | None = None
    pi: checks.PiState | None = None
    publish: dict | None = None
    cerbos: list[checks.Cerbo] | None = None
    venus_latest: str | None = None  # "": could not check
    cve: dict | None = None
    auto_timer: str | None = None
    checking: set[str] = field(default_factory=set)


class GxTouchApp(App):
    TITLE = "GX Touch manager"
    CSS = """
    #nav { width: 24; height: 100%; border-right: tall $panel; background: $boost; }
    #nav > ListItem { padding: 0 1; }
    #pages { width: 1fr; height: 100%; }
    """
    BINDINGS = [
        Binding("q", "quit", "Quit"),
        Binding("r", "refresh", "Refresh"),
        Binding("g", "show('guide')", "Guide"),
        *[Binding(str(i + 1), f"show('{name}')", show=False) for i, (name, _) in enumerate(PAGES)],
    ]

    def __init__(self) -> None:
        super().__init__()
        self.settings = Settings()
        self.state = AppState()
        self.busy: str | None = None  # the long job running, if any

    def compose(self) -> ComposeResult:
        yield Header()
        with Horizontal():
            yield ListView(
                *[ListItem(Label(f"{i + 1} {cls.TITLE}"), id=f"nav-{name}") for i, (name, cls) in enumerate(PAGES)],
                id="nav",
            )
            with ContentSwitcher(id="pages", initial="overview"):
                for name, cls in PAGES:
                    yield cls(id=name)
        yield Footer()

    def on_mount(self) -> None:
        self.refresh_all()
        self.set_interval(30, self.refresh_live)

    async def action_quit(self) -> None:
        if not self.busy:
            self.exit()
            return

        def answer(yes: bool | None) -> None:
            if yes:
                for panel in self.query(CommandPanel):
                    panel.stop()
                self.exit()

        self.push_screen(ConfirmScreen(f"“{self.busy}” is still running. Quitting stops it.", "Stop and quit"),
                         answer)

    # --- Navigation ---------------------------------------------------------

    def action_show(self, name: str) -> None:
        self.query_one("#pages", ContentSwitcher).current = name
        nav = self.query_one("#nav", ListView)
        nav.index = [n for n, _ in PAGES].index(name)

    def on_list_view_highlighted(self, event: ListView.Highlighted) -> None:
        if event.item and event.item.id:
            self.query_one("#pages", ContentSwitcher).current = event.item.id.removeprefix("nav-")

    @property
    def current_page(self) -> str:
        return self.query_one("#pages", ContentSwitcher).current or "overview"

    # --- State -------------------------------------------------------------

    def probe(self, name: str, fn: Callable[[], Any]) -> None:
        """Run fn in a thread and store its result as state.<name>."""
        self.state.checking.add(name)

        def work() -> None:
            value = fn()
            self.call_from_thread(self._store, name, value)

        self.run_worker(work, thread=True, group=name, exclusive=True, exit_on_error=False)

    def _store(self, name: str, value: Any) -> None:
        setattr(self.state, name, value)
        self.state.checking.discard(name)
        self.update_views()

    def update_views(self) -> None:
        for page in self.query(Page):
            page.update_view()

    def refresh_all(self) -> None:
        self.probe("computer", checks.computer)
        self.refresh_build()
        self.refresh_pi()
        self.refresh_publish()
        self.probe("cerbos", checks.discover_cerbos)
        self.probe("venus_latest", checks.newest_venus)
        self.probe("cve", checks.cve_issue)
        self.probe("auto_timer", checks.auto_update_timer)

    def refresh_build(self) -> None:
        self.probe("build", checks.build)
        self.probe("git", checks.git)

    def refresh_pi(self) -> None:
        host = self.settings["pi_host"]
        self.probe("pi", lambda: checks.pi(host))

    def refresh_publish(self) -> None:
        self.probe("publish", checks.publish)

    def refresh_live(self) -> None:
        """Every 30 s: the display's state, unless a long job runs."""
        if not self.busy and "pi" not in self.state.checking:
            self.refresh_pi()

    def action_refresh(self) -> None:
        self.notify("Checking everything again…", timeout=2)
        self.refresh_all()


def main() -> None:
    GxTouchApp().run()

"""Where things stand, step by step from a fresh clone, and what to do next."""

from __future__ import annotations

from rich.table import Table
from rich.text import Text
from textual.app import ComposeResult
from textual.widgets import Button, OptionList, Static
from textual.widgets.option_list import Option

from ..checks import BAD, OK, SIGNERS_FILE, UNKNOWN, WARN, signer_keys
from ..core import read
from ..widgets import Page, icon


class OverviewPage(Page):
    TITLE = "Overview"
    DEFAULT_CSS = """
    OverviewPage #next { border: round $accent; padding: 0 1; height: auto; margin: 0 0 1 0; }
    OverviewPage #steps { height: auto; max-height: 100%; border: none; }
    """
    next_page: str | None = None

    def compose(self) -> ComposeResult:
        yield Static(
            "From a fresh clone to a display that keeps itself up to date. Work down the list: "
            "select a step (arrow keys and Enter, or a click) to open its page. "
            "[b]r[/b] checks everything again.", classes="intro",
        )
        yield Static(id="next")
        yield Button("Open the next step", id="go-next", variant="primary")
        yield OptionList(id="steps")

    def steps(self) -> list[tuple[str, str, str, str]]:
        """(state, step, detail, page) for each step from zero."""
        s = self.gx.state
        out = []

        c = s.computer
        if c is None:
            out.append((UNKNOWN, "This computer is ready", "checking…", "computer"))
        else:
            problems = [x.title for x in c.checks if x.state == BAD]
            out.append((OK if not problems else BAD, "This computer is ready",
                        "Docker, disk, tools, SSH key" if not problems else ", ".join(problems), "computer"))

        p = s.pi
        if p and p.reachable and p.connected:
            out.append((OK, "Cerbo prepared", "the display is connected to it", "cerbo"))
        elif s.cerbos is None:
            out.append((UNKNOWN, "Cerbo prepared", "searching the network…", "cerbo"))
        elif not s.cerbos:
            out.append((WARN, "Cerbo prepared", "no Cerbo found on this network", "cerbo"))
        elif any(x.mqtt_on_lan == 0 for x in s.cerbos):
            out.append((BAD, "Cerbo prepared", "MQTT access is off on the Cerbo", "cerbo"))
        else:
            x = s.cerbos[0]
            out.append((OK, "Cerbo prepared", f"{x.portal_id} at {x.host}, Venus OS {x.venus}", "cerbo"))

        b = s.build
        if b is None:
            out.append((UNKNOWN, "System image built", "checking…", "build"))
        elif not b.image:
            out.append((BAD, "System image built", "not built yet (hours the first time)", "build"))
        elif not b.current:
            out.append((WARN, "System image built", "the sources changed since: build again", "build"))
        else:
            out.append((OK, "System image built", b.built_id, "build"))

        if p is None:
            out.append((UNKNOWN, "Display flashed and on the network", "checking…", "flash"))
            out.append((UNKNOWN, "Display connected to the Cerbo", "", "display"))
        elif not p.reachable:
            out.append((BAD, "Display flashed and on the network", f"{p.host}: {p.problem}", "flash"))
            out.append((UNKNOWN, "Display connected to the Cerbo", "display not reachable", "display"))
        else:
            out.append((OK, "Display flashed and on the network", f"{p.host}, slot {p.status.get('slot', '?')}",
                        "display"))
            out.append((OK if p.connected else BAD, "Display connected to the Cerbo",
                        p.bridge.get("portalId", "") if p.connected else p.bridge.get("error", "not connected"),
                        "display" if p.connected else "cerbo"))

        pub = s.publish
        source_keys = signer_keys(read(SIGNERS_FILE))
        if pub is None:
            out.append((UNKNOWN, "Display updates itself", "checking…", "signing"))
        elif not source_keys:
            out.append((OK, "Display updates itself", "off: updates only come from this computer (your choice)",
                        "signing"))
        elif pub.get("repo_mine") == "no":
            owner = pub.get("repo", "").split("/")[0]
            out.append((OK, "Display updates itself",
                        f"with {owner}'s signed updates (your own instead: Signing page)", "signing"))
        else:
            if pub.get("key") == "yes" and pub.get("key_in_sources") == "yes":
                out.append((OK, "YubiKey signing key", "set up", "signing"))
            elif pub.get("key") != "yes":
                out.append((WARN, "YubiKey signing key", "the sources trust a key that is not on this computer: "
                            "the project author's, or yours from another computer", "signing"))
            else:
                out.append((BAD, "YubiKey signing key", "not trusted by the sources", "signing"))
            if pub.get("github") != "yes":
                out.append((WARN, "Updates project on GitHub", "log in to GitHub first", "computer"))
            elif pub.get("repo_exists") == "yes":
                out.append((OK, "Updates project on GitHub", pub.get("repo", ""), "signing"))
            else:
                out.append((BAD, "Updates project on GitHub", "not created yet", "signing"))

        if source_keys:
            if not (p and p.reachable):
                out.append((UNKNOWN, "Display accepts the signed updates", "display not reachable", "signing"))
            elif source_keys <= signer_keys(p.signers):
                out.append((OK, "Display accepts the signed updates", "it fetches them by itself", "signing"))
            else:
                out.append((BAD, "Display accepts the signed updates",
                            "install a build with the keys in update-signers (Display page)", "signing"))

        if p and p.reachable and p.bridge.get("venusVersion"):
            shown, cerbo = p.gui.get("VENUS_RELEASE", "?"), p.bridge["venusVersion"]
            out.append((OK if shown == cerbo else WARN, "Display runs the Cerbo's Venus OS",
                        cerbo if shown == cerbo else f"display {shown}, Cerbo {cerbo}", "maintenance"))
        else:
            out.append((UNKNOWN, "Display runs the Cerbo's Venus OS", "needs the display connected", "maintenance"))

        if s.venus_latest is None or b is None:
            out.append((UNKNOWN, "Build follows the newest Venus OS", "checking…", "maintenance"))
        elif not s.venus_latest:
            out.append((UNKNOWN, "Build follows the newest Venus OS", "could not check (offline?)", "maintenance"))
        elif s.venus_latest == b.source_venus:
            out.append((OK, "Build follows the newest Venus OS", s.venus_latest, "maintenance"))
        else:
            out.append((WARN, "Build follows the newest Venus OS",
                        f"{s.venus_latest} is out; the build has {b.source_venus}", "maintenance"))
        return out

    def update_view(self) -> None:
        steps = self.steps()
        options = self.query_one("#steps", OptionList)
        highlighted = options.highlighted
        options.clear_options()
        for n, (state, title, detail, page) in enumerate(steps, 1):
            row = Table.grid(padding=(0, 1))
            row.add_column(width=2)
            row.add_column(width=2)
            row.add_column(width=36, style="bold")
            row.add_column(style="grey70")
            row.add_row(Text(str(n), style="grey50"), icon(state), title, detail)
            options.add_option(Option(row, id=f"{n}:{page}"))
        if highlighted is not None and highlighted < len(steps):
            options.highlighted = highlighted

        todo = next((x for x in steps if x[0] == BAD), None) or next((x for x in steps if x[0] == WARN), None)
        self.next_page = todo[3] if todo else None
        box = self.query_one("#next", Static)
        button = self.query_one("#go-next", Button)
        if todo:
            box.update(Text.assemble(("Next: ", "bold"), (todo[1], "bold yellow"), f" — {todo[2]}"))
            button.display = True
        elif any(x[0] == UNKNOWN for x in steps) and self.gx.state.checking:
            box.update(Text("Checking…", style="grey70"))
            button.display = False
        else:
            box.update(Text("All set: the display is up to date and fetches your signed updates by itself.",
                            style="bold green"))
            button.display = False

    def on_option_list_option_selected(self, event: OptionList.OptionSelected) -> None:
        self.gx.action_show(str(event.option.id).split(":", 1)[1])

    def on_button_pressed(self, event: Button.Pressed) -> None:
        if event.button.id == "go-next" and self.next_page:
            self.gx.action_show(self.next_page)

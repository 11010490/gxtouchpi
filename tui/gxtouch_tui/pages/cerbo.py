"""The Cerbo GX: what to turn on, finding it, and the display's connection to it."""

from __future__ import annotations

from rich.text import Text
from textual import work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, DataTable, Markdown, Static

from ..checks import BAD, OK, UNKNOWN, WARN, Check, discover_cerbos, port_open
from ..widgets import CheckList, Page

SETUP = """\
On the Cerbo's own screen, or its Remote Console in VRM:

1. **Settings → Integrations → MQTT Access**: On.
2. **Settings → General → Access & Security → Local network security profile**:
   note its password (the Flash page asks for it). With "Unsecured" there is none.
3. Optional: **Settings → VRM** shows its portal ID, which ties the display to
   this Cerbo (picked automatically below).

The display finds the Cerbo on the local network by itself, as Victron's own
devices do. Both need to be on the same network.
"""


class CerboPage(Page):
    TITLE = "Cerbo"
    DEFAULT_CSS = "CerboPage DataTable { height: auto; max-height: 10; margin: 0 0 1 0; }"
    search_note = True  # the result line shows the search's state, not a connection test

    def compose(self) -> ComposeResult:
        yield Markdown(SETUP)
        yield Static("Cerbos on this network", classes="heading")
        yield DataTable(id="found", cursor_type="row", zebra_stripes=True)
        with Horizontal(classes="buttons"):
            yield Button("Search again", id="search")
            yield Button("Use this Cerbo", id="use", variant="primary")
            yield Button("Test the connection", id="test")
        yield Static(id="result")
        yield Static("The display's connection", classes="heading")
        yield CheckList(id="display")

    def on_mount(self) -> None:
        table = self.query_one("#found", DataTable)
        table.add_columns("Address", "Portal ID", "Venus OS", "MQTT access", "")

    def selected(self):
        cerbos = self.gx.state.cerbos or []
        row = self.query_one("#found", DataTable).cursor_row
        return cerbos[row] if 0 <= row < len(cerbos) else None

    def update_view(self) -> None:
        s = self.gx.state
        table = self.query_one("#found", DataTable)
        table.clear()
        chosen = self.gx.settings.get("CERBO_PORTAL_ID", "")
        result = self.query_one("#result", Static)
        if s.cerbos is None:
            result.update(Text("Searching…", style="grey70"))
            self.search_note = True
        elif not s.cerbos:
            result.update(Text("No Cerbo answered. Is it on, on the same network as this computer? "
                               "The display finds it the same way.", style="yellow"))
            self.search_note = True
        elif self.search_note:
            result.update("")  # keeps a connection test's result otherwise
            self.search_note = False
        for c in s.cerbos or []:
            mqtt = Text(c.mqtt_text, style="green" if c.mqtt_on_lan == 1 else "red" if c.mqtt_on_lan == 0 else "")
            table.add_row(c.host, c.portal_id, c.venus, mqtt, "← chosen" if c.portal_id == chosen else "")
        self.query_one("#use", Button).disabled = not s.cerbos
        self.query_one("#test", Button).disabled = not s.cerbos

        p = s.pi
        if p is None:
            rows = [Check("Display", UNKNOWN, "checking…")]
        elif not p.reachable:
            rows = [Check("Display", UNKNOWN, f"{p.host}: {p.problem}")]
        elif p.connected:
            b = p.bridge
            rows = [Check("Connected", OK, f"{b.get('portalId', '')} at {b.get('cerboHost', '')}",
                          b.get("endpoint", ""))]
        else:
            error = p.bridge.get("error", "")
            fix = ("check CERBO_PASSWORD (Flash page: only change settings) and MQTT access"
                   if "auth" in error.lower() or "password" in error.lower() or "not authorized" in error.lower()
                   else "is the Cerbo on? (Display page: logs)")
            rows = [Check("Not connected", BAD, error or "no Cerbo found", fix)]
        if p and p.reachable and p.bridge.get("venusVersion"):
            shown = p.gui.get("VENUS_RELEASE", "")
            same = shown == p.bridge["venusVersion"]
            rows.append(Check("Venus OS", OK if same else WARN, f"Cerbo {p.bridge['venusVersion']}, display {shown}",
                              "" if same else "update the display (Maintenance page)"))
        self.query_one("#display", CheckList).show(rows)

    def on_button_pressed(self, event: Button.Pressed) -> None:
        cerbo = self.selected()
        match event.button.id:
            case "search":
                self.gx.state.cerbos = None
                self.update_view()
                self.gx.probe("cerbos", discover_cerbos)
            case "use" if cerbo:
                self.gx.settings["CERBO_PORTAL_ID"] = cerbo.portal_id
                self.gx.settings["CERBO_HOST"] = ""
                self.gx.settings.save()
                self.notify(f"The Flash page will tie the display to {cerbo.portal_id}.")
                self.update_view()
            case "test" if cerbo:
                self.test(cerbo.host, cerbo.mqtt_on_lan)

    @work(thread=True, exclusive=True, group="cerbo-test")
    def test(self, host: str, mqtt_on_lan: int) -> None:
        self.app.call_from_thread(self.query_one("#result", Static).update,
                                  Text(f"Testing {host}…", style="grey70"))
        tls, plain = port_open(host, 8883), port_open(host, 1883)
        if tls:
            text = Text(f"✓ {host} answers on MQTT with TLS (port 8883): the display can connect.", style="green")
        elif plain:
            text = Text(f"! {host} answers only on plain MQTT (1883). Works with CERBO_MQTT_TLS=auto or off; "
                        "TLS is safer (Venus OS 3.x has it).", style="yellow")
        elif mqtt_on_lan == 0:
            text = Text(f"✗ {host}: MQTT access is off. Turn it on (step 1 above).", style="red")
        else:
            text = Text(f"✗ {host} does not answer on MQTT (8883 or 1883). Is MQTT access on?", style="red")
        self.app.call_from_thread(self.query_one("#result", Static).update, text)

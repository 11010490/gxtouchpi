"""The Cerbo GX: what to turn on, finding it, and the display's connection to it."""

from __future__ import annotations

from rich.text import Text
from textual import work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, DataTable, Markdown, Static

from ..checks import BAD, OK, UNKNOWN, WARN, Check, discover_cerbos, port_open
from ..core import ssh_argv
from ..widgets import CheckList, CommandPanel, ConfirmScreen, Page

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

PAIRING = """\
Instead of the Cerbo's password, the display can have a login of its own
(Venus OS 3.80 or later). Pairing gives it one. Then:

- the Cerbo password doesn't need to stay on the display's SD card;
- on the Cerbo you can set **Settings → Integrations → MQTT Access** to
  **Paired devices only**, so the password no longer works for MQTT at all;
- **Settings → Integrations → MQTT Devices → Unpair** locks a lost or stolen
  display out, without changing any password.
"""

PAIR_QUESTION = (
    "Pair the display with the Cerbo? The display switches the Cerbo's pairing mode on for 2 minutes and "
    "gets a login of its own. The screen reconnects for a few seconds.\n\n"
    "If the display can't log in now (for example MQTT Access is already \"Paired devices only\"), switch "
    "pairing mode on yourself within 2 minutes: on the Cerbo, Settings → Integrations → MQTT Devices → "
    "Pairing mode."
)
REMOVE_PASSWORD_QUESTION = (
    "Remove the Cerbo password from the display's SD card? The display keeps working with its own login.\n\n"
    "Old copies of the password may still be readable in unused parts of the card. If the card could get "
    "into the wrong hands, also change the Cerbo's password. When you flash new settings later, leave the "
    "Cerbo password empty."
)
FORGET_QUESTION = (
    "Forget the pairing? The display removes its login on the Cerbo too, and goes back to the Cerbo "
    "password on its SD card."
)
FORGET_WITHOUT_PASSWORD = (
    "Forget the pairing? The SD card has no Cerbo password any more, so:\n\n"
    "- the display won't connect until you pair it again, or put the password back (Flash page, only "
    "change settings);\n"
    "- it can't remove its login on the Cerbo (the Cerbo doesn't let a paired device do that): press Unpair "
    "for it there, under Settings → Integrations → MQTT Devices."
)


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
        yield Static("How the display logs in", classes="heading")
        yield Markdown(PAIRING)
        yield CheckList(id="login")
        with Horizontal(classes="buttons"):
            yield Button("Pair with the Cerbo", id="pair", variant="primary")
            yield Button("Remove the Cerbo password from the SD card", id="remove-password")
            yield Button("Forget the pairing", id="unpair", variant="warning")
        yield CommandPanel()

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
            if "pairing was removed" in error:
                fix = "pair it again below, or forget the pairing"
            elif "auth" in error.lower() or "password" in error.lower() or "not authorized" in error.lower():
                fix = "check CERBO_PASSWORD (Flash page: only change settings) and MQTT access"
            else:
                fix = "is the Cerbo on? (Display page: logs)"
            rows = [Check("Not connected", BAD, error or "no Cerbo found", fix)]
        if p and p.reachable and p.bridge.get("venusVersion"):
            shown = p.gui.get("VENUS_RELEASE", "")
            same = shown == p.bridge["venusVersion"]
            rows.append(Check("Venus OS", OK if same else WARN, f"Cerbo {p.bridge['venusVersion']}, display {shown}",
                              "" if same else "update the display (Maintenance page)"))
        self.query_one("#display", CheckList).show(rows)
        self.show_login(p)

    def show_login(self, p) -> None:
        reachable = bool(p and p.reachable)
        can_pair = reachable and bool(p.pairing)
        paired = can_pair and bool(p.paired_as)
        revoked = False
        if not reachable:
            rows = [Check("Login", UNKNOWN, "the display isn't reachable")]
        elif not can_pair:
            rows = [Check("Login", UNKNOWN, "this display's build can't pair yet",
                          "install a newer build (Display page)")]
        elif paired:
            revoked = "pairing was removed" in p.bridge.get("error", "")
            rows = [Check("Login", BAD, f"its own: {p.paired_as}, but the Cerbo no longer accepts it",
                          "pair again below, or forget the pairing") if revoked else
                    Check("Login", OK, f"its own: {p.paired_as}",
                          "the Cerbo lists it under Settings → Integrations → MQTT Devices")]
            rows.append(Check("Cerbo password on the SD card", WARN, "still there, not needed any more",
                              "remove it below") if p.password_on_card else
                        Check("Cerbo password on the SD card", OK, "not on the card"))
        elif p.password_on_card:
            rows = [Check("Login", OK, "the Cerbo's password", "pair below to give the display its own login")]
        else:
            rows = [Check("Login", WARN, "no password and no pairing",
                          "fine if the Cerbo's security profile is \"Unsecured\"; otherwise pair below")]
        self.query_one("#login", CheckList).show(rows)
        # Pairing again replaces a login the Cerbo no longer accepts.
        self.query_one("#pair", Button).display = can_pair and (not paired or revoked)
        self.query_one("#remove-password", Button).display = paired and p.password_on_card
        self.query_one("#unpair", Button).display = paired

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
            case "pair":
                self.app.push_screen(ConfirmScreen(PAIR_QUESTION, "Pair"),
                                     lambda yes: yes and self.remote("gxtouch-pair", "Pair with the Cerbo"))
            case "remove-password":
                self.app.push_screen(
                    ConfirmScreen(REMOVE_PASSWORD_QUESTION, "Remove"),
                    lambda yes: yes and self.remote("gxtouch-pair --remove-password", "Remove the Cerbo password"))
            case "unpair":
                p = self.gx.state.pi
                question = FORGET_QUESTION if p and p.password_on_card else FORGET_WITHOUT_PASSWORD
                self.app.push_screen(ConfirmScreen(question, "Forget"),
                                     lambda yes: yes and self.remote("gxtouch-pair --forget", "Forget the pairing"))

    @work(group="cerbo-pair")
    async def remote(self, command: str, title: str) -> None:
        await self.query_one(CommandPanel).run(ssh_argv(self.gx.settings["pi_host"], command), title)
        self.gx.refresh_pi()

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

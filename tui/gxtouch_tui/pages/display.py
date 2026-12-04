"""The display (the Pi): its state, updates over the network, logs, restarts."""

from __future__ import annotations

from textual import on, work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Checkbox, Input, Label, Static

from ..checks import BAD, OK, UNKNOWN, WARN, Check
from ..core import run, ssh_argv
from ..widgets import CheckList, CommandPanel, ConfirmScreen, Page, run_in_terminal

FETCH_NOW = (
    "journalctl -u gxtouch-fetch-update -f -n 0 -o cat --no-pager & J=$!; "
    "systemctl start gxtouch-fetch-update; rc=$?; sleep 1; kill $J; exit $rc"
)
LOGS = "journalctl -b -u gxtouch-bridge -u gxtouch-gui -u gxtouch-gui-watchdog -n 150 -o short --no-pager"
UPDATE_LOG = (
    "journalctl -u gxtouch-fetch-update -u gxtouch-slot-check -n 60 -o short --no-pager; "
    "if [ -f /data/log/failed-update.log ]; then echo; echo '== last rolled-back update: /data/log/failed-update.log'; "
    "ls -l /data/log/failed-update.log; fi"
)


def duration(seconds: float) -> str:
    minutes = int(seconds // 60)
    if minutes < 60:
        return f"{minutes} min"
    if minutes < 48 * 60:
        return f"{minutes // 60} h {minutes % 60} min"
    return f"{minutes // 1440} days"


class DisplayPage(Page):
    TITLE = "Display"

    def compose(self) -> ComposeResult:
        yield Static(
            "The display (the Pi behind the GX Touch), over the network. It refreshes every 30 seconds.",
            classes="intro",
        )
        with Horizontal(classes="row"):
            yield Label("Network name or address")
            yield Input(id="host")
            yield Button("Use", id="use-host")
        yield CheckList(id="state")
        with Horizontal(classes="buttons"):
            yield Button("Install this build now", id="update", variant="primary")
            yield Button("Check for a published update now", id="fetch")
        yield Checkbox("Also when the display isn't connected to the Cerbo, or the build was rolled back before",
                       id="force")
        with Horizontal(classes="buttons"):
            yield Button("Status", id="status")
            yield Button("Logs", id="logs")
            yield Button("Update log", id="update-log")
            yield Button("Open a shell", id="shell")
        with Horizontal(classes="buttons"):
            yield Button("Restart the screen (gui-v2)", id="restart-gui", variant="warning")
            yield Button("Restart the display", id="reboot", variant="warning")
            yield Button("Forget its old SSH host key", id="forget-key", variant="error")
        yield CommandPanel()

    def on_mount(self) -> None:
        self.query_one("#host", Input).value = self.gx.settings["pi_host"]

    @property
    def host(self) -> str:
        return self.gx.settings["pi_host"]

    def update_view(self) -> None:
        p = self.gx.state.pi
        rows: list[Check]
        if p is None:
            rows = [Check("Display", UNKNOWN, f"looking for {self.host}…")]
        elif not p.reachable:
            fix = {
                "host key changed (display reflashed?)": "Forget its old SSH host key (below), if you reflashed it",
                "not found on the network": "is it on? Or give its IP address from your router",
                "refuses this computer's SSH key": "flash it with this computer's SSH key (Flash page)",
            }.get(p.problem, "is it on and on the network?")
            rows = [Check("Display", BAD, f"{p.host}: {p.problem}", fix)]
        else:
            st, b = p.status, p.bridge
            rows = [Check("Display", OK, f"{p.host}, up {duration(p.uptime)}")]
            if st.get("slot"):
                rows.append(Check("System", OK, f"build {st.get('build', '?')} in slot {st['slot']}"))
                if st.get("GXTOUCH_TRIAL"):
                    rows.append(Check("New system on trial", WARN, f"slot {st['GXTOUCH_TRIAL']}",
                                      "it is kept once it runs connected to the Cerbo"))
                if st.get("GXTOUCH_FAILED_BUILD"):
                    rows.append(Check("Rolled back", WARN, f"build {st['GXTOUCH_FAILED_BUILD']} did not work",
                                      "Update log shows why"))
            else:
                rows.append(Check("System", WARN, "an image from before network updates", "flash it once by cable"))
            rows.append(Check("Screen (gui-v2)", OK if st.get("gui") == "active" else BAD,
                              f"gui-v2 {p.gui.get('GUI_V2_VERSION', '?')} for Venus OS {p.gui.get('VENUS_RELEASE', '?')}"
                              if st.get("gui") == "active" else "not running", "" if st.get("gui") == "active"
                              else "is the GX Touch connected? Logs"))
            if p.connected:
                rows.append(Check("Cerbo", OK, f"{b.get('portalId', '')} at {b.get('cerboHost', '')}, "
                                               f"Venus OS {b.get('venusVersion', '?')}"))
            else:
                rows.append(Check("Cerbo", BAD, b.get("error", "not connected"), "Cerbo page"))
            if p.fetch_timer:
                rows.append(Check("Fetches your updates", OK if p.fetch_timer == "active" else WARN,
                                  "hourly" + (f"; last: {p.fetch_last}" if p.fetch_last else ""),
                                  "" if p.fetch_timer == "active" else "the hourly check is off"))
            if p.power:
                power = [line.strip() for line in p.power.splitlines() if line.strip()]
                low = any("LOW" in line or "throttl" in line.lower() for line in power)
                rows.append(Check("Power", WARN if low else OK, "; ".join(power[:3]),
                                  "use a stronger supply" if low else ""))
        self.query_one("#state", CheckList).show(rows)
        reachable = bool(p and p.reachable)
        for button in ("fetch", "status", "logs", "update-log", "shell", "restart-gui", "reboot"):
            self.query_one(f"#{button}", Button).disabled = not reachable
        b = self.gx.state.build
        self.query_one("#update", Button).disabled = not (reachable and b and b.image)
        self.query_one("#forget-key", Button).display = bool(p and "host key changed" in p.problem)

    @on(Input.Submitted, "#host")
    def host_submitted(self) -> None:
        self.use_host()

    def use_host(self) -> None:
        host = self.query_one("#host", Input).value.strip()
        if host:
            self.gx.settings["pi_host"] = host
            self.gx.settings.save()
            self.gx.state.pi = None
            self.update_view()
            self.gx.refresh_pi()

    def on_button_pressed(self, event: Button.Pressed) -> None:
        match event.button.id:
            case "use-host":
                self.use_host()
            case "update":
                self.app.push_screen(
                    ConfirmScreen("Install this computer's build on the display? It restarts once, and goes "
                                  "back to the current system by itself if the new one does not work.", "Install"),
                    lambda yes: yes and self.update_pi())
            case "fetch":
                self.app.push_screen(
                    ConfirmScreen("Let the display look for a newer published update now? If it finds one, it "
                                  "installs it and restarts.", "Check now"),
                    lambda yes: yes and self.remote(FETCH_NOW, "Update check"))
            case "status":
                self.remote("gxtouch-status", "Status")
            case "logs":
                self.remote(LOGS, "Logs")
            case "update-log":
                self.remote(UPDATE_LOG, "Update log")
            case "shell":
                run_in_terminal(self.gx, ssh_argv(self.host),
                                f"A shell on the display ({self.host}). Type exit to come back.")
            case "restart-gui":
                self.app.push_screen(ConfirmScreen("Restart gui-v2? The screen goes dark for a few seconds.",
                                                   "Restart"),
                                     lambda yes: yes and self.remote("systemctl restart gxtouch-gui", "Restart gui-v2"))
            case "reboot":
                self.app.push_screen(ConfirmScreen("Restart the display? It is back in about 30 seconds.", "Restart"),
                                     lambda yes: yes and self.remote("systemctl reboot", "Restart"))
            case "forget-key":
                self.app.push_screen(
                    ConfirmScreen(f"Forget the SSH host key recorded for {self.host}? Only do this if you "
                                  "reflashed the display (or replaced it); otherwise something else may be "
                                  "answering at its address.", "Forget"),
                    lambda yes: yes and self.forget_key())

    @work(group="display")
    async def update_pi(self) -> None:
        argv = ["scripts/update-pi.sh", "--host", self.host]
        if self.query_one("#force", Checkbox).value:
            argv.append("--force")
        await self.query_one(CommandPanel).run(argv, "Install on the display")
        self.gx.refresh_pi()

    @work(group="display")
    async def remote(self, command: str, title: str) -> None:
        await self.query_one(CommandPanel).run(ssh_argv(self.host, command), title)
        self.set_timer(5, self.gx.refresh_pi)

    def forget_key(self) -> None:
        r = run(["ssh-keygen", "-R", self.host])
        self.notify(r.out.strip().splitlines()[0] if r.out.strip() else "Forgotten.")
        self.gx.refresh_pi()

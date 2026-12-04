"""Keeping up: new Venus OS releases, git, the vulnerability report."""

from __future__ import annotations

import re

from textual import work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Input, Label, Static

from ..checks import OK, UNKNOWN, WARN, Check, auto_update_timer, cve_issue
from ..widgets import CheckList, CommandPanel, ConfirmScreen, Page

MKS = "br2-external/package/venus-gui-v2/venus-gui-v2.mk br2-external/package/venus-ui-fonts/venus-ui-fonts.mk"
COMMIT_VERSION = (
    f"if git diff --quiet -- {MKS}; then echo 'Already on that release.'; else "
    "rel=$(sed -n 's/^VENUS_GUI_V2_VENUS_RELEASE = //p' br2-external/package/venus-gui-v2/venus-gui-v2.mk); "
    f"git commit -q -m \"venus-gui-v2: follow Venus OS $rel\" -- {MKS} && echo \"Saved in git: Venus OS $rel\"; fi"
)


class MaintenancePage(Page):
    TITLE = "Maintenance"

    def compose(self) -> ComposeResult:
        yield Static(
            "The display should run the same Venus OS release as the Cerbo, which updates itself. "
            "When a new release is out: follow it, build, then install (at home) or publish (anywhere).",
            classes="intro",
        )
        yield Static("Venus OS", classes="heading")
        yield CheckList(id="versions")
        with Horizontal(classes="row"):
            yield Label("Release (empty: the newest)")
            yield Input(id="release", placeholder="e.g. v3.90", restrict=r"[v0-9.~a-z]*", max_length=16)
        with Horizontal(classes="buttons"):
            yield Button("Follow, build and install", id="all", variant="primary")
            yield Button("Only follow the release", id="follow")
        yield Static("Sources", classes="heading")
        yield CheckList(id="git")
        with Horizontal(classes="buttons"):
            yield Button("Push to GitHub", id="push")
        yield Static("Vulnerability report", classes="heading")
        yield CheckList(id="cve")
        with Horizontal(classes="buttons"):
            yield Button("Show the report", id="cve-show")
            yield Button("Check again on GitHub now", id="cve-run")
        yield Static("Optional: checking hourly on this computer", classes="heading")
        yield Static(
            "Off unless you turn it on. While this computer is on and plugged in, scripts/auto-update.sh then "
            "follows new releases, builds, installs on the display when it is in reach, and reminds you (once "
            "per build) to publish.", classes="intro",
        )
        yield CheckList(id="timer")
        with Horizontal(classes="buttons"):
            yield Button("Turn it on", id="timer-on")
            yield Button("Turn it off", id="timer-off")
        yield CommandPanel()

    def update_view(self) -> None:
        s = self.gx.state
        b, p = s.build, s.pi
        newest = s.venus_latest
        cerbo = (p.bridge.get("venusVersion") if p and p.reachable else "") or (
            s.cerbos[0].venus if s.cerbos else "")
        rows = [
            Check("Newest release", UNKNOWN if newest is None else OK if newest else WARN,
                  "checking…" if newest is None else newest or "could not check (offline?)"),
            Check("The Cerbo runs", OK if cerbo else UNKNOWN, cerbo or "not known (Cerbo page)"),
        ]
        if b:
            rows.append(Check("The sources follow", OK if not newest or b.source_venus == newest else WARN,
                              f"{b.source_venus} (gui-v2 {b.source_gui})",
                              "" if not newest or b.source_venus == newest else f"follow {newest}"))
            rows.append(Check("The built image has", OK if b.built_venus == b.source_venus else WARN,
                              b.built_venus or "nothing built", "" if b.built_venus == b.source_venus else "build"))
        if p and p.reachable:
            shown = p.gui.get("VENUS_RELEASE", "?")
            rows.append(Check("The display runs", OK if not cerbo or shown == cerbo else WARN, shown,
                              "" if not cerbo or shown == cerbo else "install or publish the new build"))
        self.query_one("#versions", CheckList).show(rows)

        g = s.git
        if g:
            git_rows = [Check("Branch", OK if g.branch == "main" else WARN, g.branch or "detached",
                              "" if g.branch == "main" else "updates are only published from main")]
            git_rows.append(Check("Uncommitted changes", OK if not g.changes else WARN,
                                  "none" if not g.changes else ", ".join(line[3:] for line in g.changes[:4])
                                  + (" …" if len(g.changes) > 4 else "")))
            if g.has_upstream:
                git_rows.append(Check("On GitHub", OK if not g.unpushed else WARN,
                                      "up to date" if not g.unpushed else f"{g.unpushed} commit(s) not pushed"))
            self.query_one("#git", CheckList).show(git_rows)
            self.query_one("#push", Button).disabled = not g.unpushed

        if s.cve:
            self.query_one("#cve", CheckList).show([Check(f"#{s.cve['number']}", OK, s.cve["title"],
                                                          f"updated {s.cve['updatedAt'][:10]}")])
        else:
            self.query_one("#cve", CheckList).show([Check("Report", UNKNOWN, "none open on GitHub yet",
                                                          "Check again on GitHub now (monthly by itself)")])
        self.query_one("#cve-show", Button).disabled = not s.cve

        timer = s.auto_timer
        self.query_one("#timer", CheckList).show([Check(
            "Hourly check", UNKNOWN if timer is None else OK if timer == "enabled" else WARN,
            {"enabled": "on", None: "checking…"}.get(timer, "off"))])
        self.query_one("#timer-on", Button).display = timer != "enabled"
        self.query_one("#timer-off", Button).display = timer == "enabled"

    def on_button_pressed(self, event: Button.Pressed) -> None:
        release = self.query_one("#release", Input).value.strip()
        if release and not re.fullmatch(r"v\d+(\.\d+)*(~\d+)?", release):
            self.notify("A release looks like v3.90", severity="error")
            return
        match event.button.id:
            case "follow":
                self.follow(release, build=False)
            case "all":
                self.app.push_screen(
                    ConfirmScreen("Follow the release, build (about 15 minutes for a new gui-v2), then install it "
                                  "on the display if it is in reach? The display restarts once.", "Go"),
                    lambda yes: yes and self.follow(release, build=True))
            case "push":
                self.job(["git", "push"], "Push to GitHub")
            case "cve-show" if self.gx.state.cve:
                self.job(["gh", "issue", "view", str(self.gx.state.cve["number"])], "Vulnerability report")
            case "cve-run":
                self.job(["gh", "workflow", "run", "cve-report.yml"], "Start the vulnerability check")
            case "timer-on":
                self.job(["scripts/auto-update.sh", "--install"], "Turn on the hourly check")
            case "timer-off":
                self.job(["scripts/auto-update.sh", "--uninstall"], "Turn off the hourly check")

    @work(group="maintenance")
    async def job(self, argv: list[str], title: str) -> None:
        await self.query_one(CommandPanel).run(argv, title)
        self.gx.probe("auto_timer", auto_update_timer)
        self.gx.probe("cve", cve_issue)
        self.gx.refresh_build()

    @work(group="maintenance")
    async def follow(self, release: str, build: bool) -> None:
        panel = self.query_one(CommandPanel)
        steps = [
            (["scripts/venus-gui-version.sh", *([release] if release else [])], "Follow the release"),
            (["sh", "-c", COMMIT_VERSION], "Save it in git"),
        ]
        if build:
            steps.append((["scripts/build.sh"], "Build"))
        env = {"GXTOUCH_JOBS": self.gx.settings["jobs"], "GXTOUCH_MEMORY": self.gx.settings["memory"]}
        for argv, title in steps:
            if await panel.run(argv, title, env=env) != 0:
                self.gx.refresh_build()
                return
        self.gx.refresh_build()
        if not build:
            self.notify("Now build it (Build page), or use “Follow, build and install”.", timeout=10)
            return
        p = self.gx.state.pi
        if p and p.reachable and p.connected:
            await panel.run(["scripts/update-pi.sh", "--host", self.gx.settings["pi_host"]], "Install on the display")
            self.gx.refresh_pi()
        else:
            self.notify("Built. The display is not in reach: publish the build (Signing page) and it installs it "
                        "by itself within an hour.", timeout=20)
        self.gx.refresh_publish()

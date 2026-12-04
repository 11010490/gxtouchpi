"""This computer: what the build, flashing and publishing need."""

from __future__ import annotations

import getpass
import shutil
from pathlib import Path

from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Static

from ..widgets import CheckList, Page, run_in_terminal


class ComputerPage(Page):
    TITLE = "Computer"

    def compose(self) -> ComposeResult:
        yield Static(
            "The build runs in Docker on this computer (a Linux PC with about 30 GB free). "
            "Flashing needs a USB cable and sudo; publishing updates needs a GitHub login.",
            classes="intro",
        )
        yield CheckList(id="checks")
        with Horizontal(classes="buttons"):
            yield Button("Install missing packages", id="install", variant="primary")
            yield Button("Allow Docker for my user", id="docker-group")
            yield Button("Create an SSH key", id="ssh-key")
            yield Button("Log in to GitHub", id="gh-login")
            yield Button("Check again", id="recheck")
        yield Static(id="notes", classes="intro")

    def update_view(self) -> None:
        state = self.gx.state.computer
        checks = self.query_one("#checks", CheckList)
        if state is None:
            checks.update("Checking this computer…")
            return
        checks.show(state.checks)
        titles = {c.title for c in state.checks}
        has_apt = bool(shutil.which("apt-get"))
        self.query_one("#install", Button).display = bool(state.apt_missing) and has_apt
        self.query_one("#docker-group", Button).display = "Docker not allowed for you" in titles
        self.query_one("#ssh-key", Button).display = not state.ssh_keys
        self.query_one("#gh-login", Button).display = bool(shutil.which("gh")) and not state.gh_ready
        notes = []
        if state.apt_missing and not has_apt:
            notes.append(f"Install with your package manager: {' '.join(sorted(set(state.apt_missing)))}")
        if "gh" in state.apt_missing:
            notes.append("gh (GitHub's command line tool) is only needed to publish updates for the display.")
        self.query_one("#notes", Static).update("\n".join(notes))

    def on_button_pressed(self, event: Button.Pressed) -> None:
        state = self.gx.state.computer
        match event.button.id:
            case "install" if state:
                packages = sorted(set(state.apt_missing))
                run_in_terminal(self.gx, ["sudo", "apt-get", "install", "-y", *packages],
                                f"Installing {' '.join(packages)} (sudo asks for your password)")
            case "docker-group":
                if run_in_terminal(self.gx, ["sudo", "usermod", "-aG", "docker", getpass.getuser()],
                                   "Allowing your user to run Docker (sudo asks for your password)") == 0:
                    self.notify("Log out and back in (or restart) for this to take effect.", timeout=15)
            case "ssh-key":
                key = Path.home() / ".ssh" / "id_ed25519"
                run_in_terminal(self.gx, ["ssh-keygen", "-t", "ed25519", "-f", str(key)],
                                "Creating an SSH key. A passphrase protects it; you may leave it empty.")
            case "gh-login":
                run_in_terminal(self.gx, ["gh", "auth", "login"], "Logging in to GitHub")
            case _:
                pass
        self.gx.refresh_all()

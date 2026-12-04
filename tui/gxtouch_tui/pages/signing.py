"""YubiKey signing and publishing updates the display fetches by itself."""

from __future__ import annotations

from pathlib import Path

from textual import work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Static

from ..checks import BAD, OK, UNKNOWN, WARN, Check, signing_public_key
from ..widgets import CheckList, CommandPanel, ConfirmScreen, Page, run_in_terminal

SIGNERS = "br2-external/package/gxtouch-system/files/update-signers"
SPARE_KEY = Path.home() / ".ssh/gxtouch-update-spare"


class SigningPage(Page):
    TITLE = "Signing"

    def compose(self) -> ComposeResult:
        yield Static(
            "The display installs updates by itself from a public GitHub project, but only ones your YubiKey "
            "signed (with your fingerprint), so nobody else can give it software, even with your GitHub login. "
            "Your YubiKey needs a PIN and a fingerprint first (Yubico Authenticator, or Chrome's "
            "security key settings).", classes="intro",
        )
        yield CheckList(id="state")
        with Horizontal(classes="buttons"):
            yield Button("Create the key on the YubiKey", id="new-key", variant="primary")
            yield Button("Get the key back from the YubiKey", id="recover", variant="primary")
            yield Button("Save the key in git", id="commit", variant="primary")
            yield Button("Create the updates project", id="setup-repo", variant="primary")
            yield Button("Log in to GitHub", id="gh-login")
        with Horizontal(classes="buttons"):
            yield Button("Publish this build", id="publish", variant="success")
            yield Button("Add a spare YubiKey", id="spare")
        yield Static(id="note", classes="intro")
        yield CommandPanel()

    def update_view(self) -> None:
        pub, p, b, g = self.gx.state.publish, self.gx.state.pi, self.gx.state.build, self.gx.state.git
        if pub is None:
            self.query_one("#state", CheckList).show([Check("Signing", UNKNOWN, "checking…")])
            for button in self.query(Button):
                button.display = False
            return
        has_key, in_sources = pub.get("key") == "yes", pub.get("key_in_sources") == "yes"
        keys_in_sources = pub.get("signers_in_sources", "0") != "0"
        github, repo = pub.get("github") == "yes", pub.get("repo_exists") == "yes"
        unsaved = bool(g and any(SIGNERS in line for line in g.changes))
        rows = [Check("YubiKey", OK if pub.get("yubikey") == "yes" else WARN,
                      "plugged in" if pub.get("yubikey") == "yes" else "not plugged in",
                      "" if pub.get("yubikey") == "yes" else "needed to create the key and to publish")]
        if has_key and in_sources:
            rows.append(Check("Signing key", OK, "on the YubiKey, trusted by the sources"))
        elif keys_in_sources and not has_key:
            rows.append(Check("Signing key", WARN, "the sources trust a key that is not on this computer",
                              "yours from another computer: Get the key back from the YubiKey; the project "
                              "author's: see the Guide, “Decide who may update the display”"))
        elif has_key:
            rows.append(Check("Signing key", BAD, f"not in {SIGNERS}", "add its line from ~/.ssh/*.pub"))
        else:
            rows.append(Check("Signing key", BAD, "not created yet", "Create the key on the YubiKey"))
        if unsaved:
            rows.append(Check("Key saved in git", WARN, "update-signers has changes", "Save the key in git"))
        if has_key and in_sources:
            in_build = pub.get("key_in_build") == "yes"
            rows.append(Check("Build trusts it", OK if in_build else WARN, "yes" if in_build else "built before the key",
                              "" if in_build else "build again (Build page)"))
            if p and p.reachable:
                trusted = bool(signing_public_key()) and signing_public_key() in p.signers
                rows.append(Check("Display trusts it", OK if trusted else BAD,
                                  "it fetches your updates by itself" if trusted else "not yet",
                                  "" if trusted else "install a build that trusts it (Display page)"))
        if not github:
            rows.append(Check("GitHub login", BAD, "not logged in", "Log in to GitHub"))
        else:
            rows.append(Check("Updates project", OK if repo else BAD,
                              f"github.com/{pub.get('repo', '')}" if repo else "not created yet",
                              "" if repo else "Create the updates project"))
            if repo:
                latest, published = pub.get("latest", ""), pub.get("build_published") == "yes"
                rows.append(Check("Published", OK if published else WARN,
                                  f"newest: {latest or 'nothing yet'}",
                                  "" if published else "Publish this build"))
        self.query_one("#state", CheckList).show(rows)

        show = {
            "new-key": not has_key and not keys_in_sources,
            "recover": not has_key and keys_in_sources,
            "commit": unsaved,
            "setup-repo": github and not repo,
            "gh-login": not github,
            "publish": True,
            "spare": has_key and in_sources and not SPARE_KEY.exists(),
        }
        for name, visible in show.items():
            self.query_one(f"#{name}", Button).display = visible
        ready = has_key and pub.get("key_in_build") == "yes" and repo and b and b.current and b.clean
        self.query_one("#publish", Button).disabled = not ready or pub.get("build_published") == "yes"
        note = ""
        if b and not b.clean:
            note = "Only a build of committed sources can be published: save your changes in git, then build."
        elif b and not b.current:
            note = "The sources changed since the build: build again before publishing."
        self.query_one("#note", Static).update(note)

    def on_button_pressed(self, event: Button.Pressed) -> None:
        match event.button.id:
            case "new-key":
                rc = run_in_terminal(self.gx, ["scripts/publish-update.sh", "--new-key"],
                                     "Creating the signing key on your YubiKey: enter its PIN, then touch the "
                                     "sensor when it blinks.")
                if rc == 0:
                    self.offer_commit()
            case "recover":
                run_in_terminal(self.gx, ["sh", "-c", "cd ~/.ssh && ssh-keygen -K"],
                                "Getting the key file back from the YubiKey: enter its PIN, touch the sensor. "
                                "It is saved in ~/.ssh.")
            case "spare":
                rc = run_in_terminal(self.gx, ["scripts/publish-update.sh", "--new-key", "--key", str(SPARE_KEY)],
                                     "A spare YubiKey: unplug the usual one and plug in the spare (with its "
                                     "own PIN and fingerprint), then follow the prompts.")
                if rc == 0:
                    self.offer_commit()
            case "commit":
                self.offer_commit()
            case "setup-repo":
                self.job(["scripts/publish-update.sh", "--setup-repo"], "Create the updates project")
            case "gh-login":
                run_in_terminal(self.gx, ["gh", "auth", "login"], "Logging in to GitHub")
            case "publish":
                run_in_terminal(self.gx, ["scripts/publish-update.sh"],
                                "Publishing this build: put your finger on the YubiKey when it blinks (or enter "
                                "its PIN if asked). Compressing and uploading take a few minutes.")
        self.gx.refresh_publish()
        self.gx.refresh_build()

    def offer_commit(self) -> None:
        self.app.push_screen(
            ConfirmScreen("Save the key in git? The next build then trusts it; install that build on the display "
                          "(Display page) and it accepts updates you sign.", "Save"),
            lambda yes: yes and self.job(["git", "commit", "-m", "Update signing key", "--", SIGNERS],
                                         "Save the key in git"))

    @work(group="signing")
    async def job(self, argv: list[str], title: str) -> None:
        await self.query_one(CommandPanel).run(argv, title)
        self.gx.refresh_publish()
        self.gx.refresh_build()

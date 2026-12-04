"""Building the system image (scripts/build.sh, in Docker)."""

from __future__ import annotations

import hashlib
import re
import shutil

from rich.text import Text
from textual import on, work
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Input, Label, Static

from ..checks import BAD, OK, UNKNOWN, WARN, Check
from ..core import ARCHIVE, ROOT, human_size
from ..widgets import CheckList, CommandPanel, ConfirmScreen, Page

ANSI = re.compile(r"\x1b(\[[0-9;?]*[A-Za-z]|\([A-Z0-9])")
# Buildroot: ">>> qt6base 6.8.5 Building"
STEP = re.compile(r"^>>> (\S+) (\S+) (.+)$")


class BuildPage(Page):
    TITLE = "Build"

    def compose(self) -> ComposeResult:
        yield Static(
            "Builds the display's system from source with Buildroot, in Docker. The first build takes "
            "hours (Qt and the kernel); later ones take minutes, as only what changed is rebuilt. "
            "You can keep using the computer meanwhile.", classes="intro",
        )
        yield CheckList(id="state")
        with Horizontal(classes="row"):
            yield Label("Parallel jobs (about 1.5 GB each)")
            yield Input(id="jobs", restrict=r"[0-9]*", max_length=2)
        with Horizontal(classes="row"):
            yield Label("Memory limit for the build")
            yield Input(id="memory", restrict=r"[0-9a-zA-Z]*", max_length=5)
        with Horizontal(classes="buttons"):
            yield Button("Build", id="build", variant="primary")
            yield Button("Run the bridge tests", id="test")
            yield Button("Keep a copy of this image", id="archive")
        yield Static(id="progress")
        yield CommandPanel(id="output")
        yield Static("Advanced", classes="heading")
        with Horizontal(classes="row"):
            yield Label("Buildroot target")
            yield Input(id="target", placeholder="e.g. venus-gui-v2-rebuild, menuconfig is not supported here")
        with Horizontal(classes="buttons"):
            yield Button("Run the target", id="run-target")
            yield Button("Delete the build (hours to rebuild)", id="clean", variant="error")

    def on_mount(self) -> None:
        self.query_one("#jobs", Input).value = self.gx.settings["jobs"]
        self.query_one("#memory", Input).value = self.gx.settings["memory"]

    @on(Input.Changed, "#jobs, #memory")
    def remember(self, event: Input.Changed) -> None:
        if event.value:
            self.gx.settings[str(event.input.id)] = event.value
            self.gx.settings.save()

    def update_view(self) -> None:
        b = self.gx.state.build
        if b is None:
            self.query_one("#state", CheckList).show([Check("Build", UNKNOWN, "checking…")])
            return
        rows = []
        if b.image:
            rows.append(Check("Image", OK, f"{b.image.relative_to(ROOT)}, {human_size(b.image_size)}, "
                                           f"{b.image_time:%Y-%m-%d %H:%M}"))
            rows.append(Check("Build", OK if b.current else WARN, b.built_id,
                              "" if b.current else f"the sources are now {b.source_id}: build again"))
        else:
            rows.append(Check("Image", BAD, "not built yet", "Build (several hours the first time)"))
        rows.append(Check("Venus OS", OK, f"{b.source_venus} (gui-v2 {b.source_gui})"
                          + ("" if not b.built_venus or b.built_venus == b.source_venus
                             else f"; the image has {b.built_venus}")))
        if not b.clean:
            rows.append(Check("Uncommitted changes", WARN, "fine for testing",
                              "only a build of committed sources can be published"))
        self.query_one("#state", CheckList).show(rows)
        self.query_one("#archive", Button).disabled = not b.image

    def on_button_pressed(self, event: Button.Pressed) -> None:
        match event.button.id:
            case "build":
                self.run_job(["scripts/build.sh"], "Build")
            case "test":
                self.run_job(["scripts/test-bridge.sh"], "Bridge tests")
            case "run-target":
                target = self.query_one("#target", Input).value.strip()
                interactive = re.search(r"(^|-)(menuconfig|nconfig|xconfig|gconfig)$", target)
                if re.fullmatch(r"[A-Za-z0-9._-]+", target) and not interactive:
                    self.run_job(["scripts/build.sh", target], f"Buildroot {target}")
                else:
                    self.notify("Give a Buildroot target such as venus-gui-v2-rebuild. Interactive ones "
                                "(menuconfig) need a terminal: make br-menuconfig.", severity="warning")
            case "archive":
                self.archive()
            case "clean":
                self.app.push_screen(
                    ConfirmScreen("Delete build/output? The next build takes hours again "
                                  "(downloads and the compiler cache are kept).", "Delete"),
                    lambda yes: yes and self.run_job(["rm", "-rf", "build/output"], "Delete the build"),
                )

    @work(group="build")
    async def run_job(self, argv: list[str], title: str) -> None:
        progress = self.query_one("#progress", Static)
        done: list[str] = []

        def on_line(line: str) -> None:
            line = ANSI.sub("", line)
            m = STEP.match(line)
            if m:
                name, version, step = m.groups()
                if step.startswith("Installing to target"):
                    done.append(name)
                now = f"{name} {version} – {step.lower()}"
            elif line.startswith(">>>"):  # ">>>   Generating filesystem image rootfs.ext2"
                now = line[3:].strip()
            else:
                return
            progress.update(Text.assemble(("Now: ", "bold"), now,
                                          (f"   ({len(done)} packages installed)", "grey70")))

        env = {"GXTOUCH_JOBS": self.gx.settings["jobs"], "GXTOUCH_MEMORY": self.gx.settings["memory"]}
        rc = await self.query_one(CommandPanel).run(argv, title, env=env, on_line=on_line)
        progress.update("")
        if rc == 0 and title == "Build":
            self.notify("Built. Flash it, or install it on the display from the Display page.", timeout=10)
        self.gx.refresh_build()
        self.gx.refresh_publish()

    @work(thread=True, exclusive=True, group="archive")
    def archive(self) -> None:
        b = self.gx.state.build
        if not b or not b.image:
            return
        ARCHIVE.mkdir(exist_ok=True)
        name = f"gxtouchpi-{b.built_id}.img"
        dest = ARCHIVE / name
        self.app.call_from_thread(self.notify, f"Copying the image to {dest}…")
        shutil.copyfile(b.image, dest)
        digest = hashlib.sha256()
        with dest.open("rb") as f:
            while chunk := f.read(1 << 20):
                digest.update(chunk)
        with (ARCHIVE / "SHA256SUMS").open("a") as sums:
            sums.write(f"{digest.hexdigest()}  {name}\n")
        self.app.call_from_thread(self.notify, f"Kept {dest} (checksum in SHA256SUMS).", timeout=10)

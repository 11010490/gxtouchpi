"""The manager's behaviour without a display, Cerbo or network (./gxtouch --test).

The probes (SSH, GitHub, SSDP, the release feed) are switched off; each test
sets the state it needs. Settings go to a temporary directory, not .cache/tui.
"""

import asyncio
import os
import stat
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from textual.widgets import Button, Input, RichLog, Select

import gxtouch_tui.core as core
import gxtouch_tui.pages.flash as flash_page
from gxtouch_tui.app import GxTouchApp
from gxtouch_tui.checks import BuildState, PiState
from gxtouch_tui.widgets import CommandPanel, ConfirmScreen


class OfflineApp(GxTouchApp):
    def refresh_all(self) -> None:
        pass

    def refresh_live(self) -> None:
        pass


class ManagerTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        state = Path(self.tmp.name)
        patches = [
            mock.patch.object(core, "STATE_DIR", state),
            mock.patch.object(core, "SETTINGS_FILE", state / "settings.json"),
        ]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)
        self.addCleanup(self.tmp.cleanup)

    async def asyncSetUp(self) -> None:
        # unittest runs the loop in debug mode, which logs every slow step.
        asyncio.get_running_loop().set_debug(False)

    async def test_flash_settings_go_to_a_private_file_only(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.action_show("flash")
            await pilot.pause()
            page = app.query_one("#flash")
            page.query_one("#WIFI_SSID", Input).value = " My net "
            page.query_one("#WIFI_PASSWORD", Input).value = "s3cret pass"
            page.query_one("#WIFI_COUNTRY", Input).value = "au"
            page.query_one("#CERBO_MQTT_TLS", Select).value = "on"
            await pilot.pause()  # the fields' Changed messages remember them
            seen = {}

            def terminal(gx, argv, intro):
                path = argv[argv.index("--settings") + 1]
                seen.update(argv=argv, path=path, mode=stat.S_IMODE(os.stat(path).st_mode),
                            lines=Path(path).read_text().splitlines())
                return 0

            with mock.patch.object(flash_page, "run_in_terminal", terminal):
                page.flash_sh(["--config"], "test")

            self.assertFalse(any("s3cret" in a for a in seen["argv"]), "password on the command line")
            self.assertEqual(seen["mode"], 0o600)
            self.assertFalse(os.path.exists(seen["path"]), "settings file left behind")
            # Quotes keep the spaces; the country is upper case; unset fields
            # (network name, rendering) are not sent, so the card keeps its own.
            self.assertEqual(seen["lines"], ['WIFI_SSID=" My net "', "WIFI_PASSWORD=s3cret pass",
                                             "WIFI_COUNTRY=AU", "CERBO_MQTT_TLS=on"])
            saved = core.SETTINGS_FILE.read_text()
            self.assertNotIn("s3cret", saved)
            self.assertIn('"WIFI_SSID": " My net "', saved)

    async def test_flash_without_ssh_key_passes_none(self) -> None:
        with mock.patch.object(flash_page, "login_keys", lambda: []):
            app = OfflineApp()
            async with app.run_test(size=(150, 50)) as pilot:
                app.action_show("flash")
                await pilot.pause()
                seen = []
                with mock.patch.object(flash_page, "run_in_terminal", lambda gx, argv, intro: seen.extend(argv)):
                    app.query_one("#flash").flash_sh(["--config"], "test")
                self.assertNotIn("--authorized-keys", seen)
                self.assertNotIn("--settings", seen, "settings sent although none was given")

    async def test_flash_refuses_invalid_settings(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.action_show("flash")
            await pilot.pause()
            page = app.query_one("#flash")
            for key, value in [("WIFI_COUNTRY", "aus"), ("HOSTNAME", "My Display"), ("IP_ADDRESS", "192.168.1.5")]:
                page.query_one(f"#{key}", Input).value = value
                self.assertIsNone(page.values(), f"{key}={value} accepted")
                page.query_one(f"#{key}", Input).value = ""

    async def test_someone_elses_updates_are_a_choice_not_a_fault(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.state.publish = {"repo": "author/gxtouchpi-updates", "github": "yes", "repo_mine": "no",
                                 "repo_exists": "yes", "key": "no", "signers_in_sources": "1",
                                 "foreign_signers": "1", "key_in_sources": "no", "key_in_build": "no"}
            app.update_views()
            await pilot.pause()
            steps = {title: (state, detail) for state, title, detail, _ in app.query_one("#overview").steps()}
            self.assertEqual(steps["Display updates itself"][0], "ok")
            self.assertIn("author's signed updates", steps["Display updates itself"][1])
            self.assertNotIn("YubiKey signing key", steps)
            signing = app.query_one("#signing")
            shown = {b.id for b in signing.query(Button) if b.display}
            self.assertIn("own-project", shown)
            self.assertTrue({"publish", "new-key", "recover", "setup-repo"}.isdisjoint(shown), shown)

    async def test_next_step_opens_the_first_unfinished_step(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.state.build = BuildState(None, 0, None, "", "v1", "", "v3.86", "1.3.29")
            app.update_views()
            await pilot.pause()
            await pilot.click("#go-next")
            await pilot.pause()
            self.assertEqual(app.current_page, "build")

    async def test_one_long_job_at_a_time_and_stop(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.action_show("display")
            await pilot.pause()
            panel = app.query_one("#display").query_one(CommandPanel)
            app.run_worker(panel.run(["sleep", "30"], "Long job"))
            for _ in range(20):
                await pilot.pause(0.1)
                if panel.proc:
                    break
            self.assertEqual(app.busy, "Long job")
            other = app.query_one("#build").query_one(CommandPanel)
            self.assertEqual(await other.run(["true"], "Second job"), -1)

            await app.action_quit()
            await pilot.pause()
            self.assertIsInstance(app.screen, ConfirmScreen)
            await pilot.click("#no")
            await pilot.pause()
            self.assertEqual(app.busy, "Long job", "cancelling the quit stopped the job")

            await pilot.click("#display #stop")
            for _ in range(50):
                await pilot.pause(0.1)
                if not app.busy:
                    break
            self.assertIsNone(app.busy)
            log = "\n".join(str(line.text) for line in panel.query_one(RichLog).lines)
            self.assertIn("Long job: failed", log)

    async def test_pairing_offers_only_what_fits_the_display(self) -> None:
        app = OfflineApp()
        async with app.run_test(size=(150, 50)) as pilot:
            app.action_show("cerbo")
            await pilot.pause()
            page = app.query_one("#cerbo")

            async def offered(pairing: dict, bridge: dict | None = None) -> set[str]:
                app.state.pi = PiState("gxtouch.local", True, bridge=bridge or {}, pairing=pairing)
                app.update_views()
                await pilot.pause()
                return {b.id for b in page.query(Button) if b.display} & {"pair", "remove-password", "unpair"}

            token = "token/gxtouchpi/1a2b3c4d"
            self.assertEqual(await offered({}), set(), "a build without gxtouch-pair offered pairing")
            self.assertEqual(await offered({"paired": "", "password_on_card": "yes"}), {"pair"})
            self.assertEqual(await offered({"paired": token, "password_on_card": "yes"}), {"remove-password", "unpair"})
            self.assertEqual(await offered({"paired": token, "password_on_card": "no"}), {"unpair"})
            revoked = {"connected": False, "error": "login refused: the display's pairing was removed on the Cerbo."}
            self.assertEqual(await offered({"paired": token, "password_on_card": "no"}, revoked), {"pair", "unpair"})
            await offered({"paired": token, "password_on_card": "no"})

            # Without a password on the card, forgetting the pairing locks the display out: it says so.
            page.query_one("#unpair", Button).press()
            await pilot.pause()
            self.assertIsInstance(app.screen, ConfirmScreen)
            self.assertIn("won't connect", app.screen.question)


if __name__ == "__main__":
    unittest.main()

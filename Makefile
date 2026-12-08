# Convenience targets; the real work is in scripts/.
#
#   make                 build build/output/images/gxtouchpi.img (in Docker)
#   make br-<target>     run a Buildroot target, e.g. make br-menuconfig,
#                        make br-venus-gui-v2-rebuild
#   make test            build and run the gxtouch-bridge unit tests
#   make test-tui        run the GX Touch manager's tests (./gxtouch --test)
#   make site            build the documentation site into build/site (scripts/site.sh)
#   make site-serve      preview it at http://127.0.0.1:8000
#   make site-screenshots
#                        the manager's screenshots for the site
#                        (docs/images/tui/*.svg, a made-up demo setup)
#   make flash           write the image to the Pi over USB (rpiboot)
#   make update          update the Pi over the network (A/B system slots)
#   make config          edit gxtouch.txt on the Pi over USB (rpiboot)
#   make versions        newest Venus OS, kernel and Buildroot vs. the build,
#                        the published update and the display (scripts/versions.sh)

IMAGE := build/output/images/gxtouchpi.img

.PHONY: all image test test-tui site site-serve site-screenshots flash update config versions clean

all image:
	scripts/build.sh

br-%:
	scripts/build.sh $*

test:
	scripts/test-bridge.sh

test-tui:
	./gxtouch --test

versions:
	@scripts/versions.sh || true

site:
	scripts/site.sh

site-serve:
	scripts/site.sh serve

site-screenshots:
	PYTHONPATH=tui .cache/tui-venv/bin/python scripts/site-screenshots.py

flash: $(IMAGE)
	sudo scripts/flash.sh $(IMAGE)

update:
	scripts/update-pi.sh

config:
	sudo scripts/flash.sh --config

clean:
	rm -rf build/output

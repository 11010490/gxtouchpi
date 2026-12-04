# Convenience targets; the real work is in scripts/.
#
#   make                 build build/output/images/gxtouchpi.img (in Docker)
#   make br-<target>     run a Buildroot target, e.g. make br-menuconfig,
#                        make br-venus-gui-v2-rebuild
#   make test            build and run the gxtouch-bridge unit tests
#   make test-tui        run the GX Touch manager's tests (./gxtouch --test)
#   make flash           write the image to the Pi over USB (rpiboot)
#   make update          update the Pi over the network (A/B system slots)
#   make config          edit gxtouch.txt on the Pi over USB (rpiboot)

IMAGE := build/output/images/gxtouchpi.img

.PHONY: all image test test-tui flash update config clean

all image:
	scripts/build.sh

br-%:
	scripts/build.sh $*

test:
	scripts/test-bridge.sh

test-tui:
	./gxtouch --test

flash: $(IMAGE)
	sudo scripts/flash.sh $(IMAGE)

update:
	scripts/update-pi.sh

config:
	sudo scripts/flash.sh --config

clean:
	rm -rf build/output

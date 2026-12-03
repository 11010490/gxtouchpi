# Convenience targets; the real work is in scripts/.
#
#   make                 build build/output/images/gxtouchpi.img (in Docker)
#   make br-<target>     run a Buildroot target, e.g. make br-menuconfig,
#                        make br-venus-gui-v2-rebuild
#   make test            build and run the gxtouch-bridge unit tests
#   make flash           write the image to the Pi over USB (rpiboot)
#   make config          edit gxtouch.txt on the Pi over USB (rpiboot)

IMAGE := build/output/images/gxtouchpi.img

.PHONY: all image test flash config clean

all image:
	scripts/build.sh

br-%:
	scripts/build.sh $*

test:
	scripts/test-bridge.sh

flash: $(IMAGE)
	sudo scripts/flash.sh $(IMAGE)

config:
	sudo scripts/flash.sh --config

clean:
	rm -rf build/output

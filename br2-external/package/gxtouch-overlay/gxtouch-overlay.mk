################################################################################
#
# gxtouch-overlay
#
################################################################################

GXTOUCH_OVERLAY_VERSION = 1
GXTOUCH_OVERLAY_SITE = $(BR2_EXTERNAL_GXTOUCHPI_PATH)/package/gxtouch-overlay
GXTOUCH_OVERLAY_SITE_METHOD = local
GXTOUCH_OVERLAY_LICENSE = GPL-2.0
GXTOUCH_OVERLAY_INSTALL_TARGET = NO
GXTOUCH_OVERLAY_INSTALL_IMAGES = YES
# rpi-firmware populates images/rpi-firmware/overlays first.
GXTOUCH_OVERLAY_DEPENDENCIES = host-dtc rpi-firmware

define GXTOUCH_OVERLAY_BUILD_CMDS
	$(HOST_DIR)/bin/dtc -@ -I dts -O dtb -W no-unit_address_vs_reg \
		-o $(@D)/gxtouch.dtbo $(@D)/gxtouch-overlay.dts
endef

define GXTOUCH_OVERLAY_INSTALL_IMAGES_CMDS
	$(INSTALL) -D -m 0644 $(@D)/gxtouch.dtbo \
		$(BINARIES_DIR)/rpi-firmware/overlays/gxtouch.dtbo
endef

$(eval $(generic-package))

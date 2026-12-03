################################################################################
#
# venus-ui-fonts
#
################################################################################

# Same revision as venus-ui-themes_0.26.bb in meta-victronenergy.
VENUS_UI_FONTS_VERSION = 9a8173d7603c98583ac01de84723821b3270e4e7
VENUS_UI_FONTS_SITE = $(call github,victronenergy,venus-ui-themes,$(VENUS_UI_FONTS_VERSION))
VENUS_UI_FONTS_LICENSE = Bitstream-Vera (DejaVu), Apache-2.0 (DroidSansFallback), OFL-1.1 (NotoSansThai)

define VENUS_UI_FONTS_INSTALL_TARGET_CMDS
	$(INSTALL) -d $(TARGET_DIR)/usr/lib/fonts
	$(INSTALL) -m 0644 $(@D)/*.ttf $(TARGET_DIR)/usr/lib/fonts/
endef

$(eval $(generic-package))

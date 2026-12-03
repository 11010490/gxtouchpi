################################################################################
#
# gxdisp-backlight
#
################################################################################

# victron-gxdisp-bl.c is copied verbatim from
# https://github.com/victronenergy/linux/blob/rpi-venus-6.12.25/drivers/video/backlight/victron-gxdisp-bl.c
GXDISP_BACKLIGHT_VERSION = rpi-venus-6.12.25
GXDISP_BACKLIGHT_SITE = $(BR2_EXTERNAL_GXTOUCHPI_PATH)/package/gxdisp-backlight/src
GXDISP_BACKLIGHT_SITE_METHOD = local
GXDISP_BACKLIGHT_LICENSE = GPL-2.0+

$(eval $(kernel-module))
$(eval $(generic-package))

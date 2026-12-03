################################################################################
#
# gxtouch-bridge
#
################################################################################

GXTOUCH_BRIDGE_VERSION = 1.0
GXTOUCH_BRIDGE_SITE = $(BR2_EXTERNAL_GXTOUCHPI_PATH)/../src/gxtouch-bridge
GXTOUCH_BRIDGE_SITE_METHOD = local
GXTOUCH_BRIDGE_LICENSE = MIT
GXTOUCH_BRIDGE_SUPPORTS_IN_SOURCE_BUILD = NO
GXTOUCH_BRIDGE_DEPENDENCIES = qt6base openssl

GXTOUCH_BRIDGE_CONF_OPTS = \
	-DQT_HOST_PATH=$(HOST_DIR) \
	-DGXTOUCH_BUILD_TESTS=OFF

$(eval $(cmake-package))

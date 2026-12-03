################################################################################
#
# venus-gui-v2
#
################################################################################

# The GUI must match the Venus OS release running on the Cerbo GX.
# scripts/venus-gui-version.sh rewrites these three lines from the gui-v2
# recipe of a given Venus OS release (meta-victronenergy).
VENUS_GUI_V2_VENUS_RELEASE = v3.86
VENUS_GUI_V2_GUI_RELEASE = 1.3.29
VENUS_GUI_V2_VERSION = c5a938ee2c53e33dd7a4f31ffd8a6f441b1872e3

VENUS_GUI_V2_SITE = https://github.com/victronenergy/gui-v2.git
VENUS_GUI_V2_SITE_METHOD = git
VENUS_GUI_V2_GIT_SUBMODULES = YES
VENUS_GUI_V2_LICENSE = Victron Energy OS license v1
VENUS_GUI_V2_LICENSE_FILES = LICENSE.txt
VENUS_GUI_V2_SUPPORTS_IN_SOURCE_BUILD = NO
VENUS_GUI_V2_CMAKE_BACKEND = ninja

VENUS_GUI_V2_DEPENDENCIES = \
	host-python3 \
	host-qt6tools \
	qt6base \
	qt6core5compat \
	qt6declarative \
	qt6mqtt \
	qt6shadertools \
	qt6svg \
	qt6virtualkeyboard

# Same layout as Venus OS (ve_package.bbclass): the executable and the QML
# tree it loads at runtime live together in /opt/victronenergy/gui-v2.
VENUS_GUI_V2_INSTALL_DIR = /opt/victronenergy/gui-v2

VENUS_GUI_V2_CONF_OPTS = \
	-DQT_HOST_PATH=$(HOST_DIR) \
	-DPython3_EXECUTABLE=$(HOST_DIR)/bin/python3 \
	-DCMAKE_INSTALL_PREFIX=$(VENUS_GUI_V2_INSTALL_DIR) \
	-DCMAKE_INSTALL_BINDIR=. \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DCMAKE_INSTALL_INCLUDEDIR=include \
	-DBUILD_SHARED_LIBS=OFF

# qzxing and veutil also install their static libraries and headers. They are
# static as in the Venus OS build because BUILD_SHARED_LIBS=OFF above overrides
# Buildroot's ON (qzxing is a plain add_library), so only the executable and
# QML are needed.
define VENUS_GUI_V2_REMOVE_DEV_FILES
	rm -rf $(TARGET_DIR)$(VENUS_GUI_V2_INSTALL_DIR)/include \
		$(TARGET_DIR)$(VENUS_GUI_V2_INSTALL_DIR)/lib
	# gui-v2's install makes the executable 0700; it runs as user gxgui.
	chmod 0755 $(TARGET_DIR)$(VENUS_GUI_V2_INSTALL_DIR)/venus-gui-v2
endef
VENUS_GUI_V2_POST_INSTALL_TARGET_HOOKS += VENUS_GUI_V2_REMOVE_DEV_FILES

define VENUS_GUI_V2_INSTALL_VERSION_FILE
	mkdir -p $(TARGET_DIR)/etc/gxtouch
	printf 'GUI_V2_VERSION=%s\nGUI_V2_COMMIT=%s\nVENUS_RELEASE=%s\n' \
		'$(VENUS_GUI_V2_GUI_RELEASE)' '$(VENUS_GUI_V2_VERSION)' \
		'$(VENUS_GUI_V2_VENUS_RELEASE)' \
		> $(TARGET_DIR)/etc/gxtouch/gui-v2.version
endef
VENUS_GUI_V2_POST_INSTALL_TARGET_HOOKS += VENUS_GUI_V2_INSTALL_VERSION_FILE

# The licence goes with every copy of gui-v2, as it requires: the published
# updates are copies (scripts/publish-update.sh).
define VENUS_GUI_V2_INSTALL_LICENSE
	$(INSTALL) -D -m 0644 $(@D)/LICENSE.txt $(TARGET_DIR)$(VENUS_GUI_V2_INSTALL_DIR)/LICENSE.txt
endef
VENUS_GUI_V2_POST_INSTALL_TARGET_HOOKS += VENUS_GUI_V2_INSTALL_LICENSE

$(eval $(cmake-package))

################################################################################
#
# gxtouch-system
#
################################################################################

GXTOUCH_SYSTEM_VERSION = 1.0
GXTOUCH_SYSTEM_SITE = $(BR2_EXTERNAL_GXTOUCHPI_PATH)/package/gxtouch-system/files
GXTOUCH_SYSTEM_SITE_METHOD = local
# Installed after dropbear so the /etc/dropbear symlink below wins; uses
# uboot-tools (fw_setenv) and zstd for A/B updates.
GXTOUCH_SYSTEM_DEPENDENCIES = dropbear nftables uboot-tools zstd

# Unprivileged users for the bridge and gui-v2; gxdisplay may write the GX
# Touch backlight (99-gxtouch.rules).
define GXTOUCH_SYSTEM_USERS
	gxbridge -1 gxbridge -1 * /data/gxtouch - gxdisplay GX Touch MQTT bridge
	gxgui -1 gxgui -1 * /data/gxtouch-gui - video,input,render,gxdisplay Victron gui-v2
endef

define GXTOUCH_SYSTEM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-config $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-config
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-gui $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-gui
	$(INSTALL) -D -m 0755 $(@D)/hdmi-hotplug $(TARGET_DIR)/usr/libexec/gxtouch/hdmi-hotplug
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-bootlog $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-bootlog
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-gui-watchdog $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-gui-watchdog
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-power $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-power
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-slot-check $(TARGET_DIR)/usr/libexec/gxtouch/gxtouch-slot-check
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-rpiboot $(TARGET_DIR)/usr/sbin/gxtouch-rpiboot
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-update $(TARGET_DIR)/usr/sbin/gxtouch-update
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-pair $(TARGET_DIR)/usr/sbin/gxtouch-pair
	$(INSTALL) -D -m 0755 $(@D)/gxtouch-status $(TARGET_DIR)/usr/bin/gxtouch-status
	$(INSTALL) -D -m 0644 $(@D)/fw_env.config $(TARGET_DIR)/etc/fw_env.config
	$(INSTALL) -D -m 0644 $(@D)/99-gxtouch.rules $(TARGET_DIR)/usr/lib/udev/rules.d/99-gxtouch.rules
	$(INSTALL) -D -m 0644 $(@D)/20-gxtouch-wired.network \
		$(TARGET_DIR)/usr/lib/systemd/network/20-gxtouch-wired.network
	$(INSTALL) -D -m 0644 $(@D)/30-gxtouch-wireless.network \
		$(TARGET_DIR)/usr/lib/systemd/network/30-gxtouch-wireless.network
	$(INSTALL) -D -m 0644 $(@D)/resolved-gxtouch.conf \
		$(TARGET_DIR)/usr/lib/systemd/resolved.conf.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/journald-gxtouch.conf \
		$(TARGET_DIR)/usr/lib/systemd/journald.conf.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/system-gxtouch.conf \
		$(TARGET_DIR)/usr/lib/systemd/system.conf.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/gxtouch.tmpfiles \
		$(TARGET_DIR)/usr/lib/tmpfiles.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/tmpfiles-setup-gxtouch.conf \
		$(TARGET_DIR)/usr/lib/systemd/system/systemd-tmpfiles-setup.service.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/brcmfmac.conf $(TARGET_DIR)/usr/lib/modprobe.d/brcmfmac.conf
	$(INSTALL) -D -m 0644 $(@D)/firewall.nft $(TARGET_DIR)/usr/lib/gxtouch/firewall.nft
	$(INSTALL) -D -m 0644 $(@D)/update-signers $(TARGET_DIR)/usr/lib/gxtouch/update-signers
	$(INSTALL) -D -m 0644 $(@D)/updates-repo $(TARGET_DIR)/usr/lib/gxtouch/updates-repo
	$(INSTALL) -D -m 0644 $(@D)/dropbear-gxtouch.conf \
		$(TARGET_DIR)/usr/lib/systemd/system/dropbear.service.d/gxtouch.conf
	$(INSTALL) -D -m 0644 $(@D)/dropbear.default $(TARGET_DIR)/etc/default/dropbear
	$(INSTALL) -D -m 0644 $(@D)/50-gxtouch.preset \
		$(TARGET_DIR)/usr/lib/systemd/system-preset/50-gxtouch.preset
	# gui-v2 reads its Venus "machine features" from /etc/venus.
	ln -snf /run/gxtouch/venus $(TARGET_DIR)/etc/venus
	# Persistent SSH host keys; authorized keys come from the boot partition.
	ln -snf /data/dropbear $(TARGET_DIR)/etc/dropbear
	mkdir -p $(TARGET_DIR)/root $(TARGET_DIR)/boot $(TARGET_DIR)/data
	ln -snf /run/gxtouch/ssh $(TARGET_DIR)/root/.ssh
endef

define GXTOUCH_SYSTEM_INSTALL_INIT_SYSTEMD
	$(foreach unit,gxtouch-config gxtouch-bridge gxtouch-gui gxtouch-wifi gxtouch-bootlog gxtouch-firewall gxtouch-gui-watchdog gxtouch-slot-check gxtouch-fetch-update, \
		$(INSTALL) -D -m 0644 $(@D)/$(unit).service \
			$(TARGET_DIR)/usr/lib/systemd/system/$(unit).service$(sep))
	$(foreach timer,gxtouch-bootlog gxtouch-gui-watchdog gxtouch-fetch-update, \
		$(INSTALL) -D -m 0644 $(@D)/$(timer).timer \
			$(TARGET_DIR)/usr/lib/systemd/system/$(timer).timer$(sep))
endef

$(eval $(generic-package))

# U-Boot script (built into boot.scr): boot system slot A or B.
#
# Slot A is partition 2, slot B partition 3; each holds its kernel in
# /boot/zImage. The slot counters follow RAUC's convention: BOOT_ORDER is the
# order to try the slots in, BOOT_<slot>_LEFT the boots a slot has left. Each
# boot uses one and gxtouch-slot-check gives them back once Linux is up, so a
# slot that fails three boots in a row (kernel panic, hang caught by the
# hardware watchdog) is skipped and the other slot boots.

test -n "${BOOT_ORDER}" || setenv BOOT_ORDER "A B"
test -n "${BOOT_A_LEFT}" || setenv BOOT_A_LEFT 3
# Slot B stays empty until the first update (gxtouch-update).
test -n "${BOOT_B_LEFT}" || setenv BOOT_B_LEFT 0

setenv gx_slot
setenv gx_part
for BOOT_SLOT in "${BOOT_ORDER}"; do
	if test -z "${gx_slot}"; then
		if test "x${BOOT_SLOT}" = "xA"; then
			if test 0x${BOOT_A_LEFT} -gt 0; then
				setexpr BOOT_A_LEFT ${BOOT_A_LEFT} - 1
				setenv gx_slot A
				setenv gx_part 2
			fi
		elif test "x${BOOT_SLOT}" = "xB"; then
			if test 0x${BOOT_B_LEFT} -gt 0; then
				setexpr BOOT_B_LEFT ${BOOT_B_LEFT} - 1
				setenv gx_slot B
				setenv gx_part 3
			fi
		fi
	fi
done

if test -z "${gx_slot}"; then
	echo "No slot has boots left: resetting the counters"
	setenv BOOT_A_LEFT 3
	setenv BOOT_B_LEFT 3
	saveenv
	reset
fi
saveenv

# Kernel command line: the firmware's (cmdline.txt and its own additions, in
# the device tree it passed to U-Boot) plus the slot's root file system.
fdt addr ${fdt_addr}
fdt get value gx_fwargs /chosen bootargs
setenv bootargs "${gx_fwargs} root=/dev/mmcblk0p${gx_part} gxtouch.slot=${gx_slot}"

echo "Booting slot ${gx_slot} (partition ${gx_part})"
if load mmc 0:${gx_part} ${kernel_addr_r} /boot/zImage; then
	bootz ${kernel_addr_r} - ${fdt_addr}
fi
echo "Slot ${gx_slot} did not boot"
reset

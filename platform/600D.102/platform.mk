# Canon EOS 600D / Rebel T3i, firmware 1.0.2.
# Values copied from Magic Lantern platform/600D.102/Makefile (GPLv2, see NOTICE).
MODEL              = 600D
FW_VERSION         = 102
PLATFORM_ARCH      = armv5te
AUTOEXEC_BASE      = 0x800000
MAIN_FIRMWARE_ADDR = 0xFF010000
# Just above the end of Canon's bss; ML relocates its payload here.
RESTARTSTART       = 0xC70100
ML_BOOT_OBJ        = boot-d45-ch.o

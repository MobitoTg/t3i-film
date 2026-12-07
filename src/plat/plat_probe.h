/*
 * plat_probe.h - candidate property IDs for the M5 S0 probe build (make probe-build). Not in the normal build.
 *
 * Every ID is copied from upstream Magic Lantern, src/property.h at the pinned commit 142472e9 (not vendored here),
 * and checked against how ML uses it (fio-ml.c, battery.c, propvalues.c, powersave.c). ML uses them on all
 * models; whether the 600D delivers each one, with what length, is exactly what the probe finds out.
 * Passive only: the probe never requests or writes a property (ML's battery code requests PROP_BATTERY_REPORT,
 * we do not).
 */
#ifndef T3I_PLAT_PROBE_H
#define T3I_PLAT_PROBE_H

#define PROBE_IDS(X) \
    X("FOLDER_NUMBER_B",     0x02010001) /* ML fio-ml.c: SD card, DCIM folder number */ \
    X("FILE_NUMBER_B",       0x02010004) /* last file number */ \
    X("CLUSTER_SIZE_B",      0x02010007) /* bytes per cluster */ \
    X("FREE_SPACE_B",        0x0201000a) /* free clusters: free bytes = this x cluster size (ML get_free_space_32k) */ \
    X("FOLDER_NUMBER_A",     0x02010000) /* the CF-slot copies: a 600D should never deliver these */ \
    X("FILE_NUMBER_A",       0x02010003) \
    X("CLUSTER_SIZE_A",      0x02010006) \
    X("FREE_SPACE_A",        0x02010009) \
    X("CARD_SELECT",         0x80040002) /* 1 CF, 2 SD */ \
    X("CARD_COVER",          0x8003002F) \
    X("BATTERY_POWER",       0x80030004) /* ML propvalues.c: battery_level_bars */ \
    X("BATTERY_CHECK",       0x80030013) \
    X("BATTERY_REPORT",      0x8003001D) /* ML battery.c: 96 bytes, [1]&0xff = level, only after a request on some bodies */ \
    X("ERR_BATTERY",         0x80030020) \
    X("BATTERY_HISTORY",     0x0204000F) \
    X("AUTO_POWEROFF_TIME",  0x80000024) /* ML propvalues.c: the menu setting */ \
    X("ICU_AUTO_POWEROFF",   0x80030024) /* ML powersave.c: 1 permit, 2 prohibit, 3 prolong (written by ML, not by us) */ \
    X("EMPOWER_OFF",         0x80030007) /* 1 prohibit, 2 permit */ \
    X("SHOOTING_TYPE",       0x80040004) /* 0 normal, 3 LV, 4 movie */

#endif

/* SPDX-License-Identifier: GPL-2.0 */
/*
 * libxunaudio - own audio configuration library for the
 * Redmi Pad SE (xun) quad-speaker setup on Arch Linux.
 *
 * Applies the complete, verified mixer/amp state for the four
 * speakers (AUX line = right column, EAR line = left column) and
 * provides per-corner factory-style tests.
 *
 * Corner mapping (portrait):
 *   rd = bottom-right  pos 0x34 (bus2@0x34)  scene 7   AUX line
 *   ru = top-right     pos 0x35 (bus2@0x35)  scene 11  AUX line
 *   lu = top-left      pos 0x36 (bus3@0x34)  scene 9   EAR line
 *   ld = bottom-left   pos 0x37 (bus3@0x35)  scene 13  EAR line
 *   all                scene 0, both lines
 */
#ifndef XUN_AUDIO_H
#define XUN_AUDIO_H

#include <stdbool.h>

enum xun_corner {
	XUN_CORNER_ALL = 0,
	XUN_CORNER_RD,	/* bottom-right */
	XUN_CORNER_RU,	/* top-right    */
	XUN_CORNER_LU,	/* top-left     */
	XUN_CORNER_LD,	/* bottom-left  */
};

/* mixer control access (card number, e.g. 0 for hw:0) */
int xun_ctl_open(int card);
void xun_ctl_close(int fd);
int xun_ctl_set_enum(int fd, const char *name, const char *value);
int xun_ctl_get_enum(int fd, const char *name, char *out, int out_len);
int xun_ctl_set_int(int fd, const char *name, long value);
int xun_ctl_set_int2(int fd, const char *name, long v0, long v1);
int xun_ctl_get_int(int fd, const char *name, long *value);
int xun_ctl_set_bool(int fd, const char *name, int on);
int xun_ctl_get_bool(int fd, const char *name, int *on);

/*
 * Apply the full quad-speaker state:
 *  - macro routing (AIF1 -> RX0/RX1, INT0<-RX1, INT2<-RX0)
 *  - wcd937x EAR+AUX enabled (RDAC3_MUX, EAR_RDAC, AUX_RDAC, RX_EAR)
 *  - EAR chain power source (RX INT0 DEM MUX = CLSH_DSM_OUT)
 *  - digital volumes
 *  - all four FS1815 amps: scene 0, powered
 */
int xun_apply_state(int card);

/*
 * Isolate one corner (factory test): powers only the target amp,
 * selects its FSM scene and enables only its codec line
 * (AUX for right column, EAR for left column).
 * XUN_CORNER_ALL restores the normal quad state.
 */
int xun_set_corner(int card, enum xun_corner corner);

/* read back + print DAPM line states and per-amp sysfs state */
int xun_print_status(int card);

/* amp helpers (sysfs of our fs1815 driver) */
int xun_amp_set_scene(int dev_addr, unsigned int scene);
int xun_amp_set_power(int dev_addr, int on);
int xun_amp_get_state(int dev_addr, char *buf, int len);

#endif /* XUN_AUDIO_H */

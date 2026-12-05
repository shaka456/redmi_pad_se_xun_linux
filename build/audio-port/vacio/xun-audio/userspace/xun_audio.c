/* SPDX-License-Identifier: GPL-2.0 */
/*
 * libxunaudio - implementation. Direct ALSA control ioctls (no external
 * library dependencies) + sysfs access to the xun fs1815 driver.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <stdbool.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sound/asound.h>

#include "xun_audio.h"

/* ------------------------------------------------------------------ */
/* ALSA control primitives                                             */
/* ------------------------------------------------------------------ */

int xun_ctl_open(int card)
{
	char path[64];
	int fd;

	snprintf(path, sizeof(path), "/dev/snd/controlC%d", card);
	fd = open(path, O_RDWR);
	if (fd < 0)
		fd = open(path, O_RDONLY);
	return fd;
}

void xun_ctl_close(int fd)
{
	if (fd >= 0)
		close(fd);
}

static int ctl_find(int fd, const char *name, struct snd_ctl_elem_id *id)
{
	struct snd_ctl_elem_list list;
	unsigned int n;
	int i;

	memset(&list, 0, sizeof(list));
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0)
		return -1;
	n = list.count;
	if (!n || n > 4096)
		return -1;

	{
		struct snd_ctl_elem_id *ids = calloc(n, sizeof(*ids));

		if (!ids)
			return -1;
		memset(&list, 0, sizeof(list));
		list.space = n;
		list.pids = ids;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
			free(ids);
			return -1;
		}
		for (i = 0; i < (int)list.used; i++) {
			if (ids[i].iface == SNDRV_CTL_ELEM_IFACE_MIXER &&
			    strncmp((char *)ids[i].name, name,
				    sizeof(ids[i].name)) == 0) {
				*id = ids[i];
				free(ids);
				return 0;
			}
		}
		free(ids);
	}
	return -1;
}

int xun_ctl_set_enum(int fd, const char *name, const char *value)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_elem_value val;
	unsigned int i;

	if (ctl_find(fd, name, &id) < 0)
		return -ENOENT;

	memset(&info, 0, sizeof(info));
	info.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
		return -EIO;
	if (info.type != SNDRV_CTL_ELEM_TYPE_ENUMERATED)
		return -EINVAL;

	for (i = 0; i < info.value.enumerated.items; i++) {
		struct snd_ctl_elem_info ni;

		memset(&ni, 0, sizeof(ni));
		ni.id = id;
		ni.value.enumerated.item = i;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &ni) < 0)
			continue;
		if (strncmp(ni.value.enumerated.name, value,
			    sizeof(ni.value.enumerated.name)) == 0) {
			memset(&val, 0, sizeof(val));
			val.id = id;
			val.value.enumerated.item[0] = i;
			if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0)
				return -EIO;
			return 0;
		}
	}
	return -ENOENT;
}

int xun_ctl_get_enum(int fd, const char *name, char *out, int out_len)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_elem_value val;
	struct snd_ctl_elem_info ni;
	unsigned int item;

	if (ctl_find(fd, name, &id) < 0)
		return -ENOENT;
	memset(&info, 0, sizeof(info));
	info.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
		return -EIO;
	memset(&val, 0, sizeof(val));
	val.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0)
		return -EIO;
	item = val.value.enumerated.item[0];
	memset(&ni, 0, sizeof(ni));
	ni.id = id;
	ni.value.enumerated.item = item;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &ni) < 0)
		return -EIO;
	snprintf(out, out_len, "%s", ni.value.enumerated.name);
	return 0;
}

int xun_ctl_set_int(int fd, const char *name, long value)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_value val;

	if (ctl_find(fd, name, &id) < 0)
		return -ENOENT;
	memset(&val, 0, sizeof(val));
	val.id = id;
	val.value.integer.value[0] = value;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0)
		return -EIO;
	return 0;
}

/*
 * Set both values of a 2-channel (stereo) integer/boolean control.
 * The kernel names the FE->BE mixers like
 * "RX_CODEC_DMA_RX_0 Audio Mixer MultiMedia1" with one value per
 * channel; setting only value[0] (what a single-value cset does)
 * silently drops the right channel and leaves one speaker column
 * with digital silence.
 */
int xun_ctl_set_int2(int fd, const char *name, long v0, long v1)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_elem_value val;

	if (ctl_find(fd, name, &id) < 0)
		return -ENOENT;

	memset(&info, 0, sizeof(info));
	info.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
		return -EIO;

	memset(&val, 0, sizeof(val));
	val.id = id;
	val.value.integer.value[0] = v0;
	val.value.integer.value[1] = v1;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0)
		return -EIO;
	return 0;
}

int xun_ctl_get_int(int fd, const char *name, long *value)
{
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_value val;

	if (ctl_find(fd, name, &id) < 0)
		return -ENOENT;
	memset(&val, 0, sizeof(val));
	val.id = id;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0)
		return -EIO;
	*value = val.value.integer.value[0];
	return 0;
}

int xun_ctl_set_bool(int fd, const char *name, int on)
{
	return xun_ctl_set_int(fd, name, on ? 1 : 0);
}

int xun_ctl_get_bool(int fd, const char *name, int *on)
{
	long v;
	int ret = xun_ctl_get_int(fd, name, &v);

	if (!ret)
		*on = !!v;
	return ret;
}

/* ------------------------------------------------------------------ */
/* the verified quad-speaker state                                     */
/* ------------------------------------------------------------------ */

struct enum_setting {
	const char *ctl;
	const char *val;
};

/*
 * Codec + macro routing. Values verified against the shipping Android
 * configuration and validated on-device (EAR chain powers with
 * DEM = CLSH_DSM_OUT; AUX chain is the default).
 */
static const struct enum_setting xun_enum_settings[] = {
	/* macro: AIF1 (the CODEC_DMA RX0 FE) -> RX0 (AUX src) + RX1 (EAR src) */
	{ "RX_MACRO RX0 MUX",	"AIF1_PB" },
	{ "RX_MACRO RX1 MUX",	"AIF1_PB" },
	{ "RX_MACRO RX2 MUX",	"ZERO" },
	{ "RX_MACRO RX3 MUX",	"ZERO" },
	/* L/R fix: AUX (right column) must carry R, EAR (left) must carry L */
	{ "RX INT2_1 MIX1 INP0", "RX1" },
	{ "RX INT0_1 MIX1 INP1", "RX0" },
	/* EAR DAC source */
	{ "RDAC3_MUX",		"RX1" },
	/*
	 * Power source for the IN1_HPHL/CLSH chain that feeds RX1 ->
	 * RDAC3 -> EAR.  Without this the EAR line never powers
	 * (measured: DAPM chain stays Off with NORMAL_DSM_OUT).
	 */
	{ "RX INT0 DEM MUX",	"CLSH_DSM_OUT" },
};

struct int_setting {
	const char *ctl;
	long val;
};

static const struct int_setting xun_int_settings[] = {
	/* digital volumes (Android values); kernel names end in "Volume" */
	{ "RX_RX0 Digital Volume", 84 },
	{ "RX_RX1 Digital Volume", 84 },
	{ "RX_RX2 Digital Volume", 79 },
};

struct sw_setting {
	const char *ctl;
	int on;
};

static const struct sw_setting xun_sw_settings[] = {
	{ "AUX_RDAC Switch",	1 },	/* right column line (BR+TR) */
	{ "EAR_RDAC Switch",	1 },	/* left column line (TL+BL)  */
	{ "HPHL_RDAC Switch",	0 },	/* headphones unused          */
	{ "HPHR_RDAC Switch",	0 },
	/*
	 * SoundWire data channels of the HPH port. EAR is fed from the
	 * HPHL digital path (RDAC3_MUX=RX1 <- IN1_HPHL <- HPHL_OUT);
	 * with HPHL Switch=0 that channel stays disconnected, the EAR
	 * line carries digital silence and the FS1815 amps click on
	 * wake, see no signal and sleep again. The vendor driver
	 * enables this internally; in mainline it is manual.
	 */
	{ "HPHL Switch",	1 },
	{ "HPHR Switch",	1 },
	/* EAR PA mode on + AUX high-pass filter (Android state) */
	{ "RX_EAR Mode Switch",	1 },
	{ "AUX_HPF Switch",	1 },
};

int xun_apply_state(int card)
{
	int fd, ret = 0, i;

	fd = xun_ctl_open(card);
	if (fd < 0)
		return -errno;

	for (i = 0; i < (int)(sizeof(xun_enum_settings) /
			      sizeof(xun_enum_settings[0])); i++) {
		int r = xun_ctl_set_enum(fd, xun_enum_settings[i].ctl,
					 xun_enum_settings[i].val);

		if (r) {
			fprintf(stderr, "enum %s=%s: %s\n",
				xun_enum_settings[i].ctl,
				xun_enum_settings[i].val, strerror(-r));
			ret = r;
		}
	}
	for (i = 0; i < (int)(sizeof(xun_int_settings) /
			      sizeof(xun_int_settings[0])); i++) {
		int r = xun_ctl_set_int(fd, xun_int_settings[i].ctl,
					xun_int_settings[i].val);

		if (r) {
			fprintf(stderr, "int %s=%ld: %s\n",
				xun_int_settings[i].ctl,
				xun_int_settings[i].val, strerror(-r));
			ret = r;
		}
	}
	for (i = 0; i < (int)(sizeof(xun_sw_settings) /
			      sizeof(xun_sw_settings[0])); i++) {
		int r = xun_ctl_set_bool(fd, xun_sw_settings[i].ctl,
					 xun_sw_settings[i].on);

		if (r) {
			fprintf(stderr, "sw %s: %s\n",
				xun_sw_settings[i].ctl, strerror(-r));
			ret = r;
		}
	}

	/*
	 * FE->BE stereo mixer: BOTH channels.  Only value[0] was being
	 * enabled (single-value UCM cset), so the right channel never
	 * reached the codec and one speaker column only clicked on wake.
	 */
	{
		int r = xun_ctl_set_int2(fd,
				"RX_CODEC_DMA_RX_0 Audio Mixer MultiMedia1", 1, 1);

		if (r) {
			fprintf(stderr, "be mixer: %s\n", strerror(-r));
			ret = r;
		}
	}

	xun_ctl_close(fd);

	/* amps: scene 0, all powered */
	for (i = 0x34; i <= 0x37; i++) {
		xun_amp_set_scene(i, 0);
		xun_amp_set_power(i, 1);
	}
	return ret;
}

/* ------------------------------------------------------------------ */
/* corner isolation                                                    */
/* ------------------------------------------------------------------ */

struct corner_spec {
	enum xun_corner corner;
	int dev_addr;
	unsigned int scene;
	int use_aux;		/*1 = AUX line (right column) */
};

static const struct corner_spec corners[] = {
	{ XUN_CORNER_RD, 0x34, 7,  1 },
	{ XUN_CORNER_RU, 0x35, 11, 1 },
	{ XUN_CORNER_LU, 0x36, 9,  0 },
	{ XUN_CORNER_LD, 0x37, 13, 0 },
};

int xun_set_corner(int card, enum xun_corner corner)
{
	const struct corner_spec *spec = NULL;
	int fd, i, ret = 0;

	if (corner != XUN_CORNER_ALL) {
		for (i = 0; i < (int)(sizeof(corners) / sizeof(corners[0])); i++)
			if (corners[i].corner == corner)
				spec = &corners[i];
		if (!spec)
			return -EINVAL;
	}

	fd = xun_ctl_open(card);
	if (fd < 0)
		return -errno;

	if (corner == XUN_CORNER_ALL) {
		xun_ctl_close(fd);
		return xun_apply_state(card);
	}

	/* power all amps off, target one on with its corner scene */
	for (i = 0x34; i <= 0x37; i++)
		xun_amp_set_power(i, 0);
	xun_amp_set_scene(spec->dev_addr, spec->scene);
	xun_amp_set_power(spec->dev_addr, 1);

	/*
	 * Isolation is done ONLY by amp power (the non-target amps are
	 * in standby and make no sound). Both codec lines stay enabled:
	 * switching AUX_RDAC off (mainline quirk) de-powers the macro's
	 * RX0 interpolator, changes the active AIF1 channel map and the
	 * Q6/AFE graph start then fails with EIO on every PCM write.
	 * Validated: amp-power-only isolation is acoustically clean.
	 */
	ret |= xun_ctl_set_bool(fd, "AUX_RDAC Switch", 1);
	ret |= xun_ctl_set_bool(fd, "EAR_RDAC Switch", 1);
	ret |= xun_ctl_set_enum(fd, "RX INT0 DEM MUX", "CLSH_DSM_OUT");

	xun_ctl_close(fd);
	return ret;
}

/* ------------------------------------------------------------------ */
/* status                                                              */
/* ------------------------------------------------------------------ */

static int read_first_line(const char *path, char *buf, int len)
{
	FILE *f = fopen(path, "r");

	if (!f)
		return -1;
	if (!fgets(buf, len, f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	buf[strcspn(buf, "\n")] = 0;
	return 0;
}

int xun_print_status(int card)
{
	(void)card;
	static const char *widgets[] = {
		"AUX", "EAR", "AUX PGA", "EAR PGA",
		"RDAC3", "RDAC4", "IN1_HPHL", "IN3_AUX",
		"RX1", "RX3", "HPHL", "HPHR",
	};
	char path[512], line[256];
	DIR *d;
	struct dirent *de;
	int i, found = 0;

	/* find the card dir under debugfs asoc (root required) */
	d = opendir("/sys/kernel/debug/asoc");
	if (d) {
		while ((de = readdir(d))) {
			if (de->d_name[0] == '.')
				continue;
			snprintf(path, sizeof(path),
				 "/sys/kernel/debug/asoc/%s/soc@0:codec/dapm/AUX",
				 de->d_name);
			if (access(path, R_OK) == 0) {
				found = 1;
				printf("DAPM (%s):\n", de->d_name);
				for (i = 0; i < (int)(sizeof(widgets) /
						       sizeof(widgets[0])); i++) {
					char wpath[300];

					snprintf(wpath, sizeof(wpath),
						 "/sys/kernel/debug/asoc/%s/soc@0:codec/dapm/%s",
						 de->d_name, widgets[i]);
					if (read_first_line(wpath, line,
							    sizeof(line)) == 0)
						printf("  %-10s %s\n",
						       widgets[i], line);
				}
				break;
			}
		}
		closedir(d);
	}
	if (!found)
		fprintf(stderr, "DAPM: not readable (need root?)\n");

	/* amps */
	printf("Amps:\n");
	d = opendir("/sys/bus/i2c/devices");
	if (d) {
		while ((de = readdir(d))) {
			char p[320], drv[128], buf[64];
			ssize_t n;
			char *base;

			if (de->d_name[0] == '.')
				continue;
			snprintf(p, sizeof(p),
				 "/sys/bus/i2c/devices/%s/driver",
				 de->d_name);
			n = readlink(p, drv, sizeof(drv) - 1);
			if (n < 0)
				continue;
			drv[n] = 0;
			base = strrchr(drv, '/');
			if (!base || strcmp(base + 1, "fs1815"))
				continue;

			snprintf(p, sizeof(p),
				 "/sys/bus/i2c/devices/%s/chip_id",
				 de->d_name);
			if (read_first_line(p, buf, sizeof(buf)))
				snprintf(buf, sizeof(buf), "?");
			printf("  %-10s chip_id=%s", de->d_name, buf);

			snprintf(p, sizeof(p),
				 "/sys/bus/i2c/devices/%s/state",
				 de->d_name);
			if (read_first_line(p, buf, sizeof(buf)) == 0)
				printf(" state=%s", buf);
			else
				printf("\n");

			snprintf(p, sizeof(p),
				 "/sys/bus/i2c/devices/%s/scene",
				 de->d_name);
			if (read_first_line(p, buf, sizeof(buf)) == 0)
				printf("    scene=%s", buf);
		}
		closedir(d);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* amp sysfs (our fs1815 driver)                                       */
/* ------------------------------------------------------------------ */

static int amp_attr(int dev_addr, const char *attr, const char *val,
		    char *out, int out_len)
{
	DIR *d;
	struct dirent *de;
	int ret = -ENOENT;

	d = opendir("/sys/bus/i2c/devices");
	if (!d)
		return -errno;
	while ((de = readdir(d))) {
		char p[400], dir[320], prop[448];
		unsigned char b[4] = { 0 };
		unsigned int a;
		int fd;

		if (de->d_name[0] == '.')
			continue;

		/* DT cell is a big-endian u32 (0x00000034): read all 4 bytes */
		snprintf(p, sizeof(p),
			 "/sys/bus/i2c/devices/%s/of_node/foursemi,dev-addr",
			 de->d_name);
		fd = open(p, O_RDONLY);
		if (fd < 0)
			continue;
		if (read(fd, b, 4) != 4) {
			close(fd);
			continue;
		}
		close(fd);
		a = ((unsigned int)b[0] << 24) | ((unsigned int)b[1] << 16) |
		    ((unsigned int)b[2] << 8) | b[3];
		if (a != (unsigned int)dev_addr)
			continue;

		snprintf(dir, sizeof(dir), "/sys/bus/i2c/devices/%s",
			 de->d_name);
		snprintf(prop, sizeof(prop), "%s/%s", dir, attr);
		if (val) {
			ssize_t n;

			fd = open(prop, O_WRONLY);
			if (fd < 0) {
				ret = -errno;
				break;
			}
			n = write(fd, val, strlen(val));
			close(fd);
			ret = n < 0 ? -errno : 0;
		} else {
			FILE *f = fopen(prop, "r");

			if (!f) {
				ret = -errno;
				break;
			}
			if (fgets(out, out_len, f))
				out[strcspn(out, "\n")] = 0;
			else
				out[0] = 0;
			fclose(f);
			ret = 0;
		}
		break;
	}
	closedir(d);
	return ret;
}

int xun_amp_set_scene(int dev_addr, unsigned int scene)
{
	char buf[16];

	snprintf(buf, sizeof(buf), "%u\n", scene);
	return amp_attr(dev_addr, "scene", buf, NULL, 0);
}

int xun_amp_set_power(int dev_addr, int on)
{
	return amp_attr(dev_addr, "amp_power", on ? "1\n" : "0\n", NULL, 0);
}

int xun_amp_get_state(int dev_addr, char *buf, int len)
{
	return amp_attr(dev_addr, "state", NULL, buf, len);
}

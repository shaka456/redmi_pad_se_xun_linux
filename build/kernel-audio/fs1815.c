// SPDX-License-Identifier: GPL-2.0
/*
 * Foursemi FS1815 smart speaker amplifier driver
 * Redmi Pad SE "xun" - Arch Linux port
 *
 * Written from scratch for this port. Register sequences, firmware
 * container format and power sequencing were derived by static analysis
 * of the shipping Android vendor driver; the code here is original.
 *
 * Firmware: fs1815.fsm (loadable element, not reverse engineered).
 *
 * Per-chip sysfs (bus X addr YY):
 *   /sys/bus/i2c/devices/X-00YY/chip_id   (ro)
 *   /sys/bus/i2c/devices/X-00YY/state     (ro: idle/running)
 *   /sys/bus/i2c/devices/X-00YY/scene     (rw: 0..15, default 0)
 *   /sys/bus/i2c/devices/X-00YY/power     (rw: 0/1)
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/firmware.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/device.h>
#include <linux/sysfs.h>
#include <linux/list.h>
#include <linux/unaligned.h>

#define FS1815_FW_NAME		"fs1815.fsm"

/* register addresses used by the sequences */
#define FS1815_REG_ID		0x01	/* chip id (low byte = family) */
#define FS1815_REG_HWVER	0x02	/* hardware version */
#define FS1815_REG_STATUS	0x0e	/* ready status: 3 / 0x300 */
#define FS1815_REG_MODE		0x10	/* 2 = init/unlock, 1 = standby, 0 = run */
#define FS1815_REG_CFG		0x11	/* 0x8f = run config, 0 = off */
#define FS1815_REG_SRATE	0x14	/* sample rate bits << 1 */
#define FS1815_REG_ISP		0x10	/* (same reg: mode/ISP) */

#define FS1815_ID_FAMILY_MASK	0xfff0
#define FS1815_ID_FAMILY	0x5b00	/* (id & 0xfff0) == 0x5b00 */
#define FS1815_ID_PART		0x12	/* low byte of FS1815 silicon */

#define FS1815_HW_RUN_CFG	0x8f
#define FS1815_HW_ISP_ENTER	0x02
#define FS1815_HW_STANDBY	0x01
#define FS1815_HW_RUN		0x00

#define FS1815_NUM_DEVS		8	/* logical dev-addr space (DT: foursemi,dev-addr) */

enum fs1815_state {
	FS1815_STATE_IDLE = 0,
	FS1815_STATE_RUNNING,
};

struct fs1815;

/* global firmware container (shared by all chips on the system) */
static struct {
	const struct firmware *fw;
	bool valid;
	bool loading;
	struct mutex lock;
	struct list_head devices;
} fs1815_fw = {
	.lock = __MUTEX_INITIALIZER(fs1815_fw.lock),
	.devices = LIST_HEAD_INIT(fs1815_fw.devices),
};

struct fs1815 {
	struct i2c_client *client;
	struct device *dev;
	struct gpio_desc *rst;		/* may be shared with a sibling chip */
	bool rst_owned;
	struct mutex lock;
	struct list_head list;

	u32 dev_addr;			/* DT cell: preset position0x34..0x37 */
	u16 chip_id;
	u8  hw_ver;
	const u8 *tbl;			/* matched dev_list table in the fw */
	u16 scene_mask;			/* scenes present in the fw container */
	u16 cur_scene;
	u16 srate_bits;			/* sample-rate code for reg 0x14 */
	enum fs1815_state state;
	bool fw_ready;
};

/* ------------------------------------------------------------------ */
/* i2c primitives                                                      */
/* ------------------------------------------------------------------ */

/* write [reg, value>>8, value&0xff]; up to 5 attempts, 5 ms apart */
static int fs1815_i2c_write(struct fs1815 *fs, u8 reg, u16 val)
{
	u8 buf[3] = { reg, val >> 8, val & 0xff };
	struct i2c_msg msg = {
		.addr  = fs->client->addr,
		.flags = 0,
		.len   = 3,
		.buf   = buf,
	};
	int ret, i;

	for (i = 0; i < 5; i++) {
		ret = i2c_transfer(fs->client->adapter, &msg, 1);
		if (ret == 1)
			return 0;
		msleep(5);
	}
	dev_err(fs->dev, "i2c write reg0x%02x failed: %d\n", reg, ret);
	return ret < 0 ? ret : -EIO;
}

/* write [reg] then read 2 bytes big-endian; up to 5 attempts */
static int fs1815_i2c_read(struct fs1815 *fs, u8 reg, u16 *val)
{
	u8 regbuf = reg;
	u8 data[2] = { 0 };
	struct i2c_msg msgs[2] = {
		{ .addr = fs->client->addr, .flags = 0,
		  .len = 1, .buf = &regbuf },
		{ .addr = fs->client->addr, .flags = I2C_M_RD,
		  .len = 2, .buf = data },
	};
	int ret, i;

	for (i = 0; i < 5; i++) {
		ret = i2c_transfer(fs->client->adapter, msgs, 2);
		if (ret == 2) {
			*val = (u16)data[0] << 8 | data[1];
			return 0;
		}
		msleep(5);
	}
	dev_err(fs->dev, "i2c read reg0x%02x failed: %d\n", reg, ret);
	return ret < 0 ? ret : -EIO;
}

static int fs1815_wr(struct fs1815 *fs, u8 reg, u16 val)
{
	return fs1815_i2c_write(fs, reg, val);
}

static int fs1815_rd(struct fs1815 *fs, u8 reg, u16 *val)
{
	return fs1815_i2c_read(fs, reg, val);
}

/* ------------------------------------------------------------------ */
/* sample rate code (fs 0x14 = code << 1)                              */
/* ------------------------------------------------------------------ */

static int fs1815_srate_bits(unsigned int rate)
{
	switch (rate) {
	case 8000:	return 0;
	case 16000:	return 3;
	case 32000:	return 8;
	case 44100:	return 7;
	case 48000:	return 8;
	case 88200:	return 9;
	case 96000:	return 10;
	default:	return -EINVAL;
	}
}

/* ------------------------------------------------------------------ */
/* firmware container (.fsm)                                           */
/*                                                                     */
/*  +0x00..  header:                                                   */
/*     +0x12 u32  packed counts/versions                               */
/*     +0x16 u16  total size (must equal fw size)                      */
/*     +0x18 u16  checksum: sum of le16 words from +0x1a to end        */
/*     +0x1a u16  number of table directory entries                    */
/*  +0x28  directory: { u16 data_off, u16 type } x n                   */
/*     type 2: count(u16) @ base+0, entries {u16 addr, u16 val}         */
/*             at base+2 (base = container + 0x28 + data_off)           */
/*     type 3: count(u16) @ base+0, entries {u16 scene, u16 addr,       */
/*             u16 val} at base+4                                       */
/*  addr encoding: reg[7:0] | shift[11:8] | (width-1)[15:12]            */
/*     addr >= 0xf000 && !(addr & 0xf00)  ->  direct write              */
/* ------------------------------------------------------------------ */

/*
 * Container checksum: table-driven CRC16 over the little-endian u16
 * words from +0x1a (verified byte-exact against the shipping driver:
 * computed value matches the stored header checksum).
 */
static const u16 fs1815_crc_tab[256] = {
	0x0000, 0xc0c1, 0xc181, 0x0140, 0xc301, 0x03c0, 0x0280, 0xc241,
	0xc601, 0x06c0, 0x0780, 0xc741, 0x0500, 0xc5c1, 0xc481, 0x0440,
	0xcc01, 0x0cc0, 0x0d80, 0xcd41, 0x0f00, 0xcfc1, 0xce81, 0x0e40,
	0x0a00, 0xcac1, 0xcb81, 0x0b40, 0xc901, 0x09c0, 0x0880, 0xc841,
	0xd801, 0x18c0, 0x1980, 0xd941, 0x1b00, 0xdbc1, 0xda81, 0x1a40,
	0x1e00, 0xdec1, 0xdf81, 0x1f40, 0xdd01, 0x1dc0, 0x1c80, 0xdc41,
	0x1400, 0xd4c1, 0xd581, 0x1540, 0xd701, 0x17c0, 0x1680, 0xd641,
	0xd201, 0x12c0, 0x1380, 0xd341, 0x1100, 0xd1c1, 0xd081, 0x1040,
	0xf001, 0x30c0, 0x3180, 0xf141, 0x3300, 0xf3c1, 0xf281, 0x3240,
	0x3600, 0xf6c1, 0xf781, 0x3740, 0xf501, 0x35c0, 0x3480, 0xf441,
	0x3c00, 0xfcc1, 0xfd81, 0x3d40, 0xff01, 0x3fc0, 0x3e80, 0xfe41,
	0xfa01, 0x3ac0, 0x3b80, 0xfb41, 0x3900, 0xf9c1, 0xf881, 0x3840,
	0x2800, 0xe8c1, 0xe981, 0x2940, 0xeb01, 0x2bc0, 0x2a80, 0xea41,
	0xee01, 0x2ec0, 0x2f80, 0xef41, 0x2d00, 0xedc1, 0xec81, 0x2c40,
	0xe401, 0x24c0, 0x2580, 0xe541, 0x2700, 0xe7c1, 0xe681, 0x2640,
	0x2200, 0xe2c1, 0xe381, 0x2340, 0xe101, 0x21c0, 0x2080, 0xe041,
	0xa001, 0x60c0, 0x6180, 0xa141, 0x6300, 0xa3c1, 0xa281, 0x6240,
	0x6600, 0xa6c1, 0xa781, 0x6740, 0xa501, 0x65c0, 0x6480, 0xa441,
	0x6c00, 0xacc1, 0xad81, 0x6d40, 0xaf01, 0x6fc0, 0x6e80, 0xae41,
	0xaa01, 0x6ac0, 0x6b80, 0xab41, 0x6900, 0xa9c1, 0xa881, 0x6840,
	0x7800, 0xb8c1, 0xb981, 0x7940, 0xbb01, 0x7bc0, 0x7a80, 0xba41,
	0xbe01, 0x7ec0, 0x7f80, 0xbf41, 0x7d00, 0xbdc1, 0xbc81, 0x7c40,
	0xb401, 0x74c0, 0x7580, 0xb541, 0x7700, 0xb7c1, 0xb681, 0x7640,
	0x7200, 0xb2c1, 0xb381, 0x7340, 0xb101, 0x71c0, 0x7080, 0xb041,
	0x5000, 0x90c1, 0x9181, 0x5140, 0x9301, 0x53c0, 0x5280, 0x9241,
	0x9601, 0x56c0, 0x5780, 0x9741, 0x5500, 0x95c1, 0x9481, 0x5440,
	0x9c01, 0x5cc0, 0x5d80, 0x9d41, 0x5f00, 0x9fc1, 0x9e81, 0x5e40,
	0x5a00, 0x9ac1, 0x9b81, 0x5b40, 0x9901, 0x59c0, 0x5880, 0x9841,
	0x8801, 0x48c0, 0x4980, 0x8941, 0x4b00, 0x8bc1, 0x8a81, 0x4a40,
	0x4e00, 0x8ec1, 0x8f81, 0x4f40, 0x8d01, 0x4dc0, 0x4c80, 0x8c41,
	0x4400, 0x84c1, 0x8581, 0x4540, 0x8701, 0x47c0, 0x4680, 0x8641,
	0x8201, 0x42c0, 0x4380, 0x8341, 0x4100, 0x81c1, 0x8081, 0x4040,
};

static u16 fs1815_checksum(const u8 *p, unsigned int words)
{
	u16 crc = 0;

	while (words--) {
		u16 w = (u16)p[0] | (u16)p[1] << 8;
		u16 x = w ^ crc;
		u16 t1 = fs1815_crc_tab[x & 0xff];

		crc = fs1815_crc_tab[(t1 & 0xff) ^ (x >> 8)] ^ (t1 >> 8);
		p += 2;
	}
	return crc;
}

/*
 * Apply a table entry: read-modify-write a field, or a direct write.
 * addr encoding: reg | shift<<8 | (width-1)<<12
 */
static int fs1815_apply_entry(struct fs1815 *fs, u16 addr, u16 val)
{
	u8 reg = addr & 0xff;
	unsigned int shift = (addr >> 8) & 0xf;
	unsigned int width = ((addr >> 12) & 0xf) + 1;
	u16 mask, cur, new;
	int ret;

	/* 0xf0xx decodes to shift 0 / width 16: a plain 16-bit write */
	if (addr >= 0xf000 && !(addr & 0xf00))
		return fs1815_wr(fs, reg, val);

	ret = fs1815_rd(fs, reg, &cur);
	if (ret)
		return ret;

	mask = (u16)((width >= 16 ? 0xffff : ((1u << width) - 1)) << shift);
	new = (cur & ~mask) | ((val << shift) & mask);
	return fs1815_wr(fs, reg, new);
}

/*
 * Container layout (matches the vendor fsm_init_dev_list /
 * fsm_write_reg_tbl, verified byte-exact against the stock fs1815.fsm):
 *
 *  header: +0x1a u16 ndev, index { u16 off, u16 type } @ +0x1c
 *     type 0 = dev_list (one per amplifier position)
 *  dev_list table:
 *     +0x1a u16 nindex, index { u16 off, u16 type } @ +0x28,
 *     base = table + 0x28 + off:
 *       type 1 SPK_INFO : u16 count, u16 vals[] (vals[1] = tcoef)
 *       type 2 REG_COMMON: u16 count, { u16 addr, u16 val } x count
 *       type 3 REG_SCENES : u16 count, { u16 scene, u16 addr, u16 val }
 *     +0x1e u16 position (0x34..0x37, matches DT foursemi,dev-addr)
 */
static const u8 *fs1815_find_table(const u8 *img, size_t size, u32 pos)
{
	u16 n, i;

	if (size < 0x1c)
		return NULL;
	n = get_unaligned_le16(img + 0x1a);
	for (i = 0; i < n; i++) {
		const u8 *d = img + 0x1c + (size_t)i * 4;
		const u8 *tbl;
		u16 off;

		if (get_unaligned_le16(d + 2) != 0) /* DEV_INFO */
			continue;
		off = get_unaligned_le16(d);
		if ((size_t)off + 0x40 > size)
			continue;
		tbl = img + off;
		if (get_unaligned_le16(tbl + 0x1e) == (u16)pos)
			return tbl;
	}
	return NULL;
}

/* locate a typed sub-table inside the matched dev_list table */
static const u8 *fs1815_table_entry(const u8 *tbl, u16 type)
{
	u16 n = get_unaligned_le16(tbl + 0x1a);
	u16 i;

	if (n > 16)
		return NULL;
	for (i = 0; i < n; i++) {
		const u8 *e = tbl + 0x28 + (size_t)i * 4;

		if (get_unaligned_le16(e + 2) == type)
			return tbl + 0x28 + get_unaligned_le16(e);
	}
	return NULL;
}

/* REG_COMMON: apply every entry (vendor: fsm_write_reg_tbl(dev, 0xffff)) */
static int fs1815_write_global_tables(struct fs1815 *fs)
{
	const u8 *base;
	u16 count, e;
	int ret = 0;

	if (!fs->tbl)
		return 0;
	base = fs1815_table_entry(fs->tbl, 2);
	if (!base)
		return 0;
	count = get_unaligned_le16(base);
	for (e = 0; e < count; e++) {
		const u8 *en = base + 2 + (size_t)e * 4;

		ret |= fs1815_apply_entry(fs,
			get_unaligned_le16(en),
			get_unaligned_le16(en + 2));
	}
	return ret;
}

/* REG_SCENES: entries whose scene mask intersects the requested mask */
static int fs1815_write_tables(struct fs1815 *fs, u16 scene_mask)
{
	const u8 *base;
	u16 count, e;
	int ret = 0;

	if (!fs->tbl)
		return 0;
	base = fs1815_table_entry(fs->tbl, 3);
	if (!base)
		return 0;
	count = get_unaligned_le16(base);
	for (e = 0; e < count; e++) {
		const u8 *en = base + 2 + (size_t)e * 6;
		u16 sm = get_unaligned_le16(en);

		if (!(sm & scene_mask))
			continue;
		ret |= fs1815_apply_entry(fs,
			get_unaligned_le16(en + 2),
			get_unaligned_le16(en + 4));
	}
	return ret;
}

/* scene bits available on this amplifier (REG_SCENES union) */
static void fs1815_scan_scenes(struct fs1815 *fs)
{
	const u8 *base;
	u16 count, e;
	u16 m = 0;

	fs->scene_mask = 0;
	if (!fs->tbl)
		return;
	base = fs1815_table_entry(fs->tbl, 3);
	if (!base)
		return;
	count = get_unaligned_le16(base);
	for (e = 0; e < count; e++)
		m |= get_unaligned_le16(base + 2 + (size_t)e * 6);
	fs->scene_mask = m;
}

/* SPK_INFO tcoef (vals[1]): speaker temperature coefficient of the preset */
static u16 fs1815_tcoef(struct fs1815 *fs)
{
	const u8 *base;

	if (fs->tbl) {
		base = fs1815_table_entry(fs->tbl, 1);
		if (base && get_unaligned_le16(base) >= 2)
			return get_unaligned_le16(base + 4);
	}
	return 229;
}

static int fs1815_parse_container(const struct firmware *fw)
{
	u16 size, csum, want;

	if (fw->size < 0x1c)
		return -EINVAL;

	size = get_unaligned_le16(fw->data + 0x16);
	if (!size || size != fw->size) {
		pr_err("fs1815: bad container size %u (file %zu)\n",
		       size, fw->size);
		return -EINVAL;
	}

	csum = get_unaligned_le16(fw->data + 0x18);
	want = fs1815_checksum(fw->data + 0x1a, (fw->size - 0x1a) / 2);
	if (csum != want) {
		pr_err("fs1815: checksum mismatch %04x != %04x\n", csum, want);
		return -EINVAL;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* chip bring-up sequences                                             */
/* ------------------------------------------------------------------ */

/* reg 0x10: 2 = init/unlock, 1 = standby, 0 = run; poll 0x0e for ready */
static int fs1815_hw_reset_and_ready(struct fs1815 *fs)
{
	u16 st = 0;
	int try, i;

	for (try = 0; try < 5; try++) {
		fs1815_wr(fs, FS1815_REG_MODE, FS1815_HW_ISP_ENTER);
		fs1815_rd(fs, FS1815_REG_MODE, &st);
		msleep(15);
		fs1815_wr(fs, FS1815_REG_MODE, FS1815_HW_STANDBY);
		for (i = 0; i < 10; i++) {
			fs1815_rd(fs, FS1815_REG_STATUS, &st);
			if (st == 3 || st == 0x300)
				return 0;
			msleep(2);
		}
	}
	dev_err(fs->dev, "chip not ready (status=0x%x)\n", st);
	return -EIO;
}

/*
 * Stereo channel select (port of Android fsm_swap_channel()/fsm_set_bf()
 * with bitfield addr0x1304 = reg0x04, bits3-4; rotation0 mask0x0c).
 * Right-column positions (0x34/0x35) -> field2, left-column -> field1.
 * Without this the amps power up but pass no audio (verified).
 */
static int fs1815_channel_select(struct fs1815 *fs)
{
	static const u8 regs[] = { 0x04, 0x17 };
	u16 field = (fs->dev_addr == 0x34 || fs->dev_addr == 0x35) ? 2 : 1;
	int i, ret = 0;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		u16 val;

		ret = fs1815_rd(fs, regs[i], &val);
		if (ret)
			return ret;
		val = (val & ~0x0018) | (field << 3);
		ret = fs1815_wr(fs, regs[i], val);
		if (ret)
			return ret;
	}
	return 0;
}

/* per-column input channel: reg0x19 =0x0a right column,0x09 left column */
static int fs1815_set_channel(struct fs1815 *fs)
{
	u16 want = (fs->dev_addr == 0x34 || fs->dev_addr == 0x35) ? 0x0a : 0x09;
	u16 val;
	int ret;

	ret = fs1815_rd(fs, 0x19, &val);
	if (ret)
		return ret;
	val = (val & ~0x001f) | (want & 0x1f);
	return fs1815_wr(fs, 0x19, val);
}

static int fs1815_reg_init(struct fs1815 *fs)
{
	int ret;

	ret = fs1815_hw_reset_and_ready(fs);
	if (ret)
		return ret;

	/*
	 * SPKCOEF: speaker temperature coefficient from the preset's
	 * SPK_INFO (stock fs1815.fsm "M84": tcoef = 229), written as
	 * value<<1 like the vendor driver.
	 */
	ret = fs1815_wr(fs, FS1815_REG_SRATE, fs1815_tcoef(fs) << 1);
	if (ret)
		return ret;

	/* global register tables, then the scene-0 tables */
	ret = fs1815_write_global_tables(fs);
	if (ret)
		return ret;
	ret = fs1815_write_tables(fs, BIT(fs->cur_scene));
	if (ret)
		return ret;
	return fs1815_set_channel(fs);
}

static int fs1815_start_up(struct fs1815 *fs)
{
	int ret;

	if (fs->hw_ver == 0x11) {
		ret = fs1815_wr(fs, 0xbc, 0x9433);
		if (ret)
			return ret;
	}
	/* stereo channel select BEFORE enabling the output */
	ret = fs1815_channel_select(fs);
	if (ret)
		return ret;
	ret = fs1815_wr(fs, FS1815_REG_CFG, FS1815_HW_RUN_CFG);
	if (ret)
		return ret;
	ret = fs1815_wr(fs, FS1815_REG_MODE, FS1815_HW_RUN);
	if (ret)
		return ret;

	msleep(10);
	fs->state = FS1815_STATE_RUNNING;
	return 0;
}

static int fs1815_shut_down(struct fs1815 *fs)
{
	int ret;

	ret = fs1815_wr(fs, FS1815_REG_MODE, FS1815_HW_STANDBY);
	ret |= fs1815_wr(fs, FS1815_REG_CFG, 0);
	msleep(10);
	fs->state = FS1815_STATE_IDLE;
	return ret;
}

static int fs1815_chip_on(struct fs1815 *fs)
{
	int ret;

	mutex_lock(&fs->lock);
	if (!fs->fw_ready) {
		mutex_unlock(&fs->lock);
		return -EAGAIN;
	}
	ret = fs1815_reg_init(fs);
	if (!ret)
		ret = fs1815_start_up(fs);
	mutex_unlock(&fs->lock);
	return ret;
}

static int fs1815_set_scene(struct fs1815 *fs, u16 scene)
{
	bool was_on;
	int ret = 0;

	if (scene > 15)
		return -EINVAL;

	mutex_lock(&fs->lock);
	if (!fs->fw_ready) {
		mutex_unlock(&fs->lock);
		return -EAGAIN;
	}
	if (scene == fs->cur_scene) {
		mutex_unlock(&fs->lock);
		return 0;
	}
	/* restart the chip around the preset switch (vendor behaviour) */
	was_on = fs->state == FS1815_STATE_RUNNING;
	if (was_on)
		fs1815_shut_down(fs);

	fs->cur_scene = scene;
	ret = fs1815_write_tables(fs, BIT(scene));

	if (was_on)
		ret |= fs1815_start_up(fs);
	else
		fs->state = FS1815_STATE_IDLE;

	mutex_unlock(&fs->lock);
	return ret;
}

/* ------------------------------------------------------------------ */
/* firmware loading (one container for the whole system)               */
/* ------------------------------------------------------------------ */

static void fs1815_fw_init_devices(void)
{
	struct fs1815 *fs;

	list_for_each_entry(fs, &fs1815_fw.devices, list) {
		mutex_lock(&fs->lock);
		if (fs->fw_ready) {
			mutex_unlock(&fs->lock);
			continue;
		}
		fs->tbl = fs1815_find_table(fs1815_fw.fw->data,
					    fs1815_fw.fw->size, fs->dev_addr);
		if (!fs->tbl)
			dev_err(fs->dev, "no dev_list for position 0x%02x\n",
				fs->dev_addr);
		fs->fw_ready = true;
		fs1815_scan_scenes(fs);
		mutex_unlock(&fs->lock);

		if (fs1815_chip_on(fs))
			dev_err(fs->dev, "init after firmware failed\n");
		else
			dev_info(fs->dev,
				 "FS1815 id=0x%03x hw=0x%02x ready\n",
				 fs->chip_id, fs->hw_ver);
	}
}

static void fs1815_fw_cb(const struct firmware *fw, void *context)
{
	int ret;

	mutex_lock(&fs1815_fw.lock);
	if (!fw) {
		pr_err("fs1815: firmware %s not found\n", FS1815_FW_NAME);
		goto out;
	}
	ret = fs1815_parse_container(fw);
	if (ret) {
		release_firmware(fw);
		goto out;
	}
	fs1815_fw.fw = fw;
	fs1815_fw.valid = true;
out:
	fs1815_fw.loading = false;
	mutex_unlock(&fs1815_fw.lock);

	if (fs1815_fw.valid)
		fs1815_fw_init_devices();
}

static int fs1815_request_fw(void)
{
	int ret;

	mutex_lock(&fs1815_fw.lock);
	if (fs1815_fw.valid) {
		mutex_unlock(&fs1815_fw.lock);
		return 0;
	}
	if (fs1815_fw.loading) {
		mutex_unlock(&fs1815_fw.lock);
		return -EAGAIN;
	}
	fs1815_fw.loading = true;
	mutex_unlock(&fs1815_fw.lock);

	ret = request_firmware_nowait(THIS_MODULE, true, FS1815_FW_NAME,
				      NULL, GFP_KERNEL, NULL, fs1815_fw_cb);
	if (ret) {
		mutex_lock(&fs1815_fw.lock);
		fs1815_fw.loading = false;
		mutex_unlock(&fs1815_fw.lock);
	}
	return ret;
}

/* ------------------------------------------------------------------ */
/* sysfs                                                               */
/* ------------------------------------------------------------------ */

static ssize_t chip_id_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);

	return sysfs_emit(buf, "0x%03x\n", fs->chip_id);
}

static ssize_t state_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);
	const char *s;

	switch (fs->state) {
	case FS1815_STATE_RUNNING:	s = "running"; break;
	default:			s = "idle";    break;
	}
	return sysfs_emit(buf, "%s\n", s);
}

static ssize_t scene_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);

	return sysfs_emit(buf, "%u\n", fs->cur_scene);
}

static ssize_t scene_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);
	unsigned int v;
	int ret;

	if (kstrtouint(buf, 0, &v))
		return -EINVAL;
	ret = fs1815_set_scene(fs, v);
	return ret ? ret : count;
}

static ssize_t regs_show(struct device *dev,
			 struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);
	static const u8 regs[] = {
		0x04, 0x07, 0x08, 0x0e, 0x10, 0x11, 0x14, 0x17, 0x18, 0x19,
		0x1f, 0x20, 0x22, 0x23, 0x2a, 0x3e, 0x3f, 0x4c, 0x58, 0x59,
		0x5a, 0x5b, 0x5c, 0x88, 0x89, 0xb8, 0xbc, 0x5d,
	};
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		u16 v = 0;

		fs1815_rd(fs, regs[i], &v);
		n += scnprintf(buf + n, 512 - n, "0x%02x=%04x ", regs[i], v);
	}
	n += scnprintf(buf + n, 512 - n, "\n");
	return n;
}

static ssize_t amp_power_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);

	return sysfs_emit(buf, "%d\n", fs->state == FS1815_STATE_RUNNING);
}

static ssize_t amp_power_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct fs1815 *fs = i2c_get_clientdata(client);
	unsigned int v;
	int ret;

	if (kstrtouint(buf, 0, &v))
		return -EINVAL;

	mutex_lock(&fs->lock);
	if (v)
		ret = fs->fw_ready ? fs1815_start_up(fs) : -EAGAIN;
	else
		ret = fs1815_shut_down(fs);
	mutex_unlock(&fs->lock);
	return ret ? ret : count;
}

static DEVICE_ATTR_RO(chip_id);
static DEVICE_ATTR_RO(state);
static DEVICE_ATTR_RW(scene);
static DEVICE_ATTR_RW(amp_power);
static DEVICE_ATTR_RO(regs);

static struct attribute *fs1815_attrs[] = {
	&dev_attr_chip_id.attr,
	&dev_attr_state.attr,
	&dev_attr_scene.attr,
	&dev_attr_amp_power.attr,
	&dev_attr_regs.attr,
	NULL,
};
static const struct attribute_group fs1815_group = {
	.attrs = fs1815_attrs,
};

/* ------------------------------------------------------------------ */
/* probe / remove                                                      */
/* ------------------------------------------------------------------ */

static int fs1815_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct fs1815 *fs;
	u16 id = 0, hw = 0;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	fs = devm_kzalloc(dev, sizeof(*fs), GFP_KERNEL);
	if (!fs)
		return -ENOMEM;

	fs->client = client;
	fs->dev = dev;
	fs->dev_addr = 0;
	mutex_init(&fs->lock);
	INIT_LIST_HEAD(&fs->list);
	i2c_set_clientdata(client, fs);

	/* preset position from DT (u32 cell, big-endian:0x34..0x37) */
	of_property_read_u32(dev->of_node, "foursemi,dev-addr", &fs->dev_addr);

	/*
	 * Reset line: the two chips on each bus share one GPIO. The first
	 * chip to probe owns the line (and pulses it for both); the sibling
	 * gets -EBUSY and simply skips its own pulse, like the vendor
	 * driver does.
	 */
	fs->rst = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(fs->rst)) {
		int err = PTR_ERR(fs->rst);

		if (err == -EBUSY) {
			dev_info(dev, "shared reset line owned by sibling\n");
			fs->rst = NULL;
		} else {
			dev_err(dev, "reset gpio: %d\n", err);
			return err;
		}
	}

	/*
	 * Hardware reset. reset-gpios is GPIO_ACTIVE_LOW in the DT and the
	 * amplifiers run with the line released (physical HIGH) - the same
	 * state the stock driver leaves it in (gpiod_direction_output_raw
	 * with 1).  Hold asserted (logical 1 = physical low) for 10 ms,
	 * then release (logical 0 = physical high).
	 *
	 * Leaving the line asserted (physical low) keeps the output stage
	 * hardware-shutdown: I2C stays alive, every register reads back
	 * normally and the driver reports "running", but no audio comes out.
	 */
	if (fs->rst) {
		gpiod_set_value_cansleep(fs->rst, 1);
		msleep(10);
		gpiod_set_value_cansleep(fs->rst, 0);
		msleep(1);
	}

	/* identify silicon */
	ret = fs1815_rd(fs, FS1815_REG_ID, &id);
	if (ret) {
		dev_err(dev, "chip id read failed\n");
		return ret;
	}
	/*
	 * The vendor detect switch keys off the low byte only:
	 * 0x12 = FS1815 silicon (0x5b0x family flag is informational).
	 */
	if ((id & 0xff) != FS1815_ID_PART) {
		dev_err(dev, "unexpected chip id 0x%03x\n", id);
		return -ENODEV;
	}
	fs->chip_id = id;

	/* vendor pre-step: enter ISP mode when silicon reports 0x..12 */
	if ((id & 0xff) == FS1815_ID_PART) {
		fs1815_wr(fs, FS1815_REG_MODE, FS1815_HW_ISP_ENTER);
		msleep(15);
	}

	fs1815_rd(fs, FS1815_REG_HWVER, &hw);
	fs->hw_ver = hw & 0xff;

	fs->srate_bits = fs1815_srate_bits(48000);
	fs->cur_scene = 0;
	fs->scene_mask = 0xffff;
	fs->state = FS1815_STATE_IDLE;

	ret = fs1815_request_fw();
	if (ret && ret != -EAGAIN)
		return ret;

	ret = sysfs_create_group(&dev->kobj, &fs1815_group);
	if (ret) {
		dev_err(dev, "sysfs group failed: %d\n", ret);
		return ret;
	}

	mutex_lock(&fs1815_fw.lock);
	list_add_tail(&fs->list, &fs1815_fw.devices);
	mutex_unlock(&fs1815_fw.lock);

	/* firmware may already be parsed (we are the Nth chip) */
	if (fs1815_fw.valid)
		fs1815_fw_init_devices();

	dev_info(dev, "FS1815 at 0x%02x (pos0x%02x, id0x%03x, hw0x%02x)\n",
		 client->addr, fs->dev_addr, fs->chip_id, fs->hw_ver);
	return 0;
}

static void fs1815_remove(struct i2c_client *client)
{
	struct fs1815 *fs = i2c_get_clientdata(client);

	sysfs_remove_group(&client->dev.kobj, &fs1815_group);

	/* hold the (shared) reset line asserted on unload, like the vendor */
	if (fs->rst)
		gpiod_set_value_cansleep(fs->rst, 1);

	mutex_lock(&fs->lock);
	if (fs->state == FS1815_STATE_RUNNING)
		fs1815_shut_down(fs);
	mutex_unlock(&fs->lock);

	mutex_lock(&fs1815_fw.lock);
	list_del(&fs->list);
	mutex_unlock(&fs1815_fw.lock);
}

static const struct of_device_id fs1815_of_match[] = {
	{ .compatible = "foursemi,fs1815" },
	{ }
};
MODULE_DEVICE_TABLE(of, fs1815_of_match);

static const struct i2c_device_id fs1815_id[] = {
	{ "fs1815", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, fs1815_id);

static struct i2c_driver fs1815_driver = {
	.driver = {
		.name = "fs1815",
		.of_match_table = fs1815_of_match,
	},
	.probe = fs1815_probe,
	.remove = fs1815_remove,
	.id_table = fs1815_id,
};

module_i2c_driver(fs1815_driver);

MODULE_DESCRIPTION("Foursemi FS1815 smart speaker amplifier (xun)");
MODULE_LICENSE("GPL v2");

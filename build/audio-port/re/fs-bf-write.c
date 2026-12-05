/*
 * fs-bf-write -- glibc/aarch64 tool to program the FS1815 stereo channel
 * select field (register 0x04/0x17, bits 3-4), ported from Android's
 * fsm_swap_channel()/fsm_set_bf() (REA ev_73577fb2 / ev_a93851c4).
 *
 * Uses raw I2C_RDWR so the 16-bit register is big-endian, matching the
 * vendor driver. i2cset -w is NOT usable here: it swaps the two bytes.
 *
 * Build: aarch64-linux-gnu-gcc -O2 -static -o fs-bf-write fs-bf-write.c
 * Usage (as root on the Linux boot):
 *   fs-bf-write read     -- dump current registers
 *   fs-bf-write apply    -- save originals and write Android 0-degree values
 *   fs-bf-write restore  -- restore saved originals
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <unistd.h>

#define BACKUP "/var/lib/xun-fs1815-backup.txt"

struct amp { int bus; uint8_t addr; uint8_t field; };
static const struct amp amps[] = {
	{ 2, 0x34, 2 }, { 2, 0x35, 2 },	/* positions 1,2 -> field 2 at 0 deg */
	{ 3, 0x34, 1 }, { 3, 0x35, 1 },	/* positions 8,4 -> field 1 at 0 deg */
};
static const uint8_t regs[] = { 0x04, 0x17 };

static int read16(int fd, uint8_t addr, uint8_t reg, uint16_t *val)
{
	uint8_t buf[2] = { 0, 0 };
	struct i2c_msg msgs[2] = {
		{ .addr = addr, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = addr, .flags = I2C_M_RD, .len = 2, .buf = buf },
	};
	struct i2c_rdwr_ioctl_data rdwr = { .msgs = msgs, .nmsgs = 2 };

	if (ioctl(fd, I2C_RDWR, &rdwr) != 2)
		return -errno;
	*val = ((uint16_t)buf[0] << 8) | buf[1];
	return 0;
}

static int write16(int fd, uint8_t addr, uint8_t reg, uint16_t val)
{
	uint8_t buf[3] = { reg, (uint8_t)(val >> 8), (uint8_t)(val & 0xff) };
	struct i2c_msg msg = { .addr = addr, .flags = 0, .len = 3, .buf = buf };
	struct i2c_rdwr_ioctl_data rdwr = { .msgs = &msg, .nmsgs = 1 };

	if (ioctl(fd, I2C_RDWR, &rdwr) != 1)
		return -errno;
	return 0;
}

static int open_bus(int bus)
{
	char path[32];
	int fd;

	snprintf(path, sizeof(path), "/dev/i2c-%d", bus);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "open %s: %s\n", path, strerror(errno));
		return -1;
	}
	return fd;
}

static void do_read(void)
{
	unsigned int i;
	int j;

	for (i = 0; i < sizeof(amps)/sizeof(amps[0]); i++) {
		int fd = open_bus(amps[i].bus);
		if (fd < 0) continue;
		if (ioctl(fd, I2C_SLAVE_FORCE, amps[i].addr) < 0) {
			perror("I2C_SLAVE_FORCE");
			close(fd);
			continue;
		}
		printf("i2c-%d 0x%02x:", amps[i].bus, amps[i].addr);
		for (j = 0; j < (int)sizeof(regs); j++) {
			uint16_t val = 0;
			int rc = read16(fd, amps[i].addr, regs[j], &val);
			printf(" 0x%02x=%s%04x%s", regs[j],
			       rc ? "!" : "", val, rc ? "!" : "");
		}
		printf("\n");
		close(fd);
	}
}

static void do_apply(void)
{
	FILE *f = fopen(BACKUP, "w");
	unsigned int i;
	int j;

	if (!f) {
		fprintf(stderr, "open %s: %s\n", BACKUP, strerror(errno));
		return;
	}
	for (i = 0; i < sizeof(amps)/sizeof(amps[0]); i++) {
		int fd = open_bus(amps[i].bus);
		if (fd < 0) continue;
		if (ioctl(fd, I2C_SLAVE_FORCE, amps[i].addr) < 0) {
			perror("I2C_SLAVE_FORCE");
			close(fd);
			continue;
		}
		for (j = 0; j < (int)sizeof(regs); j++) {
			uint16_t cur = 0, neu;
			if (read16(fd, amps[i].addr, regs[j], &cur)) {
				fprintf(stderr, "read failed i2c-%d 0x%02x 0x%02x\n",
					amps[i].bus, amps[i].addr, regs[j]);
				continue;
			}
			fprintf(f, "%d 0x%02x 0x%02x 0x%04x\n",
				amps[i].bus, amps[i].addr, regs[j], cur);
			neu = (cur & ~0x0018) | ((uint16_t)amps[i].field << 3);
			if (write16(fd, amps[i].addr, regs[j], neu))
				fprintf(stderr, "write failed i2c-%d 0x%02x 0x%02x\n",
					amps[i].bus, amps[i].addr, regs[j]);
			else
				printf("i2c-%d 0x%02x 0x%02x: %04x -> %04x (field=%u)\n",
				       amps[i].bus, amps[i].addr, regs[j],
				       cur, neu, amps[i].field);
		}
		close(fd);
	}
	fclose(f);
	printf("Originales guardados en %s. Prueba un tono estereo.\n", BACKUP);
}

static void do_restore(void)
{
	FILE *f = fopen(BACKUP, "r");
	int bus, addr, reg, val;

	if (!f) {
		fprintf(stderr, "no hay copia en %s: %s\n", BACKUP, strerror(errno));
		return;
	}
	while (fscanf(f, "%d %x %x %x", &bus, &addr, &reg, &val) == 4) {
		int fd = open_bus(bus);
		if (fd < 0) continue;
		if (ioctl(fd, I2C_SLAVE_FORCE, (uint8_t)addr) < 0) {
			perror("I2C_SLAVE_FORCE");
			close(fd);
			continue;
		}
		if (!write16(fd, (uint8_t)addr, (uint8_t)reg, (uint16_t)val))
			printf("restaurado i2c-%d 0x%02x 0x%02x = %04x\n",
			       bus, addr, reg, val);
		close(fd);
	}
	fclose(f);
}

int main(int argc, char **argv)
{
	if (geteuid() != 0) {
		fprintf(stderr, "ejecutar como root\n");
		return 1;
	}
	if (argc != 2) {
		fprintf(stderr, "uso: %s [read|apply|restore]\n", argv[0]);
		return 2;
	}
	if (!strcmp(argv[1], "read")) do_read();
	else if (!strcmp(argv[1], "apply")) do_apply();
	else if (!strcmp(argv[1], "restore")) do_restore();
	else {
		fprintf(stderr, "uso: %s [read|apply|restore]\n", argv[0]);
		return 2;
	}
	return 0;
}

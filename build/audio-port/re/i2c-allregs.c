/* Dump all 256 FS1815 registers (raw I2C, big-endian 16-bit values). */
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

int main(int argc, char **argv)
{
	int bus, fd;
	unsigned int addr;
	int reg;

	if (argc != 3) {
		fprintf(stderr, "usage: %s /dev/i2c-N 0xADDR\n", argv[0]);
		return 2;
	}
	fd = open(argv[1], O_RDWR);
	if (fd < 0) { perror("open"); return 1; }
	addr = (unsigned int)strtoul(argv[2], NULL, 0) & 0x7f;
	if (ioctl(fd, I2C_SLAVE_FORCE, addr) < 0) { perror("I2C_SLAVE_FORCE"); return 1; }

	for (reg = 0; reg < 256; reg++) {
		uint8_t r = (uint8_t)reg, buf[2] = { 0, 0 };
		struct i2c_msg msgs[2] = {
			{ .addr = addr, .flags = 0, .len = 1, .buf = &r },
			{ .addr = addr, .flags = I2C_M_RD, .len = 2, .buf = buf },
		};
		struct i2c_rdwr_ioctl_data rdwr = { .msgs = msgs, .nmsgs = 2 };
		if (ioctl(fd, I2C_RDWR, &rdwr) == 2)
			printf("%02X %02X%02X\n", reg, buf[0], buf[1]);
		else
			printf("%02X ----\n", reg);
	}
	close(fd);
	return 0;
}

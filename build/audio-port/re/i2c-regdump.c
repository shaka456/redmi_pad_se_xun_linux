/* Small aarch64 static tool to dump FS1815 registers over Linux I2C ioctl. */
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
	static const uint8_t regs[] = {
		0x01, 0x02, 0x04, 0x0e, 0x10, 0x11, 0x14,
		0x17, 0x18, 0x19, 0x1f, 0x20, 0x5a
	};
	int bus, addr, i;
	unsigned int a;

	if (argc != 3) {
		fprintf(stderr, "usage: %s /dev/i2c-N 0xADDR\n", argv[0]);
		return 2;
	}
	bus = open(argv[1], O_RDWR);
	if (bus < 0) {
		perror("open");
		return 1;
	}
	a = (unsigned int)strtoul(argv[2], NULL, 0);
	addr = (int)(a & 0x7f);
	if (ioctl(bus, I2C_SLAVE_FORCE, addr) < 0) {
		perror("I2C_SLAVE_FORCE");
		return 1;
	}
	printf("%s 0x%02x:", argv[1], addr);
	for (i = 0; i < (int)sizeof(regs); i++) {
		uint8_t reg = regs[i];
		uint8_t buf[2] = { 0, 0 };
		uint16_t val = 0xffff;
		struct i2c_msg msgs[2] = {
			{ .addr = addr, .flags = 0, .len = 1, .buf = &reg },
			{ .addr = addr, .flags = I2C_M_RD, .len = 2, .buf = buf },
		};
		struct i2c_rdwr_ioctl_data rdwr = { .msgs = msgs, .nmsgs = 2 };

		if (ioctl(bus, I2C_RDWR, &rdwr) == 2)
			val = ((uint16_t)buf[0] << 8) | buf[1];
		printf(" 0x%02x=%04x", reg, val);
	}
	printf("\n");
	close(bus);
	return 0;
}

/* xun initramfs key reader: Volume Up/Down move, Power selects.
 * Opens ALL /dev/input/event* devices and filters by keycode only, so it does
 * not depend on sysfs device names (which differ at boot time in initramfs).
 * Prints exactly UP / DOWN / SELECT to stdout. Everything else goes to stderr
 * (redirected to /dev/kmsg by the init script).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <dirent.h>
#include <stdint.h>

struct input_event {
	struct { uint64_t sec; uint64_t usec; } time;
	uint16_t type;
	uint16_t code;
	int32_t value;
};
#define EV_KEY 0x01
#define KEY_VOLUMEUP 114
#define KEY_VOLUMEDOWN 115
#define KEY_POWER 116
#define MAXDEV 32

int main(void)
{
	struct pollfd pfds[MAXDEV];
	int n = 0, i;
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	if (!d) { fprintf(stderr, "keymenu: no /dev/input\n"); return 1; }
	while ((e = readdir(d)) && n < MAXDEV) {
		char path[64], name[128] = "?";
		if (strncmp(e->d_name, "event", 5)) continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		int fd = open(path, O_RDONLY | O_NONBLOCK);
		if (fd < 0) continue;
		/* sysfs name for debug */
		char sp[160];
		snprintf(sp, sizeof(sp), "/sys/class/input/%s/device/name", e->d_name);
		FILE *f = fopen(sp, "r");
		if (f) { if (fgets(name, sizeof(name), f)) { size_t l=strlen(name); if(l&&name[l-1]=='\n')name[l-1]=0; } fclose(f); }
		fprintf(stderr, "keymenu: %s = %s\n", e->d_name, name);
		pfds[n].fd = fd;
		pfds[n].events = POLLIN;
		n++;
	}
	closedir(d);
	if (n == 0) { fprintf(stderr, "keymenu: sin devices\n"); return 1; }

	/* drain stale events */
	for (i = 0; i < n; i++) {
		struct input_event ev;
		while (read(pfds[i].fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {}
	}

	for (;;) {
		if (poll(pfds, n, -1) < 0) continue;
		for (i = 0; i < n; i++) {
			if (!(pfds[i].revents & POLLIN)) continue;
			struct input_event ev;
			while (read(pfds[i].fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
				if (ev.type != EV_KEY || ev.value == 2) continue;
				if (ev.code == KEY_VOLUMEUP && ev.value == 1) {
					fprintf(stderr, "keymenu: VOLUP\n");
					printf("UP\n"); fflush(stdout);
				} else if (ev.code == KEY_VOLUMEDOWN && ev.value == 1) {
					fprintf(stderr, "keymenu: VOLDOWN\n");
					printf("DOWN\n"); fflush(stdout);
				} else if (ev.code == KEY_POWER && ev.value == 1) {
					/* wait for release before SELECT */
					struct pollfd p = { .fd = pfds[i].fd, .events = POLLIN };
					int t;
					for (t = 0; t < 10; t++) {
						if (poll(&p, 1, 500) <= 0) continue;
						struct input_event e2;
						while (read(p.fd, &e2, sizeof(e2)) == (ssize_t)sizeof(e2)) {
							if (e2.type == EV_KEY && e2.code == KEY_POWER && e2.value == 0) {
								fprintf(stderr, "keymenu: POWER release\n");
								printf("SELECT\n"); fflush(stdout);
								for (int j = 0; j < n; j++) close(pfds[j].fd);
								return 0;
							}
						}
					}
					fprintf(stderr, "keymenu: POWER (sin release)\n");
					printf("SELECT\n"); fflush(stdout);
					for (int j = 0; j < n; j++) close(pfds[j].fd);
					return 0;
				}
			}
		}
	}
}

/* SPDX-License-Identifier: GPL-2.0 */
/*
 * xun-audioctl - CLI for libxunaudio (Redmi Pad SE quad speakers).
 *
 *   xun-audioctl apply             full four-speaker state
 *   xun-audioctl test rd|ru|lu|ld  single-corner isolation test
 *   xun-audioctl test all          same as apply
 *   xun-audioctl status            DAPM + amp state (needs root for DAPM)
 *   xun-audioctl scene N           set scene on all amps
 *   xun-audioctl power on|off      power all amps
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xun_audio.h"

static void usage(const char *argv0)
{
	fprintf(stderr,
		"usage: %s [--card N] apply|status|scene N|power on|off|"
		" test rd|ru|lu|ld|all\n", argv0);
	exit(2);
}

int main(int argc, char **argv)
{
	int card = 0, argi = 1, ret = 0;

	if (argc > 2 && strcmp(argv[1], "--card") == 0) {
		card = atoi(argv[2]);
		argi = 3;
	}
	if (argi >= argc)
		usage(argv[0]);

	if (strcmp(argv[argi], "apply") == 0) {
		ret = xun_apply_state(card);
		if (ret)
			fprintf(stderr, "apply finished with errors (%d)\n",
				ret);
		else
			printf("quad-speaker state applied (card %d)\n", card);
	} else if (strcmp(argv[argi], "status") == 0) {
		ret = xun_print_status(card);
	} else if (strcmp(argv[argi], "scene") == 0 && argi + 1 < argc) {
		unsigned int s = atoi(argv[argi + 1]);
		int i;

		for (i = 0x34; i <= 0x37; i++) {
			ret = xun_amp_set_scene(i, s);
			if (ret)
				fprintf(stderr, "amp dev %d: %s\n", i,
					strerror(-ret));
		}
		if (!ret)
			printf("scene %u set on all amps\n", s);
	} else if (strcmp(argv[argi], "power") == 0 && argi + 1 < argc) {
		int on = strcmp(argv[argi + 1], "on") == 0;
		int i;

		for (i = 0x34; i <= 0x37; i++) {
			ret = xun_amp_set_power(i, on);
			if (ret)
				fprintf(stderr, "amp dev %d: %s\n", i,
					strerror(-ret));
		}
		if (!ret)
			printf("amps powered %s\n", on ? "on" : "off");
	} else if (strcmp(argv[argi], "test") == 0 && argi + 1 < argc) {
		enum xun_corner c;

		if (strcmp(argv[argi + 1], "rd") == 0)
			c = XUN_CORNER_RD;
		else if (strcmp(argv[argi + 1], "ru") == 0)
			c = XUN_CORNER_RU;
		else if (strcmp(argv[argi + 1], "lu") == 0)
			c = XUN_CORNER_LU;
		else if (strcmp(argv[argi + 1], "ld") == 0)
			c = XUN_CORNER_LD;
		else if (strcmp(argv[argi + 1], "all") == 0)
			c = XUN_CORNER_ALL;
		else
			usage(argv[0]);

		ret = xun_set_corner(card, c);
		if (ret)
			fprintf(stderr, "test failed (%d)\n", ret);
		else if (c == XUN_CORNER_ALL)
			printf("all speakers selected\n");
		else
			printf("corner %s isolated: play sound now\n",
			       argv[argi + 1]);
	} else {
		usage(argv[0]);
	}

	return ret ? 1 : 0;
}

/*
 * xun-mfc-payload -- glibc port of the AudioReach/PAL MFC payload builder
 * used by the Xiaomi Redmi Pad SE (xun) Android audio HAL.
 *
 * Reverse engineered with REA/Ghidra from /vendor/lib64/libar-pal.so:
 *   PayloadBuilder::payloadMFCConfig    @ 0x39c3ac (ev_201e46bda2f77...)
 *   Session::handleDeviceRotation       @ 0x39a468 (ev_95d451de0bb16f...)
 *   SessionAlsaUtils::setMixerParameter @ 0x3c9ee0 (ev_196b923104bbbf...)
 *
 * Android swaps the stereo channels by sending PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT
 * (0x08001024) to the MFC module instance with channel_mapping = {2,1}
 * instead of {1,2}.  Linux 7.3.5 already defines the very same param id in
 * sound/soc/qcom/qdsp6/audioreach.h, so no Android .so needs to be ported:
 * this small glibc program just builds (and optionally writes) the payload.
 *
 * Build (aarch64 glibc, for the tablet):
 *   aarch64-linux-gnu-gcc -O2 -Wall -o xun-mfc-payload xun-mfc-payload.c
 * Build (host, for quick payload checks):
 *   gcc -O2 -Wall -o xun-mfc-payload.host xun-mfc-payload.c
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <sound/asound.h>

#define PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT 0x08001024u

struct payload {
	uint32_t module_instance_id;
	uint32_t param_id;
	uint32_t param_size;
	uint32_t error_code;
	uint32_t sample_rate;
	uint16_t bit_width;
	uint16_t num_channels;
	uint16_t channel_mapping[8];
	unsigned char pad[16];
};

/* Replicates the size arithmetic in payloadMFCConfig:
 *   alloc = num_channels*2 + 0x18 + ((-num_channels*2) & 6) */
static size_t alloc_size(unsigned int channels)
{
	size_t body = (size_t)channels * 2 + 0x18;
	return body + (((-body) & 6u) % 8u);
}

static size_t build_payload(struct payload *p, uint32_t miid,
			    uint32_t sample_rate, uint16_t bit_width,
			    unsigned int channels, int swapped)
{
	unsigned int i;

	memset(p, 0, sizeof(*p));
	p->module_instance_id = miid;
	p->param_id = PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT;
	p->param_size = channels * 2 + 8;
	p->error_code = 0;
	p->sample_rate = sample_rate;
	p->bit_width = bit_width;
	p->num_channels = (uint16_t)channels;
	for (i = 0; i < channels && i < 8; i++)
		p->channel_mapping[i] = swapped ? (uint16_t)(i == 0 ? 2 : 1)
						: (uint16_t)(i + 1);
	return alloc_size(channels);
}

static void dump_hex(const void *buf, size_t len)
{
	const unsigned char *b = buf;
	size_t i;

	for (i = 0; i < len; i++) {
		printf("%02x", b[i]);
		if ((i + 1) % 16 == 0)
			putchar('\n');
		else if ((i + 1) % 2 == 0)
			putchar(' ');
	}
	if (len % 16)
		putchar('\n');
}

/* Userspace equivalent of mixer_get_ctl_by_name() + mixer_ctl_set_array(). */
static int write_alsa_bytes(const char *card_dev, const char *ctl_name,
			    const void *data, size_t len)
{
	struct snd_ctl_elem_value ev;
	struct snd_ctl_elem_info info;
	int fd, n, rc = -1;

	if (len > sizeof(ev.value.bytes.data)) {
		fprintf(stderr, "payload too large for ALSA bytes control\n");
		return -EINVAL;
	}

	fd = open(card_dev, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "open %s: %s\n", card_dev, strerror(errno));
		return -errno;
	}

	memset(&info, 0, sizeof(info));
	for (n = 0; ; n++) {
		info.id.numid = n;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
			break;
		if (info.type == SNDRV_CTL_ELEM_TYPE_BYTES &&
		    strncmp((char *)info.id.name, ctl_name,
			    sizeof(info.id.name)) == 0)
			break;
	}
	if (n > 0 && info.type == SNDRV_CTL_ELEM_TYPE_BYTES &&
	    strncmp((char *)info.id.name, ctl_name, sizeof(info.id.name)) == 0) {
		memset(&ev, 0, sizeof(ev));
		ev.id = info.id;
		/* The kernel UAPI has no length field for bytes controls: the
		 * value is a fixed 512-byte array, so pad with zeroes. */
		memcpy(ev.value.bytes.data, data, len);
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &ev) < 0) {
			fprintf(stderr, "write control %s: %s\n",
				ctl_name, strerror(errno));
			rc = -errno;
		} else {
			printf("wrote %zu bytes to %s\n", len, ctl_name);
			rc = 0;
		}
	} else {
		fprintf(stderr, "bytes control '%s' not found on %s\n",
			ctl_name, card_dev);
		rc = -ENOENT;
	}

	close(fd);
	return rc;
}

static void usage(const char *argv0)
{
	fprintf(stderr,
		"Usage: %s [options]\n"
		"  --rotation N   Android PAL rotation enum 0..3 (default 0)\n"
		"                 N==1 selects swapped channel map {2,1}\n"
		"  --swap         force swapped channel map (override --rotation)\n"
		"  --angle DEG    0/90/180/270 -> rotation enum DEG/90 %% 4\n"
		"  --miid ID      module instance id (default 0)\n"
		"  --rate HZ      sample rate (default 48000)\n"
		"  --bits N       bit width (default 16)\n"
		"  --channels N   channel count (default 2)\n"
		"  --control NAME ALSA bytes control to write (e.g. stream0-setParam)\n"
		"  --card DEV     ALSA control device (default /dev/snd/controlC0)\n"
		"  -o FILE        write raw payload to FILE\n"
		"  -h             this help\n",
		argv0);
}

int main(int argc, char **argv)
{
	struct payload p;
	size_t len;
	uint32_t miid = 0, rate = 48000;
	uint16_t bits = 16;
	unsigned int channels = 2;
	int rotation = 0, swapped = 0, have_angle = 0;
	int angle = 0, i, rc = 0;
	const char *control = NULL, *card = "/dev/snd/controlC0", *outfile = NULL;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--rotation") && i + 1 < argc)
			rotation = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--angle") && i + 1 < argc) {
			angle = atoi(argv[++i]);
			have_angle = 1;
		} else if (!strcmp(argv[i], "--swap"))
			swapped = 1;
		else if (!strcmp(argv[i], "--miid") && i + 1 < argc)
			miid = (uint32_t)strtoul(argv[++i], NULL, 0);
		else if (!strcmp(argv[i], "--rate") && i + 1 < argc)
			rate = (uint32_t)strtoul(argv[++i], NULL, 0);
		else if (!strcmp(argv[i], "--bits") && i + 1 < argc)
			bits = (uint16_t)atoi(argv[++i]);
		else if (!strcmp(argv[i], "--channels") && i + 1 < argc)
			channels = (unsigned int)atoi(argv[++i]);
		else if (!strcmp(argv[i], "--control") && i + 1 < argc)
			control = argv[++i];
		else if (!strcmp(argv[i], "--card") && i + 1 < argc)
			card = argv[++i];
		else if (!strcmp(argv[i], "-o") && i + 1 < argc)
			outfile = argv[++i];
		else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			usage(argv[0]);
			return 2;
		}
	}

	if (have_angle) {
		if (angle % 90 != 0 || angle < 0 || angle > 270) {
			fprintf(stderr, "angle must be 0, 90, 180 or 270\n");
			return 2;
		}
		rotation = (angle / 90) % 4;
	}
	if (rotation < 0 || rotation > 3) {
		fprintf(stderr, "rotation must be 0..3\n");
		return 2;
	}
	if (!swapped)
		swapped = (rotation == 1);

	len = build_payload(&p, miid, rate, bits, channels, swapped);

	printf("miid=0x%08x param_id=0x%08x param_size=%u rate=%u bits=%u "
	       "channels=%u map={",
	       p.module_instance_id, p.param_id, p.param_size,
	       p.sample_rate, p.bit_width, p.num_channels);
	for (unsigned int c = 0; c < channels && c < 8; c++)
		printf("%s%u", c ? "," : "", p.channel_mapping[c]);
	printf("} frame_bytes=%zu\n", len);
	dump_hex(&p, len);

	if (outfile) {
		FILE *f = fopen(outfile, "wb");
		if (!f) {
			fprintf(stderr, "open %s: %s\n", outfile, strerror(errno));
			return 1;
		}
		if (fwrite(&p, 1, len, f) != len) {
			fprintf(stderr, "short write to %s\n", outfile);
			rc = 1;
		}
		fclose(f);
	}

	if (control)
		rc |= write_alsa_bytes(card, control, &p, len);

	return rc;
}

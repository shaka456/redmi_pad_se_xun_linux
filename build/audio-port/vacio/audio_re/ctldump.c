/* ctldump: dump all ALSA mixer controls + values from /dev/snd/controlC0 */
#include <sound/asound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdint.h>

static const char *iface_name(int i)
{
	switch (i) {
	case SNDRV_CTL_ELEM_IFACE_CARD: return "CARD";
	case SNDRV_CTL_ELEM_IFACE_HWDEP: return "HWDEP";
	case SNDRV_CTL_ELEM_IFACE_MIXER: return "MIXER";
	case SNDRV_CTL_ELEM_IFACE_PCM: return "PCM";
	case SNDRV_CTL_ELEM_IFACE_RAWMIDI: return "RAWMIDI";
	case SNDRV_CTL_ELEM_IFACE_TIMER: return "TIMER";
	case SNDRV_CTL_ELEM_IFACE_SEQUENCER: return "SEQ";
	default: return "?";
	}
}

int main(int argc, char **argv)
{
	const char *path = "/dev/snd/controlC0";
	if (argc > 1)
		path = argv[1];

	int fd = open(path, O_RDWR);
	if (fd < 0) {
		perror("open");
		return 1;
	}

	struct snd_ctl_elem_list list;
	memset(&list, 0, sizeof(list));
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
		perror("list");
		return 1;
	}
	unsigned int n = list.count;
	struct snd_ctl_elem_id *ids = calloc(n, sizeof(*ids));
	if (!ids)
		return 1;
	memset(&list, 0, sizeof(list));
	list.space = n;
	list.pids = ids;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
		perror("list2");
		return 1;
	}

	fprintf(stderr, "total controls: %u (returned %u)\n", list.count, list.used);

	for (unsigned int i = 0; i < list.used; i++) {
		struct snd_ctl_elem_info info;
		memset(&info, 0, sizeof(info));
		info.id = ids[i];
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
			continue;

		struct snd_ctl_elem_value val;
		memset(&val, 0, sizeof(val));
		val.id = ids[i];
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0)
			continue;

		printf("%s:%s", iface_name(info.id.iface), info.id.name);
		if (info.id.index)
			printf("#%u", info.id.index);
		printf(" type=");

		switch (info.type) {
		case SNDRV_CTL_ELEM_TYPE_BOOLEAN:
			printf("bool[%u]", info.count);
			for (unsigned int c = 0; c < info.count && c < 128; c++)
				printf(" %ld", val.value.integer.value[c]);
			break;
		case SNDRV_CTL_ELEM_TYPE_INTEGER:
			printf("int[%u]", info.count);
			for (unsigned int c = 0; c < info.count && c < 128; c++)
				printf(" %ld", val.value.integer.value[c]);
			break;
		case SNDRV_CTL_ELEM_TYPE_INTEGER64:
			printf("i64[%u]", info.count);
			for (unsigned int c = 0; c < info.count && c < 64; c++)
				printf(" %lld", val.value.integer64.value[c]);
			break;
		case SNDRV_CTL_ELEM_TYPE_ENUMERATED: {
			printf("enum[%u]", info.count);
			for (unsigned int c = 0; c < info.count && c < 128; c++) {
				unsigned int item = val.value.enumerated.item[c];
				struct snd_ctl_elem_info ni;
				memset(&ni, 0, sizeof(ni));
				ni.id = ids[i];
				ni.value.enumerated.item = item;
				const char *nm = "?";
				if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &ni) == 0 &&
				    item < ni.value.enumerated.items)
					nm = ni.value.enumerated.name;
				printf(" %u=%s", item, nm);
			}
			break;
		}
		case SNDRV_CTL_ELEM_TYPE_BYTES:
			printf("bytes[%u]", info.count);
			for (unsigned int c = 0; c < info.count && c < 64; c++)
				printf(" %02x", val.value.bytes.data[c]);
			break;
		default:
			printf("type%d[%u]", info.type, info.count);
			break;
		}
		printf("\n");
	}
	close(fd);
	return 0;
}

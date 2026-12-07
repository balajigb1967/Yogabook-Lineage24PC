/*
 * Minimal static ALSA mixer utility compatible with classic tinymix and tinymix2
 * syntax for Android bringup (/vendor/bin/tinymix).
 * Usage:
 *   tinymix [-D card]
 *   tinymix [-D card] [set] <control_name_or_id> <val1> [val2...]
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>

static int open_card(int card) {
    char path[64];
    snprintf(path, sizeof(path), "/dev/snd/controlC%d", card);
    return open(path, O_RDWR | O_CLOEXEC);
}

static int parse_bool(const char *s, long *out) {
    if (!strcasecmp(s, "on") || !strcasecmp(s, "true") || !strcmp(s, "1")) {
        *out = 1;
        return 0;
    }
    if (!strcasecmp(s, "off") || !strcasecmp(s, "false") || !strcmp(s, "0")) {
        *out = 0;
        return 0;
    }
    return -1;
}

static int find_enum_item(int fd, struct snd_ctl_elem_info *info, const char *s, unsigned int *out) {
    for (unsigned int i = 0; i < info->value.enumerated.items; i++) {
        struct snd_ctl_elem_info q = *info;
        q.value.enumerated.item = i;
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &q) < 0) continue;
        if (!strcasecmp(q.value.enumerated.name, s)) {
            *out = i;
            return 0;
        }
    }
    char *end = NULL;
    unsigned long idx = strtoul(s, &end, 10);
    if (end && *end == '\0' && idx < info->value.enumerated.items) {
        *out = (unsigned int)idx;
        return 0;
    }
    return -1;
}

static int list_controls(int fd) {
    struct snd_ctl_elem_list list;
    memset(&list, 0, sizeof(list));
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
        perror("ELEM_LIST count");
        return 1;
    }
    if (list.count == 0) return 0;

    struct snd_ctl_elem_id *ids = calloc(list.count, sizeof(*ids));
    if (!ids) return 1;
    list.offset = 0;
    list.space = list.count;
    list.pids = ids;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
        perror("ELEM_LIST");
        free(ids);
        return 1;
    }

    for (unsigned int i = 0; i < list.used; i++) {
        struct snd_ctl_elem_info info;
        struct snd_ctl_elem_value val;
        memset(&info, 0, sizeof(info));
        memset(&val, 0, sizeof(val));
        info.id = ids[i];
        val.id = ids[i];
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0) continue;
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0) continue;

        printf("%u\t%u\t%s\t", ids[i].numid, info.count, ids[i].name);
        for (unsigned int c = 0; c < info.count; c++) {
            if (c) printf(" ");
            if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN) {
                printf("%s", val.value.integer.value[c] ? "On" : "Off");
            } else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
                printf("%ld", val.value.integer.value[c]);
            } else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER64) {
                printf("%lld", (long long)val.value.integer64.value[c]);
            } else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
                struct snd_ctl_elem_info q = info;
                q.value.enumerated.item = val.value.enumerated.item[c];
                if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &q) == 0) {
                    printf("%s", q.value.enumerated.name);
                } else {
                    printf("%u", val.value.enumerated.item[c]);
                }
            }
        }
        printf("\n");
    }
    free(ids);
    return 0;
}

static int find_control(int fd, const char *target, struct snd_ctl_elem_info *out_info) {
    char *end = NULL;
    unsigned long numid = strtoul(target, &end, 10);
    if (end && *end == '\0') {
        memset(out_info, 0, sizeof(*out_info));
        out_info->id.numid = (unsigned int)numid;
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, out_info) == 0) return 0;
    }

    struct snd_ctl_elem_list list;
    memset(&list, 0, sizeof(list));
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0 || list.count == 0) return -1;
    struct snd_ctl_elem_id *ids = calloc(list.count, sizeof(*ids));
    if (!ids) return -1;
    list.offset = 0;
    list.space = list.count;
    list.pids = ids;
    int found = -1;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) == 0) {
        for (unsigned int i = 0; i < list.used; i++) {
            if (!strcmp((const char *)ids[i].name, target)) {
                memset(out_info, 0, sizeof(*out_info));
                out_info->id = ids[i];
                if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, out_info) == 0) {
                    found = 0;
                }
                break;
            }
        }
    }
    free(ids);
    return found;
}

int main(int argc, char **argv) {
    int card = 0;
    int i = 1;
    while (i < argc) {
        if (!strcmp(argv[i], "-D") && i + 1 < argc) {
            card = atoi(argv[i + 1]);
            i += 2;
        } else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("tinymix [-D card] [set] <ctl> <val...>\n");
            return 0;
        } else {
            break;
        }
    }

    int fd = open_card(card);
    if (fd < 0) {
        fprintf(stderr, "Failed to open /dev/snd/controlC%d: %s\n", card, strerror(errno));
        return 1;
    }

    if (i >= argc) {
        int rc = list_controls(fd);
        close(fd);
        return rc;
    }

    if (!strcmp(argv[i], "set") && i + 1 < argc) {
        i++;
    } else if (!strcmp(argv[i], "get") && i + 1 < argc) {
        i++;
    }

    const char *ctl_name = argv[i++];
    struct snd_ctl_elem_info info;
    if (find_control(fd, ctl_name, &info) < 0) {
        fprintf(stderr, "Control not found: %s\n", ctl_name);
        close(fd);
        return 1;
    }

    struct snd_ctl_elem_value val;
    memset(&val, 0, sizeof(val));
    val.id = info.id;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0) {
        perror("ELEM_READ");
        close(fd);
        return 1;
    }

    int nvals = argc - i;
    if (nvals == 0) {
        for (unsigned int c = 0; c < info.count; c++) {
            if (c) printf(" ");
            if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN) printf("%s", val.value.integer.value[c] ? "On" : "Off");
            else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) printf("%ld", val.value.integer.value[c]);
            else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER64) printf("%lld", (long long)val.value.integer64.value[c]);
            else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) printf("%u", val.value.enumerated.item[c]);
        }
        printf("\n");
        close(fd);
        return 0;
    }

    for (unsigned int c = 0; c < info.count; c++) {
        const char *arg = argv[i + (c < (unsigned int)nvals ? c : nvals - 1)];
        if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN) {
            long b = 0;
            if (parse_bool(arg, &b) < 0) {
                fprintf(stderr, "Invalid boolean '%s' for %s\n", arg, ctl_name);
                close(fd);
                return 1;
            }
            val.value.integer.value[c] = b;
        } else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
            val.value.integer.value[c] = strtol(arg, NULL, 10);
        } else if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER64) {
            val.value.integer64.value[c] = strtoll(arg, NULL, 10);
        } else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
            unsigned int idx = 0;
            if (find_enum_item(fd, &info, arg, &idx) < 0) {
                fprintf(stderr, "Invalid enum '%s' for %s\n", arg, ctl_name);
                close(fd);
                return 1;
            }
            val.value.enumerated.item[c] = idx;
        }
    }

    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0) {
        fprintf(stderr, "ELEM_WRITE failed for '%s': %s\n", ctl_name, strerror(errno));
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}

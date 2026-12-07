#define _GNU_SOURCE
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <unistd.h>
#include <poll.h>
#include <sys/mman.h>
#include <linux/videodev2.h>
#ifndef V4L2_CID_DIGITAL_GAIN
#define V4L2_CID_DIGITAL_GAIN 0x009f0905
#endif
#ifndef V4L2_CID_RED_BALANCE
#define V4L2_CID_RED_BALANCE 0x0098090e
#endif
#ifndef V4L2_CID_BLUE_BALANCE
#define V4L2_CID_BLUE_BALANCE 0x0098090f
#endif
#ifndef V4L2_CID_VBLANK
#define V4L2_CID_VBLANK 0x009e0901
#endif
#ifndef V4L2_CID_TEST_PATTERN
#define V4L2_CID_TEST_PATTERN 0x009f0903
#endif
#ifndef V4L2_CID_FOCUS_ABSOLUTE
#define V4L2_CID_FOCUS_ABSOLUTE 0x009a090a
#endif
#ifndef V4L2_CID_RUN_MODE
#define V4L2_CID_RUN_MODE ((V4L2_CID_CAMERA_CLASS_BASE + 1024) + 20)
#endif
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0x20
#endif

extern int *__errno(void);

/* Android bionic ABI declarations (linked directly against Android libc/libdl/libyuv/liblog) */
#define RTLD_NEXT ((void *)-1L)
extern void *dlopen(const char *filename, int flag);
extern void *dlsym(void *handle, const char *symbol);
extern int __android_log_print(int prio, const char *tag, const char *fmt, ...);
extern int I420Copy(const uint8_t *src_y, int src_stride_y,
                    const uint8_t *src_u, int src_stride_u,
                    const uint8_t *src_v, int src_stride_v,
                    uint8_t *dst_y, int dst_stride_y,
                    uint8_t *dst_u, int dst_stride_u,
                    uint8_t *dst_v, int dst_stride_v,
                    int width, int height);

#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_WARN 5
#define SHIM_TAG "AtomIspCamShim"

#ifndef DT_CHR
#define DT_CHR 2
#endif

struct android_dirent {
    uint64_t d_ino;
    int64_t d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[256];
};

typedef void ANDROID_DIR;

#define MAX_TRACKED_FDS 128
#define MAX_TRACKED_MAPS 64

typedef struct {
    int in_use;
    int fd;
    int input_idx;
    int was_nonblock;
    int is_yuv420_fake_mjpg;
    uint32_t width;
    uint32_t height;
    uint32_t bytesperline;
    uint32_t sizeimage;
    int subdev_fd;
    int vcm_fd;
    int cur_exp;
    int min_exp;
    int max_exp;
    int cur_vblank;
    int min_vblank;
    int max_vblank;
    int has_vblank;
    int cur_again;
    int min_again;
    int max_again;
    int cur_dgain;
    int min_dgain;
    int max_dgain;
    int cur_rbal;
    int cur_bbal;
    int has_wb_ctrls;
    int u_bias_q8;
    int v_bias_q8;
    int sw_gain_q8;
    int frame_cnt;
    int dq_logs;
    /* Contrast AF state for ov8858 wv517s VCM */
    int af_state;     /* 0=idle/wait, 1=coarse, 2=fine, 3=locked */
    int af_step_idx;
    int af_cur_pos;
    int af_best_pos;
    uint64_t af_best_score;
    int af_last_luma;
    int af_cooldown;
    /* Temporal denoise buffer allocated with anonymous mmap */
    uint8_t *prev_yuv;
    size_t prev_yuv_size;
    uint32_t prev_w;
    uint32_t prev_h;
    int prev_valid;
} v4l2_fd_state_t;

typedef struct {
    int in_use;
    void *addr;
    size_t len;
    int fd;
} v4l2_map_t;

typedef struct {
    int in_use;
    ANDROID_DIR *dir;
    int saw_video0;
    int injected_video1;
    struct android_dirent synth;
} dev_dir_state_t;

static volatile int g_lock = 0;
static inline void lock_acquire(void) {
    while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&g_lock, __ATOMIC_RELAXED)) __builtin_ia32_pause();
    }
}
static inline void lock_release(void) {
    __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE);
}
#define pthread_mutex_lock(x) lock_acquire()
#define pthread_mutex_unlock(x) lock_release()
static v4l2_fd_state_t g_fds[MAX_TRACKED_FDS];
static v4l2_map_t g_maps[MAX_TRACKED_MAPS];
static dev_dir_state_t g_dirs[16];

static __thread int g_last_input = 1;

static int (*real_open)(const char *path, int flags, ...) = NULL;
static int (*real_open_2)(const char *path, int flags) = NULL;
static int (*real_close)(int fd) = NULL;
static int (*real_fdsan_close)(int fd, uint64_t tag) = NULL;
static int (*real_dup)(int oldfd) = NULL;
static int (*real_ioctl)(int fd, int req, ...) = NULL;
static void *(*real_mmap)(void *addr, size_t len, int prot, int flags, int fd, off_t off) = NULL;
static int (*real_munmap)(void *addr, size_t len) = NULL;
static ANDROID_DIR *(*real_opendir)(const char *name) = NULL;
static struct android_dirent *(*real_readdir)(ANDROID_DIR *dirp) = NULL;
static int (*real_closedir)(ANDROID_DIR *dirp) = NULL;
static int (*real_MJPGToI420)(const uint8_t *sample, size_t sample_size,
                              uint8_t *dst_y, int dst_stride_y,
                              uint8_t *dst_u, int dst_stride_u,
                              uint8_t *dst_v, int dst_stride_v,
                              int src_width, int src_height,
                              int dst_width, int dst_height) = NULL;
static void *(*real_alloc_meta)(size_t entry_cap, size_t data_cap) = NULL;
static int (*real_add_meta)(void *dst, uint32_t tag, const void *data, size_t count) = NULL;

__attribute__((constructor))
static void init_syms(void) {
    real_open = dlsym(RTLD_NEXT, "open");
    real_open_2 = dlsym(RTLD_NEXT, "__open_2");
    real_close = dlsym(RTLD_NEXT, "close");
    real_fdsan_close = dlsym(RTLD_NEXT, "android_fdsan_close_with_tag");
    real_dup = dlsym(RTLD_NEXT, "dup");
    real_ioctl = dlsym(RTLD_NEXT, "ioctl");
    real_mmap = dlsym(RTLD_NEXT, "mmap");
    real_munmap = dlsym(RTLD_NEXT, "munmap");
    real_opendir = dlsym(RTLD_NEXT, "opendir");
    real_readdir = dlsym(RTLD_NEXT, "readdir");
    real_closedir = dlsym(RTLD_NEXT, "closedir");
    real_MJPGToI420 = dlsym(RTLD_NEXT, "MJPGToI420");
    void *cm = dlopen("libcamera_metadata.so", 2 /* RTLD_NOW */);
    if (cm) {
        real_alloc_meta = dlsym(cm, "allocate_camera_metadata");
        real_add_meta = dlsym(cm, "add_camera_metadata_entry");
    }
    __android_log_print(ANDROID_LOG_INFO, SHIM_TAG, "AtomISP YU12->MJPG enhanced camera shim initialized (cm=%p)", cm);
}

static void ensure_init(void) {
    if (!real_ioctl) init_syms();
}

static v4l2_fd_state_t *find_fd_locked(int fd) {
    for (int i = 0; i < MAX_TRACKED_FDS; i++) {
        if (g_fds[i].in_use && g_fds[i].fd == fd) return &g_fds[i];
    }
    return NULL;
}

static void free_prev_yuv_locked(v4l2_fd_state_t *st) {
    if (st->prev_yuv && st->prev_yuv != MAP_FAILED && st->prev_yuv_size > 0 && real_munmap) {
        real_munmap(st->prev_yuv, st->prev_yuv_size);
    }
    st->prev_yuv = NULL;
    st->prev_yuv_size = 0;
    st->prev_w = 0;
    st->prev_h = 0;
    st->prev_valid = 0;
}

static void query_ctrl_bounds(int sfd, uint32_t id, int *min_v, int *max_v, int *def_v, int *ok) {
    struct v4l2_queryctrl qc;
    memset(&qc, 0, sizeof(qc));
    qc.id = id;
    if (real_ioctl && real_ioctl(sfd, (int)VIDIOC_QUERYCTRL, &qc) == 0 && !(qc.flags & V4L2_CTRL_FLAG_DISABLED)) {
        *min_v = qc.minimum;
        *max_v = qc.maximum;
        *def_v = qc.default_value;
        *ok = 1;
    } else {
        *ok = 0;
    }
}

static int open_subdev_by_prefix(const char *prefix, char *matched_out, size_t matched_sz) {
    ANDROID_DIR *d = real_opendir ? real_opendir("/sys/class/video4linux") : NULL;
    if (!d) return -1;
    int sfd = -1;
    struct android_dirent *de;
    while ((de = real_readdir(d)) != NULL) {
        if (strncmp(de->d_name, "v4l-subdev", 10) != 0) continue;
        char npath[320], dpath[320], buf[64];
        snprintf(npath, sizeof(npath), "/sys/class/video4linux/%s/name", de->d_name);
        int nfd = real_open ? real_open(npath, 0 /* O_RDONLY */) : -1;
        if (nfd < 0) continue;
        ssize_t n = read(nfd, buf, sizeof(buf) - 1);
        real_close(nfd);
        if (n <= 0) continue;
        buf[n] = '\0';
        if (strncmp(buf, prefix, strlen(prefix)) != 0) continue;
        snprintf(dpath, sizeof(dpath), "/dev/%s", de->d_name);
        if (matched_out && matched_sz > 0) snprintf(matched_out, matched_sz, "%s", de->d_name);
        sfd = real_open(dpath, 2 /* O_RDWR */);
        if (sfd < 0) {
            __android_log_print(ANDROID_LOG_WARN, SHIM_TAG,
                "Failed to open %s (%s) errno=%d", dpath, prefix, *__errno());
        }
        break;
    }
    real_closedir(d);
    return sfd;
}

static int open_sensor_subdev(int input_idx, v4l2_fd_state_t *out) {
    const char *want = (input_idx == 1) ? "ov8858" : "ov2740";
    out->min_exp = 4;
    out->max_exp = (input_idx == 1) ? 2464 : 1768;
    out->cur_exp = out->max_exp;
    out->min_vblank = (input_idx == 1) ? 20 : 684;
    out->max_vblank = out->min_vblank;
    out->cur_vblank = out->min_vblank;
    out->has_vblank = 0;
    out->min_again = 128;
    out->max_again = 1536; /* up to 12x analog before severe read noise */
    out->cur_again = 256; /* start clean at 2x analog gain instead of noisy 4x+4x */
    out->min_dgain = 1024;
    out->max_dgain = 1024;
    out->cur_dgain = 1024; /* start at 1.0x digital gain */
    out->cur_rbal = 1480;
    out->cur_bbal = 1560;
    out->has_wb_ctrls = 0;
    out->sw_gain_q8 = 256;
    out->vcm_fd = -1;
    out->af_state = 0;
    out->af_cur_pos = 300;
    out->af_best_pos = 300;

    char matched_dev[260] = "";
    int sfd = open_subdev_by_prefix(want, matched_dev, sizeof(matched_dev));
    if (sfd >= 0 && real_ioctl) {
        int ok = 0, mn = 0, mx = 0, df = 0;
        query_ctrl_bounds(sfd, V4L2_CID_VBLANK, &mn, &mx, &df, &ok);
        if (ok) {
            out->min_vblank = mn;
            out->max_vblank = mx;
            out->cur_vblank = mn;
            out->has_vblank = 1;
        }
        query_ctrl_bounds(sfd, V4L2_CID_EXPOSURE, &mn, &mx, &df, &ok);
        if (ok) {
            out->min_exp = mn;
            out->max_exp = mx;
            out->cur_exp = mx;
        }
        query_ctrl_bounds(sfd, V4L2_CID_ANALOGUE_GAIN, &mn, &mx, &df, &ok);
        if (ok) {
            out->min_again = mn < 128 ? 128 : mn;
            int cap_ag = 1536;
            out->max_again = mx > cap_ag ? cap_ag : mx;
            if (out->cur_again > out->max_again) out->cur_again = out->max_again;
        }
        query_ctrl_bounds(sfd, V4L2_CID_DIGITAL_GAIN, &mn, &mx, &df, &ok);
        if (ok) {
            out->min_dgain = mn < 1024 ? 1024 : mn;
            int cap_dg = 1024; /* keep sensor digital gain at 1.0x; rely on clean analog+exposure+temporal */
            out->max_dgain = mx > cap_dg ? cap_dg : mx;
            out->cur_dgain = out->min_dgain;
        }
        struct v4l2_control ct = { .id = V4L2_CID_TEST_PATTERN, .value = 0 };
        real_ioctl(sfd, (int)VIDIOC_S_CTRL, &ct);
        if (out->has_vblank) {
            struct v4l2_control cv = { .id = V4L2_CID_VBLANK, .value = out->cur_vblank };
            real_ioctl(sfd, (int)VIDIOC_S_CTRL, &cv);
        }
        struct v4l2_control c1 = { .id = V4L2_CID_EXPOSURE, .value = out->cur_exp };
        struct v4l2_control c2 = { .id = V4L2_CID_ANALOGUE_GAIN, .value = out->cur_again };
        struct v4l2_control cr = { .id = V4L2_CID_RED_BALANCE, .value = out->cur_rbal };
        struct v4l2_control cb = { .id = V4L2_CID_BLUE_BALANCE, .value = out->cur_bbal };
        if (real_ioctl(sfd, (int)VIDIOC_S_CTRL, &cr) == 0 &&
            real_ioctl(sfd, (int)VIDIOC_S_CTRL, &cb) == 0) {
            out->has_wb_ctrls = 1;
        } else {
            /* On ov8858, V4L2_CID_DIGITAL_GAIN is gated by 0x5001 MWB; keep it at default 1x */
            out->max_dgain = out->min_dgain;
            out->cur_dgain = out->min_dgain;
        }
        struct v4l2_control c3 = { .id = V4L2_CID_DIGITAL_GAIN, .value = out->cur_dgain };
        real_ioctl(sfd, (int)VIDIOC_S_CTRL, &c1);
        real_ioctl(sfd, (int)VIDIOC_S_CTRL, &c2);
        real_ioctl(sfd, (int)VIDIOC_S_CTRL, &c3);

        if (input_idx == 1) {
            char vcm_dev[260] = "";
            out->vcm_fd = open_subdev_by_prefix("wv517s", vcm_dev, sizeof(vcm_dev));
            if (out->vcm_fd >= 0) {
                struct v4l2_control cf = { .id = V4L2_CID_FOCUS_ABSOLUTE, .value = 300 };
                real_ioctl(out->vcm_fd, (int)VIDIOC_S_CTRL, &cf);
            }
        }

        __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
            "Opened %s (%s) fd=%d vcm=%d vb=[%d..%d] exp=[%d..%d] again=[%d..%d] dgain=[%d..%d] wb=%d",
            matched_dev, want, sfd, out->vcm_fd, out->min_vblank, out->max_vblank,
            out->min_exp, out->max_exp, out->min_again, out->max_again,
            out->min_dgain, out->max_dgain, out->has_wb_ctrls);
    }
    return sfd;
}

static void track_fd(int fd, int input_idx, int was_nonblock) {
    if (fd < 0) return;
    v4l2_fd_state_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.fd = fd;
    tmp.input_idx = input_idx;
    tmp.was_nonblock = was_nonblock;
    int sfd = open_sensor_subdev(input_idx, &tmp);
    int vfd = tmp.vcm_fd;
    tmp.vcm_fd = -1;
    pthread_mutex_lock(&g_lock);
    v4l2_fd_state_t *st = find_fd_locked(fd);
    if (!st) {
        for (int i = 0; i < MAX_TRACKED_FDS; i++) {
            if (!g_fds[i].in_use) { st = &g_fds[i]; break; }
        }
    }
    if (st) {
        free_prev_yuv_locked(st);
        *st = tmp;
        st->in_use = 1;
        st->subdev_fd = sfd;
        st->vcm_fd = vfd;
        sfd = -1;
        vfd = -1;
    }
    pthread_mutex_unlock(&g_lock);
    if (sfd >= 0 && real_close) real_close(sfd);
    if (vfd >= 0 && real_close) real_close(vfd);
}

static int common_open_video(int fd, int is_rear, int was_nonblock) {
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_WARN, SHIM_TAG,
            "Open AtomISP video (rear=%d) failed errno=%d", is_rear, *__errno());
        return fd;
    }
    int inp = is_rear ? 1 : 0; /* input 1 = ov8858 (rear), input 0 = ov2740 (front) */
    g_last_input = inp;
    if (real_ioctl) {
        for (int t = 0; t < 10; t++) {
            if (real_ioctl(fd, (int)VIDIOC_S_INPUT, &inp) == 0) break;
            usleep(30000);
        }
    }
    track_fd(fd, inp, was_nonblock);
    __android_log_print(ANDROID_LOG_INFO, SHIM_TAG, "Opened AtomISP camera fd=%d (input=%d nonblock=%d)",
                        fd, inp, was_nonblock);
    return fd;
}

static int open_atomisp_retry(int flags, int has_mode, mode_t mode) {
    int nb_flags = flags | 04000 /* O_NONBLOCK */;
    int fd = -1;
    for (int t = 0; t < 40; t++) {
        fd = has_mode ? real_open("/dev/video0", nb_flags, mode)
                      : (real_open_2 ? real_open_2("/dev/video0", nb_flags)
                                     : real_open("/dev/video0", nb_flags));
        if (fd >= 0 || *__errno() != 16 /* EBUSY */) break;
        usleep(25000);
    }
    return fd;
}

int open(const char *path, int flags, ...) {
    ensure_init();
    mode_t mode = 0;
    int has_mode = (flags & 0100 /* O_CREAT */) != 0;
    if (has_mode) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (path && (strcmp(path, "/dev/video0") == 0 || strcmp(path, "/dev/video1") == 0)) {
        int is_rear = (strcmp(path, "/dev/video0") == 0);
        int fd = open_atomisp_retry(flags, has_mode, mode);
        return common_open_video(fd, is_rear, (flags & 04000) != 0);
    }
    return has_mode ? real_open(path, flags, mode) : real_open(path, flags);
}

int __open_2(const char *path, int flags) {
    ensure_init();
    if (path && (strcmp(path, "/dev/video0") == 0 || strcmp(path, "/dev/video1") == 0)) {
        int is_rear = (strcmp(path, "/dev/video0") == 0);
        int fd = open_atomisp_retry(flags, 0, 0);
        return common_open_video(fd, is_rear, (flags & 04000) != 0);
    }
    return real_open_2(path, flags);
}

int dup(int oldfd) {
    ensure_init();
    int newfd = real_dup(oldfd);
    if (newfd >= 0) {
        pthread_mutex_lock(&g_lock);
        v4l2_fd_state_t *old_st = find_fd_locked(oldfd);
        if (old_st) {
            v4l2_fd_state_t copy = *old_st;
            copy.fd = newfd;
            copy.subdev_fd = -1;
            copy.vcm_fd = -1;
            copy.prev_yuv = NULL;
            copy.prev_yuv_size = 0;
            copy.prev_valid = 0;
            for (int i = 0; i < MAX_TRACKED_FDS; i++) {
                if (!g_fds[i].in_use) { g_fds[i] = copy; break; }
            }
        }
        pthread_mutex_unlock(&g_lock);
    }
    return newfd;
}

static void cleanup_tracked_fd(int fd) {
    int sfd = -1, vfd = -1;
    void *pyuv = NULL;
    size_t psz = 0;
    pthread_mutex_lock(&g_lock);
    v4l2_fd_state_t *st = find_fd_locked(fd);
    if (st) {
        sfd = st->subdev_fd;
        vfd = st->vcm_fd;
        pyuv = st->prev_yuv;
        psz = st->prev_yuv_size;
        st->subdev_fd = -1;
        st->vcm_fd = -1;
        st->prev_yuv = NULL;
        st->prev_yuv_size = 0;
        st->prev_valid = 0;
        st->in_use = 0;
    }
    pthread_mutex_unlock(&g_lock);
    if (pyuv && pyuv != MAP_FAILED && psz > 0 && real_munmap) real_munmap(pyuv, psz);
    if (vfd >= 0 && real_close) real_close(vfd);
    if (sfd >= 0 && real_close) real_close(sfd);
}

int close(int fd) {
    ensure_init();
    cleanup_tracked_fd(fd);
    return real_close(fd);
}

int android_fdsan_close_with_tag(int fd, uint64_t tag) {
    ensure_init();
    cleanup_tracked_fd(fd);
    if (real_fdsan_close) return real_fdsan_close(fd, tag);
    return real_close(fd);
}

ANDROID_DIR *opendir(const char *name) {
    ensure_init();
    ANDROID_DIR *d = real_opendir(name);
    if (d && name && (strcmp(name, "/dev") == 0 || strcmp(name, "/dev/") == 0)) {
        pthread_mutex_lock(&g_lock);
        for (int i = 0; i < 16; i++) {
            if (!g_dirs[i].in_use) {
                memset(&g_dirs[i], 0, sizeof(g_dirs[i]));
                g_dirs[i].in_use = 1;
                g_dirs[i].dir = d;
                break;
            }
        }
        pthread_mutex_unlock(&g_lock);
    }
    return d;
}

struct android_dirent *readdir(ANDROID_DIR *dirp) {
    ensure_init();
    struct android_dirent *e = real_readdir(dirp);
    pthread_mutex_lock(&g_lock);
    dev_dir_state_t *ds = NULL;
    for (int i = 0; i < 16; i++) {
        if (g_dirs[i].in_use && g_dirs[i].dir == dirp) { ds = &g_dirs[i]; break; }
    }
    if (ds) {
        if (e) {
            if (strcmp(e->d_name, "video0") == 0) ds->saw_video0 = 1;
            if (strcmp(e->d_name, "video1") == 0) ds->injected_video1 = 1;
        } else if (ds->saw_video0 && !ds->injected_video1) {
            ds->injected_video1 = 1;
            memset(&ds->synth, 0, sizeof(ds->synth));
            ds->synth.d_ino = 990001;
            ds->synth.d_reclen = sizeof(ds->synth);
            ds->synth.d_type = DT_CHR;
            strcpy(ds->synth.d_name, "video1");
            e = &ds->synth;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return e;
}

int closedir(ANDROID_DIR *dirp) {
    ensure_init();
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < 16; i++) {
        if (g_dirs[i].in_use && g_dirs[i].dir == dirp) {
            g_dirs[i].in_use = 0;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return real_closedir(dirp);
}

int ioctl(int fd, int request, ...) {
    ensure_init();
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);

    pthread_mutex_lock(&g_lock);
    int tracked = (find_fd_locked(fd) != NULL);
    pthread_mutex_unlock(&g_lock);

    if (!tracked) {
        return real_ioctl(fd, request, arg);
    }

    uint32_t req = (uint32_t)request;

    if (req == (uint32_t)VIDIOC_ENUM_FMT) {
        struct v4l2_fmtdesc *f = (struct v4l2_fmtdesc *)arg;
        if (!f || f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
            return real_ioctl(fd, request, arg);
        if (f->index > 0) {
            /* Expose single synthesized MJPG format mapped to hardware YU12 */
            return -1;
        }
        int rc = real_ioctl(fd, request, arg);
        if (rc == 0) {
            f->pixelformat = V4L2_PIX_FMT_MJPEG;
            f->flags = 0;
            strcpy((char *)f->description, "Motion-JPEG (AtomISP YU12)");
        }
        return rc;
    }

    if (req == (uint32_t)VIDIOC_ENUM_FRAMESIZES) {
        struct v4l2_frmsizeenum *s = (struct v4l2_frmsizeenum *)arg;
        if (!s) return real_ioctl(fd, request, arg);
        uint32_t orig_pf = s->pixel_format;
        if (orig_pf == V4L2_PIX_FMT_MJPEG) {
            s->pixel_format = V4L2_PIX_FMT_YUV420;
        }
        int rc = real_ioctl(fd, request, arg);
        s->pixel_format = orig_pf;
        return rc;
    }

    if (req == (uint32_t)VIDIOC_ENUM_FRAMEINTERVALS) {
        struct v4l2_frmivalenum *iv = (struct v4l2_frmivalenum *)arg;
        if (!iv) return real_ioctl(fd, request, arg);
        uint32_t orig_pf = iv->pixel_format;
        if (orig_pf == V4L2_PIX_FMT_MJPEG) {
            iv->pixel_format = V4L2_PIX_FMT_YUV420;
        }
        int rc = real_ioctl(fd, request, arg);
        if (rc < 0 && iv->index == 0) {
            iv->type = V4L2_FRMIVAL_TYPE_DISCRETE;
            iv->discrete.numerator = 1;
            iv->discrete.denominator = 30;
            rc = 0;
        }
        iv->pixel_format = orig_pf;
        return rc;
    }

    if (req == (uint32_t)VIDIOC_S_FMT || req == (uint32_t)VIDIOC_TRY_FMT || req == (uint32_t)VIDIOC_G_FMT) {
        struct v4l2_format *fmt = (struct v4l2_format *)arg;
        if (!fmt || fmt->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
            return real_ioctl(fd, request, arg);
        int req_mjpg = (fmt->fmt.pix.pixelformat == V4L2_PIX_FMT_MJPEG);
        if (req_mjpg && req != (uint32_t)VIDIOC_G_FMT) {
            fmt->fmt.pix.pixelformat = V4L2_PIX_FMT_YUV420;
        }
        if (req == (uint32_t)VIDIOC_S_FMT) {
            struct v4l2_control rm = {
                .id = V4L2_CID_RUN_MODE,
                .value = (fmt->fmt.pix.width > 1920) ? 2 /* STILL_CAPTURE */ : 3 /* PREVIEW */
            };
            real_ioctl(fd, (int)VIDIOC_S_CTRL, &rm);
        }
        int rc = real_ioctl(fd, request, arg);
        if (rc == 0) {
            uint32_t real_pf = fmt->fmt.pix.pixelformat;
            if (req == (uint32_t)VIDIOC_S_FMT && real_pf == V4L2_PIX_FMT_YUV420) {
                pthread_mutex_lock(&g_lock);
                v4l2_fd_state_t *st = find_fd_locked(fd);
                if (st) {
                    st->is_yuv420_fake_mjpg = 1;
                    st->width = fmt->fmt.pix.width;
                    st->height = fmt->fmt.pix.height;
                    st->bytesperline = fmt->fmt.pix.bytesperline ? fmt->fmt.pix.bytesperline : fmt->fmt.pix.width;
                    st->sizeimage = fmt->fmt.pix.sizeimage;
                    st->frame_cnt = 0;
                    st->prev_valid = 0;
                    st->af_state = (st->vcm_fd >= 0) ? 1 : 0;
                    st->af_step_idx = 0;
                    st->af_best_score = 0;
                }
                pthread_mutex_unlock(&g_lock);
                __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
                    "S_FMT fd=%d %ux%u bpl=%u size=%u",
                    fd, fmt->fmt.pix.width, fmt->fmt.pix.height,
                    fmt->fmt.pix.bytesperline, fmt->fmt.pix.sizeimage);
            }
            if (req_mjpg || (req == (uint32_t)VIDIOC_G_FMT && real_pf == V4L2_PIX_FMT_YUV420)) {
                fmt->fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
            }
        } else if (req_mjpg) {
            fmt->fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
        }
        return rc;
    }

    if (req == (uint32_t)VIDIOC_S_PARM || req == (uint32_t)VIDIOC_G_PARM) {
        int rc = real_ioctl(fd, request, arg);
        if (rc < 0) {
            struct v4l2_streamparm *sp = (struct v4l2_streamparm *)arg;
            if (sp && sp->type == V4L2_BUF_TYPE_VIDEO_CAPTURE) {
                sp->parm.capture.capability = V4L2_CAP_TIMEPERFRAME;
                sp->parm.capture.timeperframe.numerator = 1;
                sp->parm.capture.timeperframe.denominator = 30;
                return 0;
            }
        }
        return rc;
    }

    if (req == (uint32_t)VIDIOC_REQBUFS || req == (uint32_t)VIDIOC_STREAMON || req == (uint32_t)VIDIOC_STREAMOFF) {
        int rc = real_ioctl(fd, request, arg);
        if (rc < 0) {
            __android_log_print(ANDROID_LOG_WARN, SHIM_TAG,
                "ioctl req=0x%x fd=%d rc=%d errno=%d", req, fd, rc, *__errno());
        }
        return rc;
    }

    if (req == (uint32_t)VIDIOC_DQBUF) {
        int was_nb = 1;
        pthread_mutex_lock(&g_lock);
        v4l2_fd_state_t *st = find_fd_locked(fd);
        if (st) was_nb = st->was_nonblock;
        pthread_mutex_unlock(&g_lock);
        if (!was_nb) {
            struct pollfd p = { .fd = fd, .events = POLLIN };
            int pr = poll(&p, 1, 2000);
            if (pr == 0) {
                __android_log_print(ANDROID_LOG_WARN, SHIM_TAG, "DQBUF fd=%d poll timeout (2s)", fd);
                *__errno() = 11 /* EAGAIN */;
                return -1;
            } else if (pr < 0) {
                __android_log_print(ANDROID_LOG_WARN, SHIM_TAG, "DQBUF fd=%d poll err=%d", fd, *__errno());
                return -1;
            }
        }
        int rc = real_ioctl(fd, request, arg);
        if (rc < 0 && *__errno() != 11) {
            __android_log_print(ANDROID_LOG_WARN, SHIM_TAG,
                "DQBUF fd=%d rc=%d errno=%d", fd, rc, *__errno());
        }
        return rc;
    }

    return real_ioctl(fd, request, arg);
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off) {
    ensure_init();
    void *ptr = real_mmap(addr, len, prot, flags, fd, off);
    if (ptr != MAP_FAILED && fd >= 0) {
        pthread_mutex_lock(&g_lock);
        if (find_fd_locked(fd)) {
            for (int i = 0; i < MAX_TRACKED_MAPS; i++) {
                if (!g_maps[i].in_use) {
                    g_maps[i].in_use = 1;
                    g_maps[i].addr = ptr;
                    g_maps[i].len = len;
                    g_maps[i].fd = fd;
                    break;
                }
            }
        }
        pthread_mutex_unlock(&g_lock);
    }
    return ptr;
}

int munmap(void *addr, size_t len) {
    ensure_init();
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < MAX_TRACKED_MAPS; i++) {
        if (g_maps[i].in_use && g_maps[i].addr == addr) {
            g_maps[i].in_use = 0;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return real_munmap(addr, len);
}

static uint32_t isqrt_u32(uint32_t n) {
    uint32_t res = 0;
    uint32_t bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit != 0) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static inline int clamp_u8(int v) {
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

static void build_tone_luts(int sw_gain_q8, int u_bias_q8, int v_bias_q8, int black_pedestal,
                            uint8_t y_lut[256], uint8_t u_lut[256], uint8_t v_lut[256]) {
    /* Smooth C1-continuous photographic tone curve: avoids shadow noise cliff and preserves highlights */
    int m = 250 - ((sw_gain_q8 - 256) * 130) / 448;
    if (m < 120) m = 120;
    if (m > 260) m = 260;

    /* Scale chroma proportionally to midtone gain (~sqrt) + mild 1.15x natural vibrance */
    int cscale_q8 = 294; /* 1.15x */
    if (sw_gain_q8 > 256) {
        uint32_t ratio_q16 = ((uint32_t)sw_gain_q8 << 8);
        int sqrt_q8 = (int)isqrt_u32(ratio_q16);
        cscale_q8 = (sqrt_q8 * 294) >> 8;
        if (cscale_q8 > 420) cscale_q8 = 420;
    }
    for (int i = 0; i < 256; i++) {
        int s = (i > black_pedestal) ? (i - black_pedestal) : 0;
        int lin = (s * sw_gain_q8) >> 8;
        int out_s = (lin * (219 + m)) / (lin + m);
        if (out_s > 219) out_s = 219;
        y_lut[i] = (uint8_t)clamp_u8(16 + out_s);

        /* Sub-LSB Q8 grey-world AWB pre-bias before chroma saturation scaling */
        int uc = ((((i - 128) << 8) + u_bias_q8) * cscale_q8) >> 16;
        int vc = ((((i - 128) << 8) + v_bias_q8) * cscale_q8) >> 16;
        u_lut[i] = (uint8_t)clamp_u8(128 + uc);
        v_lut[i] = (uint8_t)clamp_u8(128 + vc);
    }
}

int MJPGToI420(const uint8_t *sample, size_t sample_size,
               uint8_t *dst_y, int dst_stride_y,
               uint8_t *dst_u, int dst_stride_u,
               uint8_t *dst_v, int dst_stride_v,
               int src_width, int src_height,
               int dst_width, int dst_height) {
    ensure_init();
    uint32_t w = 0, h = 0, bpl = 0;
    int matched = 0;
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < MAX_TRACKED_FDS; i++) {
        if (g_maps[i].in_use &&
            (const uint8_t *)sample >= (const uint8_t *)g_maps[i].addr &&
            (const uint8_t *)sample < (const uint8_t *)g_maps[i].addr + g_maps[i].len) {
            v4l2_fd_state_t *st = find_fd_locked(g_maps[i].fd);
            if (st && st->is_yuv420_fake_mjpg) {
                w = st->width;
                h = st->height;
                bpl = st->bytesperline;
                matched = 1;
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);

    if (matched && w > 0 && h > 0) {
        int ae_sfd = -1, vcm_sfd = -1, af_target = -1;
        int new_vb = -1, new_exp = -1, new_again = -1, new_dgain = -1;
        int new_rbal = -1, new_bbal = -1, reset_tp = 0, query_exp_after_vb = 0;
        int u_bias_q8 = 0, v_bias_q8 = 0;
        int sw_gain_q8 = 256;
        int do_sharp = 0;
        int cur_again_snap = 256;

        int stride_y = (int)bpl;
        int stride_uv = (int)(bpl / 2);
        const uint8_t *src_y = sample;
        const uint8_t *src_u = src_y + (size_t)stride_y * h;
        const uint8_t *src_v = src_u + (size_t)stride_uv * (h / 2);

        /* Compute brightness, grey-world chroma (midtones only), and center edge sharpness */
        uint64_t sum = 0, sum_u = 0, sum_v = 0, sharp_sum = 0;
        int cnt = 0, cnt_uv = 0;
        int sy = (int)(h / 20); int sx = (int)(w / 20);
        if (sy < 1) sy = 1;
        if (sx < 1) sx = 1;
        for (uint32_t r = 0; r < h; r += (uint32_t)sy) {
            const uint8_t *row = src_y + (size_t)r * bpl;
            for (uint32_t c = 0; c < w; c += (uint32_t)sx) {
                sum += row[c];
                cnt++;
            }
        }
        uint32_t hu = h / 2, wu = w / 2;
        int syu = (int)(hu / 14), sxu = (int)(wu / 14);
        if (syu < 1) syu = 1;
        if (sxu < 1) sxu = 1;
        for (uint32_t r = 0; r < hu; r += (uint32_t)syu) {
            const uint8_t *ry = src_y + (size_t)(r * 2) * bpl;
            const uint8_t *ru = src_u + (size_t)r * stride_uv;
            const uint8_t *rv = src_v + (size_t)r * stride_uv;
            for (uint32_t c = 0; c < wu; c += (uint32_t)sxu) {
                uint8_t yv = ry[c * 2];
                if (yv >= 24 && yv <= 228) {
                    sum_u += ru[c];
                    sum_v += rv[c];
                    cnt_uv++;
                }
            }
        }
        /* Center sharpness metric for contrast AF */
        uint32_t r0 = h / 4, r1 = (3 * h) / 4, c0 = w / 4, c1 = (3 * w) / 4;
        for (uint32_t r = r0; r + 2 < r1; r += 3) {
            const uint8_t *ra = src_y + (size_t)r * bpl;
            const uint8_t *rb = src_y + (size_t)(r + 1) * bpl;
            for (uint32_t c = c0; c + 2 < c1; c += 3) {
                int dx = (int)ra[c + 1] - (int)ra[c];
                int dy = (int)rb[c] - (int)ra[c];
                sharp_sum += (uint64_t)((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy));
            }
        }

        int avg = cnt ? (int)(sum / (uint64_t)cnt) : 100;
        int avg_u = cnt_uv ? (int)(sum_u / (uint64_t)cnt_uv) : 128;
        int avg_v = cnt_uv ? (int)(sum_v / (uint64_t)cnt_uv) : 128;
        uint64_t norm_sharp = (sharp_sum * 64ULL) / (uint64_t)(avg > 20 ? avg : 20);

        uint8_t *prev_y = NULL, *prev_u = NULL, *prev_v = NULL;
        int use_temporal = 0;

        pthread_mutex_lock(&g_lock);
        for (int i = 0; i < MAX_TRACKED_FDS; i++) {
            if (g_fds[i].in_use && g_fds[i].is_yuv420_fake_mjpg &&
                g_fds[i].width == w && g_fds[i].height == h) {
                v4l2_fd_state_t *st = &g_fds[i];
                int fnum = st->frame_cnt++;
                if (st->sw_gain_q8 < 256) st->sw_gain_q8 = 256;

                int copy_w = (dst_width < (int)w) ? dst_width : (int)w;
                int copy_h = (dst_height < (int)h) ? dst_height : (int)h;
                size_t need_sz = (size_t)copy_w * (size_t)copy_h * 3 / 2;
                if ((!st->prev_yuv || st->prev_w != (uint32_t)copy_w || st->prev_h != (uint32_t)copy_h) && real_mmap) {
                    free_prev_yuv_locked(st);
                    void *p = real_mmap(NULL, need_sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
                    if (p != MAP_FAILED) {
                        st->prev_yuv = (uint8_t *)p;
                        st->prev_yuv_size = need_sz;
                        st->prev_w = (uint32_t)copy_w;
                        st->prev_h = (uint32_t)copy_h;
                        st->prev_valid = 0;
                    }
                }
                if (st->prev_yuv && st->prev_w == (uint32_t)copy_w && st->prev_h == (uint32_t)copy_h) {
                    prev_y = st->prev_yuv;
                    prev_u = prev_y + (size_t)copy_w * copy_h;
                    prev_v = prev_u + ((size_t)copy_w / 2) * (copy_h / 2);
                    use_temporal = st->prev_valid;
                }

                if ((fnum == 0 || fnum == 1) && st->subdev_fd >= 0) {
                    if (fnum == 0) {
                        int ok = 0, mn = 0, mx = 0, df = 0;
                        query_ctrl_bounds(st->subdev_fd, V4L2_CID_VBLANK, &mn, &mx, &df, &ok);
                        if (ok) {
                            st->min_vblank = mn;
                            st->max_vblank = mx;
                            st->cur_vblank = mn;
                            st->has_vblank = 1;
                        }
                        query_ctrl_bounds(st->subdev_fd, V4L2_CID_EXPOSURE, &mn, &mx, &df, &ok);
                        if (ok) {
                            st->min_exp = mn;
                            st->max_exp = mx;
                            st->cur_exp = mx;
                        }
                    }
                    if (st->has_vblank) new_vb = st->cur_vblank;
                    new_exp = st->cur_exp;
                    new_again = st->cur_again;
                    new_dgain = st->cur_dgain;
                    if (st->has_wb_ctrls) {
                        new_rbal = st->cur_rbal;
                        new_bbal = st->cur_bbal;
                    }
                    reset_tp = 1;
                    ae_sfd = st->subdev_fd;
                } else if (fnum >= 2) {
                    /* Dynamic VBLANK extension up to +14000 lines in dim lighting so sensor integrates real photons */
                    if (st->has_vblank && st->subdev_fd >= 0 && (fnum % 2) == 0) {
                        int vb_cap = st->min_vblank + 14000;
                        if (vb_cap > st->max_vblank) vb_cap = st->max_vblank;
                        if (avg < 80 && st->cur_exp >= st->max_exp - 32 && st->cur_vblank < vb_cap) {
                            int step = (avg < 45) ? 4000 : 2500;
                            int nvb = st->cur_vblank + step;
                            if (nvb > vb_cap) nvb = vb_cap;
                            if (nvb != st->cur_vblank) {
                                st->cur_vblank = new_vb = nvb;
                                query_exp_after_vb = 1;
                            }
                        } else if (avg > 150 && st->cur_vblank > st->min_vblank) {
                            int nvb = st->cur_vblank - 2500;
                            if (nvb < st->min_vblank) nvb = st->min_vblank;
                            if (nvb != st->cur_vblank) {
                                st->cur_vblank = new_vb = nvb;
                                query_exp_after_vb = 1;
                            }
                        }
                    }

                    if (st->subdev_fd >= 0 && (fnum % 2) == 0) {
                        if (avg < 82) {
                            /* 1. Maximize Exposure -> 2. Increase Analog Gain -> 3. Digital Gain (if supported) */
                            if (st->cur_exp < st->max_exp) {
                                int step = st->max_exp / 3;
                                if (step < 64) step = 64;
                                int ne = st->cur_exp + step;
                                if (ne > st->max_exp) ne = st->max_exp;
                                st->cur_exp = new_exp = ne;
                            } else if (st->cur_again < st->max_again) {
                                int na = st->cur_again + 256;
                                if (na > st->max_again) na = st->max_again;
                                st->cur_again = new_again = na;
                            } else if (st->cur_dgain < st->max_dgain) {
                                int nd = st->cur_dgain + 256;
                                if (nd > st->max_dgain) nd = st->max_dgain;
                                st->cur_dgain = new_dgain = nd;
                            }
                        } else if (avg > 128) {
                            /* Reverse order: cut digital gain -> cut analog gain -> shorten exposure */
                            if (st->cur_dgain > st->min_dgain) {
                                int nd = st->cur_dgain - 256;
                                if (nd < st->min_dgain) nd = st->min_dgain;
                                st->cur_dgain = new_dgain = nd;
                            } else if (st->cur_again > st->min_again) {
                                int na = st->cur_again - 256;
                                if (na < st->min_again) na = st->min_again;
                                st->cur_again = new_again = na;
                            } else if (st->cur_exp > st->min_exp + 16) {
                                int ne = (st->cur_exp * 3) / 4;
                                if (ne < st->min_exp) ne = st->min_exp;
                                st->cur_exp = new_exp = ne;
                            }
                        }

                        if (st->has_wb_ctrls) {
                            if (avg_v < 127 && st->cur_rbal < 2200) {
                                int nr = st->cur_rbal + 64;
                                st->cur_rbal = new_rbal = (nr > 2200 ? 2200 : nr);
                            } else if (avg_v > 129 && st->cur_rbal > 900) {
                                int nr = st->cur_rbal - 64;
                                st->cur_rbal = new_rbal = (nr < 900 ? 900 : nr);
                            }
                            if (avg_u < 127 && st->cur_bbal < 2200) {
                                int nb = st->cur_bbal + 64;
                                st->cur_bbal = new_bbal = (nb > 2200 ? 2200 : nb);
                            } else if (avg_u > 129 && st->cur_bbal > 900) {
                                int nb = st->cur_bbal - 64;
                                st->cur_bbal = new_bbal = (nb < 900 ? 900 : nb);
                            }
                        }
                        ae_sfd = st->subdev_fd;
                    }

                    /* Pure grey-world Q8 AWB pre-bias toward neutral (128, 128) */
                    int tgt_u_q8 = (128 - avg_u) << 8;
                    int tgt_v_q8 = (128 - avg_v) << 8;
                    if (tgt_u_q8 > (28 << 8)) tgt_u_q8 = (28 << 8); else if (tgt_u_q8 < -(28 << 8)) tgt_u_q8 = -(28 << 8);
                    if (tgt_v_q8 > (28 << 8)) tgt_v_q8 = (28 << 8); else if (tgt_v_q8 < -(28 << 8)) tgt_v_q8 = -(28 << 8);
                    st->u_bias_q8 = (st->u_bias_q8 * 3 + tgt_u_q8) / 4;
                    st->v_bias_q8 = (st->v_bias_q8 * 3 + tgt_v_q8) / 4;

                    /* Moderate software lift only when hardware exposure+gain cannot reach target midtone */
                    int sig = (avg > 18) ? (avg - 16) : 3;
                    int desired_q8 = (62 * 256) / sig;
                    if (avg >= 78) desired_q8 = 256;
                    if (desired_q8 < 256) desired_q8 = 256;
                    if (desired_q8 > 704) desired_q8 = 704; /* max 2.75x to keep noise clean */
                    st->sw_gain_q8 = (st->sw_gain_q8 * 3 + desired_q8) / 4;
                    if (fnum == 5 || (fnum % 30) == 0) {
                        __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
                            "3A[%d] f=%d Y=%d U=%d V=%d vb=%d exp=%d ag=%d dg=%d sw=%d ub=%.1f vb_c=%.1f",
                            st->input_idx, fnum, avg, avg_u, avg_v,
                            st->cur_vblank, st->cur_exp, st->cur_again, st->cur_dgain,
                            st->sw_gain_q8, st->u_bias_q8 / 256.0, st->v_bias_q8 / 256.0);
                    }

                    /* Contrast autofocus sweep on ov8858 VCM (wv517s) */
                    if (st->vcm_fd >= 0) {
                        static const int coarse_pos[] = { 160, 240, 320, 400, 480, 560, 640, 720 };
                        if (st->af_state == 1 && fnum >= 4 && (fnum % 2) == 0) {
                            if (st->af_step_idx > 0 && norm_sharp > st->af_best_score) {
                                st->af_best_score = norm_sharp;
                                st->af_best_pos = st->af_cur_pos;
                            }
                            if (st->af_step_idx < 8) {
                                st->af_cur_pos = coarse_pos[st->af_step_idx++];
                                af_target = st->af_cur_pos;
                                vcm_sfd = st->vcm_fd;
                            } else {
                                st->af_state = 2;
                                st->af_step_idx = 0;
                                st->af_cur_pos = st->af_best_pos - 40;
                                if (st->af_cur_pos < 80) st->af_cur_pos = 80;
                                af_target = st->af_cur_pos;
                                vcm_sfd = st->vcm_fd;
                            }
                        } else if (st->af_state == 2 && (fnum % 2) == 0) {
                            if (norm_sharp > st->af_best_score) {
                                st->af_best_score = norm_sharp;
                                st->af_best_pos = st->af_cur_pos;
                            }
                            if (st->af_step_idx == 0) {
                                st->af_step_idx = 1;
                                st->af_cur_pos = st->af_best_pos + 40;
                                if (st->af_cur_pos > 900) st->af_cur_pos = 900;
                                af_target = st->af_cur_pos;
                                vcm_sfd = st->vcm_fd;
                            } else {
                                st->af_state = 3;
                                st->af_cur_pos = st->af_best_pos;
                                st->af_last_luma = avg;
                                st->af_cooldown = 45;
                                af_target = st->af_best_pos;
                                vcm_sfd = st->vcm_fd;
                                __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
                                    "AF locked pos=%d score=%llu avgY=%d",
                                    st->af_best_pos, (unsigned long long)st->af_best_score, avg);
                            }
                        } else if (st->af_state == 3) {
                            if (st->af_cooldown > 0) {
                                st->af_cooldown--;
                            } else if (abs(avg - st->af_last_luma) > 25) {
                                st->af_state = 1;
                                st->af_step_idx = 0;
                                st->af_best_score = 0;
                            }
                        }
                    }
                }
                sw_gain_q8 = st->sw_gain_q8;
                u_bias_q8 = st->u_bias_q8;
                v_bias_q8 = st->v_bias_q8;
                cur_again_snap = st->cur_again;
                do_sharp = (st->cur_again <= 512 && sw_gain_q8 <= 384);
                st->prev_valid = 1;
                break;
            }
        }
        pthread_mutex_unlock(&g_lock);

        if (ae_sfd >= 0 && real_ioctl) {
            if (reset_tp) { struct v4l2_control ct = { V4L2_CID_TEST_PATTERN, 0 }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &ct); }
            if (new_vb >= 0) {
                struct v4l2_control cv = { V4L2_CID_VBLANK, new_vb };
                if (real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &cv) == 0 && query_exp_after_vb) {
                    int ok = 0, mn = 0, mx = 0, df = 0;
                    query_ctrl_bounds(ae_sfd, V4L2_CID_EXPOSURE, &mn, &mx, &df, &ok);
                    if (ok) {
                        pthread_mutex_lock(&g_lock);
                        for (int i = 0; i < MAX_TRACKED_FDS; i++) {
                            if (g_fds[i].in_use && g_fds[i].subdev_fd == ae_sfd) {
                                g_fds[i].min_exp = mn;
                                g_fds[i].max_exp = mx;
                                if (g_fds[i].cur_exp > mx) g_fds[i].cur_exp = new_exp = mx;
                                else if (avg < 85) g_fds[i].cur_exp = new_exp = mx;
                                break;
                            }
                        }
                        pthread_mutex_unlock(&g_lock);
                    }
                }
            }
            if (new_exp >= 0) { struct v4l2_control c = { V4L2_CID_EXPOSURE, new_exp }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &c); }
            if (new_again >= 0) { struct v4l2_control c = { V4L2_CID_ANALOGUE_GAIN, new_again }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &c); }
            if (new_dgain >= 0) { struct v4l2_control c = { V4L2_CID_DIGITAL_GAIN, new_dgain }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &c); }
            if (new_rbal >= 0) { struct v4l2_control c = { V4L2_CID_RED_BALANCE, new_rbal }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &c); }
            if (new_bbal >= 0) { struct v4l2_control c = { V4L2_CID_BLUE_BALANCE, new_bbal }; real_ioctl(ae_sfd, (int)VIDIOC_S_CTRL, &c); }
        }
        if (vcm_sfd >= 0 && af_target >= 0 && real_ioctl) {
            struct v4l2_control cf = { V4L2_CID_FOCUS_ABSOLUTE, af_target };
            real_ioctl(vcm_sfd, (int)VIDIOC_S_CTRL, &cf);
        }

        int copy_w = (dst_width < (int)w) ? dst_width : (int)w;
        int copy_h = (dst_height < (int)h) ? dst_height : (int)h;
        if (copy_w <= 2 || copy_h <= 2) return -1;
        int rc = I420Copy(src_y, stride_y, src_u, stride_uv, src_v, stride_uv,
                          dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v, dst_stride_v,
                          copy_w, copy_h);
        if (rc == 0) {
            uint8_t y_lut[256], u_lut[256], v_lut[256];
            build_tone_luts(sw_gain_q8, u_bias_q8, v_bias_q8, 16, y_lut, u_lut, v_lut);
            int motion_y = (cur_again_snap >= 1024 || sw_gain_q8 >= 384) ? 15 : ((cur_again_snap > 512 || sw_gain_q8 > 300) ? 10 : 5);
            int motion_uv = 12;
            int edge_y_thresh = (cur_again_snap >= 1024 || sw_gain_q8 >= 384) ? 18 : ((cur_again_snap >= 512 || sw_gain_q8 >= 300) ? 12 : 0);

            /* Pass 1: Temporal EMA denoise on raw Y */
            if (prev_y && use_temporal) {
                for (int r = 0; r < copy_h; r++) {
                    uint8_t *dy = dst_y + (size_t)r * dst_stride_y;
                    uint8_t *py = prev_y + (size_t)r * (size_t)copy_w;
                    for (int c = 0; c < copy_w; c++) {
                        int cur = dy[c];
                        int prv = py[c];
                        int d = cur - prv;
                        if (d < 0) d = -d;
                        int flt = (d <= motion_y) ? ((prv * 5 + cur * 3 + 4) >> 3) : cur;
                        py[c] = (uint8_t)flt;
                        dy[c] = (uint8_t)flt;
                    }
                }
            } else if (prev_y) {
                for (int r = 0; r < copy_h; r++) {
                    memcpy(prev_y + (size_t)r * (size_t)copy_w, dst_y + (size_t)r * dst_stride_y, (size_t)copy_w);
                }
            }

            /* Apply edge-preserving spatial bilateral Y denoise (in high gain) + tone LUT */
            uint8_t raw_prev_y[3300];
            if (copy_w <= (int)sizeof(raw_prev_y)) {
                memcpy(raw_prev_y, dst_y, (size_t)copy_w);
                for (int c = 0; c < copy_w; c++) dst_y[c] = y_lut[raw_prev_y[c]];
                for (int r = 1; r + 1 < copy_h; r++) {
                    uint8_t *dy = dst_y + (size_t)r * dst_stride_y;
                    uint8_t *dy_n = dst_y + (size_t)(r + 1) * dst_stride_y;
                    int left = dy[0];
                    uint8_t cur_raw_0 = (uint8_t)left;
                    dy[0] = y_lut[left];
                    for (int c = 1; c + 1 < copy_w; c++) {
                        int center = dy[c];
                        int n_l = left, n_r = dy[c + 1], n_u = raw_prev_y[c], n_d = dy_n[c];
                        int n_ul = raw_prev_y[c - 1], n_ur = raw_prev_y[c + 1];
                        int n_dl = dy_n[c - 1], n_dr = dy_n[c + 1];
                        raw_prev_y[c - 1] = cur_raw_0;
                        cur_raw_0 = (uint8_t)center;
                        left = center;
                        if (edge_y_thresh > 0) {
                            /* 9-tap (3x3) edge-aware bilateral denoise + isolated 1px impulse removal */
                            int acc = center * 2, wt = 2;
                            if (abs(n_l - center) <= edge_y_thresh) { acc += n_l; wt++; }
                            if (abs(n_r - center) <= edge_y_thresh) { acc += n_r; wt++; }
                            if (abs(n_u - center) <= edge_y_thresh) { acc += n_u; wt++; }
                            if (abs(n_d - center) <= edge_y_thresh) { acc += n_d; wt++; }
                            if (abs(n_ul - center) <= edge_y_thresh) { acc += n_ul; wt++; }
                            if (abs(n_ur - center) <= edge_y_thresh) { acc += n_ur; wt++; }
                            if (abs(n_dl - center) <= edge_y_thresh) { acc += n_dl; wt++; }
                            if (abs(n_dr - center) <= edge_y_thresh) { acc += n_dr; wt++; }
                            if (wt == 2) {
                                center = (n_l + n_r + n_u + n_d + 2) >> 2;
                            } else {
                                center = (acc + (wt >> 1)) / wt;
                            }
                        } else if (do_sharp) {
                            int avg4 = (n_l + n_r + n_u + n_d + 2) >> 2;
                            int diff = center - avg4;
                            int ad = diff < 0 ? -diff : diff;
                            if (ad >= 3 && ad <= 24) center = clamp_u8(center + (diff >> 2));
                        }
                        dy[c] = y_lut[center];
                    }
                    raw_prev_y[copy_w - 2] = cur_raw_0;
                    raw_prev_y[copy_w - 1] = dy[copy_w - 1];
                    dy[copy_w - 1] = y_lut[dy[copy_w - 1]];
                }
                for (int c = 0; c < copy_w; c++) {
                    dst_y[(size_t)(copy_h - 1) * dst_stride_y + c] = y_lut[dst_y[(size_t)(copy_h - 1) * dst_stride_y + c]];
                }
            }

            /* Pass 2: Temporal + 5-tap spatial chroma denoise + white-balance/vibrance LUT */
            int cw = copy_w / 2, ch = copy_h / 2;
            if (prev_u && prev_v && use_temporal) {
                for (int r = 0; r < ch; r++) {
                    uint8_t *du = dst_u + (size_t)r * dst_stride_u;
                    uint8_t *dv = dst_v + (size_t)r * dst_stride_v;
                    uint8_t *pu = prev_u + (size_t)r * (size_t)cw;
                    uint8_t *pv = prev_v + (size_t)r * (size_t)cw;
                    for (int c = 0; c < cw; c++) {
                        int cu = du[c], cv = dv[c];
                        int fu = (abs(cu - pu[c]) <= motion_uv) ? ((pu[c] * 5 + cu * 3 + 4) >> 3) : cu;
                        int fv = (abs(cv - pv[c]) <= motion_uv) ? ((pv[c] * 5 + cv * 3 + 4) >> 3) : cv;
                        pu[c] = (uint8_t)fu; pv[c] = (uint8_t)fv;
                        du[c] = (uint8_t)fu; dv[c] = (uint8_t)fv;
                    }
                }
            } else if (prev_u && prev_v) {
                for (int r = 0; r < ch; r++) {
                    memcpy(prev_u + (size_t)r * (size_t)cw, dst_u + (size_t)r * dst_stride_u, (size_t)cw);
                    memcpy(prev_v + (size_t)r * (size_t)cw, dst_v + (size_t)r * dst_stride_v, (size_t)cw);
                }
            }
            uint8_t raw_prev_u[1650], raw_prev_v[1650];
            if (cw <= (int)sizeof(raw_prev_u)) {
                memcpy(raw_prev_u, dst_u, (size_t)cw);
                memcpy(raw_prev_v, dst_v, (size_t)cw);
                for (int c = 0; c < cw; c++) {
                    dst_u[c] = u_lut[raw_prev_u[c]];
                    dst_v[c] = v_lut[raw_prev_v[c]];
                }
                for (int r = 1; r + 1 < ch; r++) {
                    uint8_t *du = dst_u + (size_t)r * dst_stride_u;
                    uint8_t *du_n = dst_u + (size_t)(r + 1) * dst_stride_u;
                    uint8_t *dv = dst_v + (size_t)r * dst_stride_v;
                    uint8_t *dv_n = dst_v + (size_t)(r + 1) * dst_stride_v;
                    uint8_t *dy_row = dst_y + (size_t)(r * 2) * dst_stride_y;
                    int lu = du[0], lv = dv[0];
                    uint8_t cu0 = (uint8_t)lu, cv0 = (uint8_t)lv;
                    du[0] = u_lut[lu]; dv[0] = v_lut[lv];
                    for (int c = 1; c + 1 < cw; c++) {
                        int cu = du[c], cv = dv[c];
                        int su = (cu * 2 + lu + du[c + 1] + raw_prev_u[c] + du_n[c] + 3) / 6;
                        int sv = (cv * 2 + lv + dv[c + 1] + raw_prev_v[c] + dv_n[c] + 3) / 6;
                        raw_prev_u[c - 1] = cu0; raw_prev_v[c - 1] = cv0;
                        cu0 = (uint8_t)cu; cv0 = (uint8_t)cv;
                        lu = cu; lv = cv;
                        int ou = u_lut[su];
                        int ov = v_lut[sv];
                        /* Desaturate deep near-black shadows (<28) to avoid shadow color tint */
                        int yl = dy_row[c * 2];
                        if (yl < 28) {
                            int w_sh = (yl <= 16) ? 0 : (yl - 16);
                            ou = 128 + (((ou - 128) * w_sh) / 12);
                            ov = 128 + (((ov - 128) * w_sh) / 12);
                        }
                        du[c] = (uint8_t)ou;
                        dv[c] = (uint8_t)ov;
                    }
                    raw_prev_u[cw - 2] = cu0; raw_prev_v[cw - 2] = cv0;
                    raw_prev_u[cw - 1] = du[cw - 1]; raw_prev_v[cw - 1] = dv[cw - 1];
                    du[cw - 1] = u_lut[du[cw - 1]];
                    dv[cw - 1] = v_lut[dv[cw - 1]];
                }
                for (int c = 0; c < cw; c++) {
                    dst_u[(size_t)(ch - 1) * dst_stride_u + c] = u_lut[dst_u[(size_t)(ch - 1) * dst_stride_u + c]];
                    dst_v[(size_t)(ch - 1) * dst_stride_v + c] = v_lut[dst_v[(size_t)(ch - 1) * dst_stride_v + c]];
                }
            }
        }
        return rc;
    }

    if (real_MJPGToI420) {
        return real_MJPGToI420(sample, sample_size,
                               dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v, dst_stride_v,
                               src_width, src_height, dst_width, dst_height);
    }
    return -1;
}

void *allocate_camera_metadata(size_t entry_capacity, size_t data_capacity) {
    ensure_init();
    if (!real_alloc_meta) return NULL;
    return real_alloc_meta(entry_capacity + 64, data_capacity + 4096);
}

int add_camera_metadata_entry(void *dst, uint32_t tag, const void *data, size_t data_count) {
    ensure_init();
    if (!real_add_meta) return -1;
    if (tag == 0x150000 /* ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL */ && data_count == 1) {
        uint8_t lvl = 2; /* ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_LEGACY */
        return real_add_meta(dst, tag, &lvl, 1);
    }
    if (tag == 0x80005 /* ANDROID_LENS_FACING */ && data_count == 1) {
        uint8_t facing = (g_last_input == 1) ? 1 /* BACK */ : 0 /* FRONT */;
        int rc = real_add_meta(dst, tag, &facing, 1);
        float focal = (g_last_input == 1) ? 3.5f : 2.2f;
        float phys[2] = { 3.6f, 2.7f };
        int rc1 = real_add_meta(dst, 0x90002 /* ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS */, &focal, 1);
        int rc2 = real_add_meta(dst, 0xf0005 /* ANDROID_SENSOR_INFO_PHYSICAL_SIZE */, phys, 2);
        __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
            "Injected facing=%u input=%d focal_rc=%d phys_rc=%d", facing, g_last_input, rc1, rc2);
        return rc;
    }
    if (tag == 0x10014 /* ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES */) {
        static const int32_t fps_ranges[] = { 15, 30, 30, 30 };
        __android_log_print(ANDROID_LOG_INFO, SHIM_TAG,
            "Injecting AE_AVAILABLE_TARGET_FPS_RANGES {[15,30],[30,30]} (was count=%zu)", data_count);
        return real_add_meta(dst, tag, fps_ranges, 4);
    }
    if (tag == 0xc000f /* ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS */) {
        return real_add_meta(dst, tag, data, data_count);
    }
    return real_add_meta(dst, tag, data, data_count);
}

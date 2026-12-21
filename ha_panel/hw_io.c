#include "hw_io.h"
#include "app_cfg.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int g_vo_fd = -1;
static int g_ioctrl_fd = -1;
static int g_touch_fd = -1;
static touch_info_t g_touch = {0, 1023, 0, 599, 0, 0, 0, 0, false, 0};

static void clear_fb0(void) {
    int fbd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fbd < 0) return;
    uint32_t row[1024];
    for (int i = 0; i < 1024; i++) row[i] = 0xFF11151C;
    for (int y = 0; y < 1200; y++) {
        if (write(fbd, row, sizeof(row)) <= 0) break;
    }
    close(fbd);
}

void hw_init(int brightness) {
    clear_fb0();

    int vfd = open("/dev/vo", O_RDONLY | O_CLOEXEC);
    if (vfd >= 0) {
        uint32_t dev = 0;
        ioctl(vfd, 0x40044f00, &dev);
        uint32_t pub_attr[15] = {0};
        pub_attr[1] = 64; /* MIPI */
        pub_attr[2] = 19; /* 1024x600@60 */
        ioctl(vfd, 0x403c4f04, pub_attr);
        ioctl(vfd, 0x4f02, 0);
        g_vo_fd = vfd;
    } else {
        perror("open /dev/vo");
    }

    int ifd = open("/dev/gl_ioctrl", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (ifd >= 0) {
        ioctl(ifd, 0x866, 1); /* lcd_pwr_pio = 1 */
        ioctl(ifd, 0x86a, 0); /* bk_off_pio = 0 */
        ioctl(ifd, 0x869, 1); /* bk_on_pio = 1 */
        ioctl(ifd, 0x867, brightness);
        ioctl(ifd, 0x86c, 0); /* request initial input state */
        g_ioctrl_fd = ifd;
    } else {
        perror("open /dev/gl_ioctrl");
    }
}

void hw_deinit(void) {
    if (g_ioctrl_fd >= 0) {
        ioctl(g_ioctrl_fd, 0x867, 0); /* brightness = 0 */
        ioctl(g_ioctrl_fd, 0x869, 0); /* bk_on_pio = 0 */
        ioctl(g_ioctrl_fd, 0x86a, 1); /* bk_off_pio = 1 */
        ioctl(g_ioctrl_fd, 0x866, 0); /* lcd_pwr_pio = 0 */
        close(g_ioctrl_fd);
        g_ioctrl_fd = -1;
    }
    clear_fb0();
    if (g_vo_fd >= 0) {
        close(g_vo_fd);
        g_vo_fd = -1;
    }
}

void hw_set_brightness(int level) {
    if (g_ioctrl_fd < 0) return;
    if (level < 0) level = 0;
    if (level > 10) level = 10;
    ioctl(g_ioctrl_fd, 0x867, (unsigned long)level);
}

void hw_set_rgb(int r, int g, int b) {
    static int last_r = -1, last_g = -1, last_b = -1;
    if (g_ioctrl_fd < 0) return;
    if (r < 0) r = 0;
    if (g < 0) g = 0;
    if (b < 0) b = 0;
    if (r != last_r) {
        ioctl(g_ioctrl_fd, 0x86e, (unsigned long)r);
        last_r = r;
    }
    if (g != last_g) {
        ioctl(g_ioctrl_fd, 0x86f, (unsigned long)g);
        last_g = g;
    }
    if (b != last_b) {
        ioctl(g_ioctrl_fd, 0x870, (unsigned long)b);
        last_b = b;
    }
}

void hw_set_key_led(int idx, bool on) {
    if (g_ioctrl_fd < 0 || idx < 0 || idx > 3) return;
    ioctl(g_ioctrl_fd, 0x862 + (unsigned long)idx, on ? 1UL : 0UL);
}

bool hw_poll_keys(uint8_t *key_mask_out) {
    if (g_ioctrl_fd < 0) return false;
    uint32_t ev = 0;
    ssize_t n = read(g_ioctrl_fd, &ev, sizeof(ev));
    if (n == 4) {
        if (key_mask_out) *key_mask_out = (uint8_t)((ev >> 8) & 0x0F);
        return true;
    }
    return false;
}

void hw_touch_init(void) {
    g_touch_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (g_touch_fd < 0) {
        perror("open /dev/input/event0");
        return;
    }
    struct input_absinfo abs_x, abs_y;
    if (ioctl(g_touch_fd, EVIOCGABS(ABS_X), &abs_x) == 0 && abs_x.maximum > abs_x.minimum) {
        g_touch.min_x = abs_x.minimum;
        g_touch.max_x = abs_x.maximum;
    }
    if (ioctl(g_touch_fd, EVIOCGABS(ABS_Y), &abs_y) == 0 && abs_y.maximum > abs_y.minimum) {
        g_touch.min_y = abs_y.minimum;
        g_touch.max_y = abs_y.maximum;
    }
    APP_LOG("Touch range: X=[%d..%d] Y=[%d..%d]\n",
            g_touch.min_x, g_touch.max_x, g_touch.min_y, g_touch.max_y);
}

static int map_coord(int val, int min_v, int max_v, int screen_max) {
    if (max_v <= min_v) return val;
    int mapped = ((val - min_v) * screen_max) / (max_v - min_v);
    if (mapped < 0) mapped = 0;
    if (mapped > screen_max) mapped = screen_max;
    return mapped;
}

void hw_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    data->continue_reading = false;
    if (g_touch_fd < 0) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    struct input_event ev;
    bool got_syn = false;
    while (read(g_touch_fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
        g_touch.event_count++;
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) {
                g_touch.last_raw_x = ev.value;
                g_touch.last_x = map_coord(ev.value, g_touch.min_x, g_touch.max_x, 1023);
            } else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) {
                g_touch.last_raw_y = ev.value;
                g_touch.last_y = map_coord(ev.value, g_touch.min_y, g_touch.max_y, 599);
            } else if (ev.code == ABS_MT_TRACKING_ID) {
                g_touch.pressed = (ev.value != -1);
            }
        } else if (ev.type == EV_KEY && (ev.code == BTN_TOUCH || ev.code == BTN_MOUSE)) {
            g_touch.pressed = (ev.value != 0);
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            got_syn = true;
            /* Stop at SYN_REPORT so fast taps (press + release in one tick) are never swallowed */
            data->continue_reading = true;
            break;
        }
    }
    (void)got_syn;
    data->point.x = (int32_t)g_touch.last_x;
    data->point.y = (int32_t)g_touch.last_y;
    data->state = g_touch.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void hw_touch_get_info(touch_info_t *info) {
    if (info) *info = g_touch;
}

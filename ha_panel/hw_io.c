#include "hw_io.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int g_vo_fd = -1;
static int g_ioctrl_fd = -1;

void hw_init(int brightness) {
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
    (void)g_vo_fd;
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

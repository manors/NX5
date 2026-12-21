#include "cam_mgr.h"
#include "app_cfg.h"
#include "app_fonts.h"
#include "card_common.h"
#include "ui_dashboard.h"
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    int rt_idx;
    char url[160];
    int out_w;
    int out_h;
    void *shm;
    size_t shm_sz;
    uint32_t last_seq;
    lv_image_dsc_t dsc;
} cam_slot_rt_t;

static pid_t g_vdec_pid = -1;
static int g_vdec_in = -1;
static cam_slot_rt_t g_cam_slots[CAM_MAX_SLOTS];
static int g_cam_slot_cnt = 0;
static int g_cur_page = -1;
static int g_cur_subpage = -1;

/* Fullscreen state */
static bool g_fs_open = false;
static lv_obj_t *g_fs_modal = NULL;
static lv_obj_t *g_fs_img = NULL;
static void *g_fs_shm = NULL;
static size_t g_fs_shm_sz = 0;
static uint32_t g_fs_last_seq = 0;
static lv_image_dsc_t g_fs_dsc;

static void ensure_helper_running(void) {
    if (g_vdec_pid > 0 && g_vdec_in >= 0) return;
    int pfd[2], rfd[2];
    if (pipe(pfd) != 0) return;
    if (pipe(rfd) != 0) { close(pfd[0]); close(pfd[1]); return; }
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[1]);
        close(rfd[0]);
        dup2(pfd[0], STDIN_FILENO);
        dup2(rfd[1], STDOUT_FILENO);
        close(pfd[0]);
        close(rfd[1]);
        setenv("LD_LIBRARY_PATH", "/system/lib:/system/user/lib", 1);
        execl("/data/bin/vdec_helper", "vdec_helper", (char *)NULL);
        _exit(127);
    }
    close(pfd[0]);
    close(rfd[1]);
    if (pid > 0) {
        g_vdec_pid = pid;
        g_vdec_in = pfd[1];
        /* Wait briefly for libVideoDec.so init_before_main (VO_Enable) before hw_init() */
        char buf[32];
        ssize_t n = read(rfd[0], buf, sizeof(buf) - 1);
        (void)n;
        cam_mgr_set_debug(g_cfg.debug_log);
    } else {
        close(pfd[1]);
    }
    close(rfd[0]);
}

static void send_cmd(const char *cmd) {
    if (g_vdec_in >= 0) {
        ssize_t r = write(g_vdec_in, cmd, strlen(cmd));
        (void)r;
    }
}

void cam_mgr_set_debug(bool enabled) {
    send_cmd(enabled ? "DEBUG 1\n" : "DEBUG 0\n");
}

static void unmap_all_slots(void) {
    card_rt_t *cards = ui_dashboard_get_rt_cards();
    int cnt = ui_dashboard_get_rt_count();
    for (int i = 0; i < g_cam_slot_cnt; i++) {
        int ridx = g_cam_slots[i].rt_idx;
        if (cards && ridx >= 0 && ridx < cnt && cards[ridx].cam_img) {
            lv_image_set_src(cards[ridx].cam_img, NULL);
        }
        if (g_cam_slots[i].shm && g_cam_slots[i].shm != MAP_FAILED) {
            munmap(g_cam_slots[i].shm, g_cam_slots[i].shm_sz);
        }
        g_cam_slots[i].shm = NULL;
        char shm_path[64];
        snprintf(shm_path, sizeof(shm_path), "/tmp/cam_%d.shm", i);
        unlink(shm_path);
    }
    g_cam_slot_cnt = 0;
}

static void apply_subpage_streams(void) {
    send_cmd("STOPALL\n");
    unmap_all_slots();
    if (g_cur_page < 0 || g_fs_open) return;

    int cnt = ui_dashboard_get_rt_count();
    card_rt_t *cards = ui_dashboard_get_rt_cards();
    for (int i = 0; i < cnt && g_cam_slot_cnt < CAM_MAX_SLOTS; i++) {
        card_rt_t *rt = &cards[i];
        if (strcmp(rt->node->type, "camera") != 0) continue;
        if (rt->page_idx != g_cur_page || rt->subpage_idx != g_cur_subpage) continue;
        if (!rt->node->entity_id[0]) continue;

        int slot = g_cam_slot_cnt++;
        cam_slot_rt_t *cs = &g_cam_slots[slot];
        memset(cs, 0, sizeof(*cs));
        cs->rt_idx = i;
        snprintf(cs->url, sizeof(cs->url), "%s", rt->node->entity_id);
        cs->out_w = (rt->cam_w >= 64) ? rt->cam_w : 304;
        cs->out_h = (rt->cam_h >= 64) ? rt->cam_h : 168;
        /* Align dimensions for VGS hardware scaler (w multiple of 16, h multiple of 4) */
        cs->out_w = (cs->out_w + 15) & ~15;
        cs->out_h = (cs->out_h + 3) & ~3;

        char shm_path[64];
        snprintf(shm_path, sizeof(shm_path), "/tmp/cam_%d.shm", slot);
        unlink(shm_path);
        char cmd[320];
        snprintf(cmd, sizeof(cmd), "PLAY %d %s %s %d %d\n",
                 slot, cs->url, shm_path, cs->out_w, cs->out_h);
        ensure_helper_running();
        send_cmd(cmd);
    }
}

void cam_mgr_init(void) {
    memset(g_cam_slots, 0, sizeof(g_cam_slots));
    ensure_helper_running();
}

void cam_mgr_deinit(void) {
    send_cmd("STOPALL\n");
    unmap_all_slots();
    if (g_fs_shm && g_fs_shm != MAP_FAILED) {
        munmap(g_fs_shm, g_fs_shm_sz);
        g_fs_shm = NULL;
    }
    unlink("/tmp/cam_fs.shm");
    if (g_vdec_in >= 0) { close(g_vdec_in); g_vdec_in = -1; }
    if (g_vdec_pid > 0) {
        kill(g_vdec_pid, SIGTERM);
        waitpid(g_vdec_pid, NULL, 0);
        g_vdec_pid = -1;
    }
}

void cam_mgr_set_active_subpage(int page_idx, int subpage_idx) {
    if (page_idx == g_cur_page && subpage_idx == g_cur_subpage) return;
    g_cur_page = page_idx;
    g_cur_subpage = subpage_idx;
    if (!g_fs_open) apply_subpage_streams();
}

static void derive_hd_url(const char *sd, const char *explicit_hd, char *out, size_t sz) {
    if (explicit_hd && explicit_hd[0]) {
        snprintf(out, sz, "%s", explicit_hd);
        return;
    }
    snprintf(out, sz, "%s", sd);
}

static void fs_close_cb(lv_event_t *e) {
    (void)e;
    g_fs_open = false;
    send_cmd("STOPALL\n");
    if (g_fs_img) {
        lv_image_set_src(g_fs_img, NULL);
        g_fs_img = NULL;
    }
    if (g_fs_shm && g_fs_shm != MAP_FAILED) {
        munmap(g_fs_shm, g_fs_shm_sz);
        g_fs_shm = NULL;
    }
    unlink("/tmp/cam_fs.shm");
    if (g_fs_modal) {
        lv_obj_add_flag(g_fs_modal, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(g_fs_modal);
        g_fs_modal = NULL;
    }
    apply_subpage_streams();
}

void cam_mgr_open_fullscreen(const char *title, const char *sd_url, const char *hd_url) {
    if (g_fs_open) return;
    char url[160];
    derive_hd_url(sd_url, hd_url, url, sizeof(url));
    APP_LOG("cam_mgr_open_fullscreen: %s -> %s\n", title ? title : "", url);

    g_fs_open = true;
    send_cmd("STOPALL\n");
    unmap_all_slots();

    ensure_helper_running();
    g_fs_last_seq = 0;
    unlink("/tmp/cam_fs.shm");
    send_cmd("PLAY 0 ");
    send_cmd(url);
    send_cmd(" /tmp/cam_fs.shm 1024 600\n");

    g_fs_modal = lv_obj_create(lv_layer_top());
    lv_obj_set_size(g_fs_modal, 1024, 600);
    lv_obj_set_style_bg_color(g_fs_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(g_fs_modal, 0, 0);
    lv_obj_set_style_pad_all(g_fs_modal, 0, 0);
    lv_obj_remove_flag(g_fs_modal, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_fs_modal, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(g_fs_modal, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(g_fs_modal, fs_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *loading = lv_label_create(g_fs_modal);
    lv_obj_set_style_text_font(loading, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(loading, lv_color_hex(0x94A3B8), 0);
    lv_label_set_text(loading, "Loading stream...");
    lv_obj_center(loading);

    g_fs_img = lv_image_create(g_fs_modal);
    lv_obj_set_size(g_fs_img, 1024, 600);
    lv_obj_center(g_fs_img);
    lv_obj_remove_flag(g_fs_img, LV_OBJ_FLAG_CLICKABLE);
}

static void try_update_shm_img(const char *path, void **shm_p, size_t *sz_p,
                               uint32_t *last_seq, lv_image_dsc_t *dsc, lv_obj_t *img_obj) {
    if (!img_obj) return;
    if (!*shm_p) {
        int fd = open(path, O_RDONLY);
        if (fd < 0) return;
        off_t sz = lseek(fd, 0, SEEK_END);
        if (sz <= (off_t)sizeof(cam_shm_hdr_t)) { close(fd); return; }
        void *m = mmap(NULL, (size_t)sz, PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (m == MAP_FAILED) return;
        *shm_p = m;
        *sz_p = (size_t)sz;
    }
    cam_shm_hdr_t *hdr = (cam_shm_hdr_t *)(*shm_p);
    uint32_t seq = hdr->seq;
    if (hdr->magic != 0x43414D31U || seq == 0 || seq == *last_seq) return;
    __sync_synchronize();
    size_t frame_sz = (size_t)hdr->stride * (size_t)hdr->height;
    size_t buf_off = 0;
    if (hdr->reserved[0] == frame_sz && sizeof(cam_shm_hdr_t) + 2 * frame_sz <= *sz_p) {
        buf_off = (size_t)((seq - 1U) & 1U) * frame_sz;
    } else if (sizeof(cam_shm_hdr_t) + frame_sz > *sz_p) {
        return;
    }

    *last_seq = seq;
    memset(dsc, 0, sizeof(*dsc));
    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_XRGB8888;
    dsc->header.w = hdr->width;
    dsc->header.h = hdr->height;
    dsc->header.stride = hdr->stride;
    dsc->data_size = (uint32_t)frame_sz;
    dsc->data = (const uint8_t *)(*shm_p) + sizeof(cam_shm_hdr_t) + buf_off;

    lv_image_set_src(img_obj, dsc);
    lv_obj_invalidate(img_obj);
}

void cam_mgr_tick(void) {
    if (g_fs_open && g_fs_img) {
        try_update_shm_img("/tmp/cam_fs.shm", &g_fs_shm, &g_fs_shm_sz,
                           &g_fs_last_seq, &g_fs_dsc, g_fs_img);
        return;
    }
    card_rt_t *cards = ui_dashboard_get_rt_cards();
    int cnt = ui_dashboard_get_rt_count();
    for (int i = 0; i < g_cam_slot_cnt; i++) {
        cam_slot_rt_t *cs = &g_cam_slots[i];
        if (cs->rt_idx < 0 || cs->rt_idx >= cnt) continue;
        lv_obj_t *img_obj = cards[cs->rt_idx].cam_img;
        char shm_path[64];
        snprintf(shm_path, sizeof(shm_path), "/tmp/cam_%d.shm", i);
        try_update_shm_img(shm_path, &cs->shm, &cs->shm_sz,
                           &cs->last_seq, &cs->dsc, img_obj);
    }
}

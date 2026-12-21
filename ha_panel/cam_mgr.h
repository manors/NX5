#ifndef CAM_MGR_H
#define CAM_MGR_H

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#define CAM_MAX_SLOTS 16

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t reserved[3];
} cam_shm_hdr_t;

void cam_mgr_init(void);
void cam_mgr_deinit(void);
void cam_mgr_set_debug(bool enabled);
void cam_mgr_set_active_subpage(int page_idx, int subpage_idx);
void cam_mgr_tick(void);
void cam_mgr_open_fullscreen(const char *title, const char *sd_url, const char *hd_url);

#endif
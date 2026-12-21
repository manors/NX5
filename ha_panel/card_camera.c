#include "card_common.h"
#include "app_fonts.h"
#include "cam_mgr.h"
#include "mdi_icons.h"
#include <stdio.h>

void card_camera_build(card_rt_t *rt) {
    lv_obj_t *card = rt->card_obj;
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_clip_corner(card, true, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x0B0F17), 0);

    /* Fit 16:9 video cleanly inside card */
    int vw = rt->pw;
    int vh = (vw * 9) / 16;
    if (vh > rt->ph) {
        vh = rt->ph;
        vw = (vh * 16) / 9;
    }
    rt->cam_w = vw & ~1;
    rt->cam_h = vh & ~1;

    rt->cam_img = lv_image_create(card);
    lv_obj_set_size(rt->cam_img, rt->cam_w, rt->cam_h);
    lv_obj_center(rt->cam_img);
    lv_obj_remove_flag(rt->cam_img, LV_OBJ_FLAG_CLICKABLE);
}

void card_camera_click(card_rt_t *rt) {
    if (!rt || !rt->node) return;
    cam_mgr_open_fullscreen(rt->node->title, rt->node->entity_id, rt->node->hd_url);
}

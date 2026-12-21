TOOLCHAIN ?= ../.deps/arm-linux-musleabi-cross/bin
LVGL_DIR  ?= ../.deps/lvgl-9.2.2

CC     := $(TOOLCHAIN)/arm-linux-musleabi-gcc
STRIP  := $(TOOLCHAIN)/arm-linux-musleabi-strip

GLIBC_CC    ?= arm-linux-gnueabi-gcc
GLIBC_STRIP ?= arm-linux-gnueabi-strip

CFLAGS  := -Os -Wall -Wextra -I. -I$(LVGL_DIR) -DLV_CONF_INCLUDE_SIMPLE
LDFLAGS := -static -lpthread -lm

APP_SRCS := main.c ui_dashboard.c ui_editor.c card_switch.c card_sensor.c card_climate.c card_cover.c card_vacuum.c card_camera.c cam_mgr.c ui_settings.c ui_network.c dash_cfg.c ha_api.c app_fonts.c mdi_icons.c net_mgr.c hw_io.c app_cfg.c
LVGL_SRCS := $(shell find $(LVGL_DIR)/src -name '*.c' 2>/dev/null)

OBJS := $(patsubst %.c,build/app/%.o,$(APP_SRCS)) \
        $(patsubst $(LVGL_DIR)/src/%.c,build/lvgl/%.o,$(LVGL_SRCS))

TARGET := ha_panel

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) -o $@ $^ $(LDFLAGS)
	$(STRIP) $@
	ls -lh $@

build/app/%.o: %.c lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/lvgl/%.o: $(LVGL_DIR)/src/%.c lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wno-unused-parameter -c $< -o $@

clean:
	rm -rf build $(TARGET) vdec_helper

vdec_helper: vdec_helper.c
	$(GLIBC_CC) -O2 -mfpu=neon -mfloat-abi=softfp -Wall -Wextra $< -o $@ -ldl -lpthread -lm
	$(GLIBC_STRIP) $@
	ls -lh $@

.PHONY: all clean vdec_helper

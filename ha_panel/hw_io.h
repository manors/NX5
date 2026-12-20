#ifndef HW_IO_H
#define HW_IO_H

#include <stdbool.h>
#include <stdint.h>

void hw_init(int brightness);
void hw_set_rgb(int r, int g, int b);
void hw_set_key_led(int idx, bool on);
bool hw_poll_keys(uint8_t *key_mask_out);

#endif

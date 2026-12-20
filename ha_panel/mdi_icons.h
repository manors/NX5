#ifndef MDI_ICONS_H
#define MDI_ICONS_H

#include <stddef.h>
#include <stdint.h>

uint32_t mdi_lookup_cp(const char *name);
void mdi_get_utf8(const char *name, char *out, size_t out_len);
int mdi_get_count(void);

#endif

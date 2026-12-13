#ifndef HK_HOST_H
#define HK_HOST_H
#include <utils/types.h>
extern u32 hk_fake_ms;
extern u32 hk_hw_type;
extern u32 hk_gpio_level;
void hk_host_reset(void);
void hk_heap_reset(void);
/* hk_file.c: the one "file" the fake FatFs serves (any path). */
void hk_file_set(const u8 *data, u32 size);
#endif

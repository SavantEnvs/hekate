/*
 * Host environment for hekate's bdk code (mayhem harness build only):
 * libc-backed zalloc, a fake millisecond clock, and inert hardware drivers
 * (GPIO, pinmux, clocks, 5V regulator, fuses). Only the parsers are real.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <utils/types.h>
#include "hk_host.h"

/* Live allocations made through the bdk heap API, released per input. */
static void **hk_live;
static size_t hk_nlive, hk_cap;

static void *hk_track(void *p)
{
	if (!p)
		return p;
	if (hk_nlive == hk_cap)
	{
		hk_cap = hk_cap ? hk_cap * 2 : 1024;
		hk_live = realloc(hk_live, hk_cap * sizeof(*hk_live));
	}
	hk_live[hk_nlive++] = p;
	return p;
}

void *hk_malloc(size_t size) { return hk_track(malloc(size)); }
void *hk_calloc(size_t num, size_t size) { return hk_track(calloc(num, size)); }
void *hk_zalloc(size_t size) { return hk_track(calloc(1, size)); }

void hk_free(void *buf)
{
	if (!buf)
		return;
	for (size_t i = hk_nlive; i-- > 0;)
	{
		if (hk_live[i] == buf)
		{
			hk_live[i] = hk_live[--hk_nlive];
			break;
		}
	}
	free(buf); /* untracked pointers still reach ASan (invalid free) */
}

void hk_heap_reset(void)
{
	while (hk_nlive)
		free(hk_live[--hk_nlive]);
}

u32 hk_fake_ms;
u32 hk_hw_type;
u32 hk_gpio_level; /* value every gpio_read() returns */

u32  get_tmr_ms(void) { return ++hk_fake_ms; }
u32  get_tmr_us(void) { return hk_fake_ms * 1000u; }
u32  get_tmr_s(void)  { return hk_fake_ms / 1000u; }
void msleep(u32 ms)   { hk_fake_ms += ms; }
void usleep(u32 us)   { hk_fake_ms += us / 1000u; }

u32  fuse_read_hw_type(void) { return hk_hw_type; }

void gpio_config(u32 port, u32 pins, int mode) { (void)port; (void)pins; (void)mode; }
void gpio_output_enable(u32 port, u32 pins, int enable) { (void)port; (void)pins; (void)enable; }
void gpio_direction_input(u32 port, u32 pins) { (void)port; (void)pins; }
void gpio_direction_output(u32 port, u32 pins, int high) { (void)port; (void)pins; (void)high; }
void gpio_write(u32 port, u32 pins, int high) { (void)port; (void)pins; (void)high; }
int  gpio_read(u32 port, u32 pins) { (void)port; (void)pins; return (int)hk_gpio_level; }

void pinmux_config_uart(u32 idx) { (void)idx; }
void clock_enable_uart(u32 idx) { (void)idx; }
void clock_disable_uart(u32 idx) { (void)idx; }
void clock_enable_extperiph2(void) {}
void clock_disable_extperiph2(void) {}

static u32 hk_5v_mask;
void regulator_5v_enable(u8 dev)  { hk_5v_mask |= dev; }
void regulator_5v_disable(u8 dev) { hk_5v_mask &= ~(u32)dev; }
bool regulator_5v_get_dev_enabled(u8 dev) { return (hk_5v_mask & dev) != 0; }
void hk_host_reset(void) { hk_5v_mask = 0; }

int max17050_get_property(int property, int *value) { (void)property; *value = 4000; return 0; }

/*
 * Referenced only by util.c's panic/power-off paths, which the parsers never
 * take; reaching one on the host is a harness bug, so trap.
 */
void watchdog_start(u32 us, u32 mode) { (void)us; (void)mode; __builtin_trap(); }
void bpmp_halt(void) { __builtin_trap(); }
void hw_deinit(bool keep_display) { (void)keep_display; __builtin_trap(); }
void sd_end(void) { __builtin_trap(); }
int  i2c_send_byte(u32 i2c_idx, u32 dev_addr, u32 reg, u8 val) { (void)i2c_idx; (void)dev_addr; (void)reg; (void)val; __builtin_trap(); }
u8   i2c_recv_byte(u32 i2c_idx, u32 dev_addr, u32 reg) { (void)i2c_idx; (void)dev_addr; (void)reg; __builtin_trap(); }

/* Console output (FatFs error messages): no screen on the host. */
void gfx_printf(const char *fmt, ...) { (void)fmt; }

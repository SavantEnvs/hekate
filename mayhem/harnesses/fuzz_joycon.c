/*
 * fuzz_joycon: the Joy-Con / Sio UART rail driver (bdk/input/joycon.c).
 *
 * Drives the public API exactly as hekate/Nyx do: jc_init_hw() once, then
 * joycon_poll() repeatedly. The only untrusted input is what the controller
 * sends back on its UART, which reaches the driver through uart_recv() — that
 * is what this harness fakes.
 *
 * Input layout:
 *   byte 0     : bit0 selects the console type (0 = Icosa/Joy-Con rail,
 *                1 = Hoag/Lite with the built-in "Sio" controller MCU).
 *   then frames: [len:1][len bytes]  — each uart_recv() call returns one frame
 *                (truncated to the caller's buffer size), 0 bytes once input
 *                runs out.
 *
 * The driver keeps its device state in file-scope statics; the harness
 * includes joycon.c so it can reset them before every input (each input's
 * result depends only on that input). The SoC pinmux registers the driver
 * writes are backed by an anonymous mapping at their physical address.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>

#include <input/joycon.c>
#include "hk_host.h"

static const uint8_t *g_in;
static size_t g_left;

void uart_init(u32 idx, u32 baud, u32 mode) { (void)idx; (void)baud; (void)mode; }
void uart_wait_xfer(u32 idx, u32 which) { (void)idx; (void)which; }
void uart_send(u32 idx, const u8 *buf, u32 len) { (void)idx; (void)buf; (void)len; }
void uart_invert(u32 idx, bool enable, u32 invert_mask) { (void)idx; (void)enable; (void)invert_mask; }
void uart_set_mode(u32 idx, u32 mode) { (void)idx; (void)mode; }
u32  uart_get_IIR(u32 idx) { (void)idx; return 0; }

u32 uart_recv(u32 idx, u8 *buf, u32 len)
{
	(void)idx;
	if (!g_left)
		return 0;
	u32 n = *g_in++;
	g_left--;
	if (n > g_left)
		n = (u32)g_left;
	u32 take = n > len ? len : n;
	memcpy(buf, g_in, take);
	g_in += n;
	g_left -= n;
	return take;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc; (void)argv;
	/* APB_MISC (pinmux) block written by the driver via PINMUX_AUX(). */
	void *p = mmap((void *)(uintptr_t)APB_MISC_BASE, 0x10000, PROT_READ | PROT_WRITE,
		       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (p != (void *)(uintptr_t)APB_MISC_BASE)
		__builtin_trap();
	return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size < 1)
		return 0;

	/* Fresh driver + board state for every input. */
	memset(&jc_l, 0, sizeof(jc_l));
	memset(&jc_r, 0, sizeof(jc_r));
	memset(&jc_gamepad, 0, sizeof(jc_gamepad));
	jc_init_done = false;
	hk_host_reset();
	hk_fake_ms = 10000;
	hk_hw_type = (data[0] & 1) ? FUSE_NX_HW_TYPE_HOAG : FUSE_NX_HW_TYPE_ICOSA;
	hk_gpio_level = 0; /* low = Joy-Con attached on the rail detect pins */

	g_in = data + 1;
	g_left = size - 1;

	jc_init_hw();
	for (int i = 0; i < 256 && g_left; i++)
	{
		jc_gamepad_rpt_t *rpt = joycon_poll();
		if (!rpt)
			break;
		hk_fake_ms += 20;
	}
	jc_deinit();
	return 0;
}

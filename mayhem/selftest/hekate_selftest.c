/*
 * hekate_selftest: known-answer tests for the parsers the fuzz targets reach
 * (hekate ships no test suite). Built with normal flags by mayhem/build.sh and
 * run by mayhem/test.sh. Prints one "PASS <name>" / "FAIL <name>" line per
 * check and a final "SELFTEST passed=<n> failed=<m>" line.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include <input/joycon.c>
#include <utils/ini.h>
#include <libs/compr/lz4.h>
#include <libs/compr/blz.h>
#include "../../bootloader/hos/pkg2_ini_kippatch.h"
#include <utils/dirlist.h>
#include "hk_host.h"

static int passed, failed;
static void check(const char *name, int ok)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (ok)
		passed++;
	else
		failed++;
}

dirlist_t *dirlist(const char *directory, const char *pattern, u32 flags)
{
	(void)directory; (void)pattern; (void)flags;
	return NULL;
}

/* ---- fake UART for the Joy-Con driver: frames queued by the test ---- */
static const u8 *frames[16];
static u32 frame_len[16];
static int nframes, cur_frame;
void uart_init(u32 idx, u32 baud, u32 mode) { (void)idx; (void)baud; (void)mode; }
void uart_wait_xfer(u32 idx, u32 which) { (void)idx; (void)which; }
void uart_send(u32 idx, const u8 *buf, u32 len) { (void)idx; (void)buf; (void)len; }
void uart_invert(u32 idx, bool enable, u32 m) { (void)idx; (void)enable; (void)m; }
void uart_set_mode(u32 idx, u32 mode) { (void)idx; (void)mode; }
u32  uart_get_IIR(u32 idx) { (void)idx; return 0; }
u32 uart_recv(u32 idx, u8 *buf, u32 len)
{
	(void)idx;
	if (cur_frame >= nframes)
		return 0;
	u32 n = frame_len[cur_frame] < len ? frame_len[cur_frame] : len;
	memcpy(buf, frames[cur_frame], n);
	cur_frame++;
	return n;
}

/* Independent CRC-8 (poly 0x8D) for the Sio report header. */
static u8 crc8(const u8 *d, int n)
{
	u8 c = 0;
	for (int i = 0; i < n; i++)
	{
		c ^= d[i];
		for (int j = 0; j < 8; j++)
			c = (c & 0x80) ? (u8)((c << 1) ^ 0x8D) : (u8)(c << 1);
	}
	return c;
}

static void sio_frame(u8 *f, u8 subcmd, const u8 *payload, u16 plen)
{
	f[0] = 0x92; f[1] = subcmd; f[2] = plen & 0xFF; f[3] = plen >> 8;
	f[4] = 0; f[5] = 0; f[6] = 0;
	f[7] = crc8(f, 7);
	if (plen)
		memcpy(f + 8, payload, plen);
}

static void test_joycon_sio(void)
{
	static u8 empty[1], init_ack[8], ver_ack[8], status[8 + 12], short_status[8 + 8];
	static const u8 pad[12] = { 0x30, 0x01, 0x00, 0x34, 0x12, 0x05, 0x00, 0x08, 0x80, 0x21, 0x43, 0x65 };
	sio_frame(init_ack, 0x81, NULL, 0);
	sio_frame(ver_ack, 0x83, NULL, 0);
	sio_frame(status, 0xC1, pad, 12);
	u8 pad2[8] = { 0x30, 0x02, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00 };
	sio_frame(short_status, 0xC1, pad2, 8);

	memset(&jc_l, 0, sizeof(jc_l)); memset(&jc_r, 0, sizeof(jc_r));
	memset(&jc_gamepad, 0, sizeof(jc_gamepad)); jc_init_done = false;
	hk_host_reset(); hk_fake_ms = 10000; hk_gpio_level = 0;
	hk_hw_type = FUSE_NX_HW_TYPE_HOAG;

	nframes = 0; cur_frame = 0;
	frames[nframes] = empty;        frame_len[nframes++] = 0;  /* RX FIFO clear */
	frames[nframes] = init_ack;     frame_len[nframes++] = 8;
	frames[nframes] = ver_ack;      frame_len[nframes++] = 8;
	frames[nframes] = status;       frame_len[nframes++] = sizeof(status);

	jc_init_hw();
	jc_gamepad_rpt_t *r = joycon_poll();
	check("joycon_sio_connect", r && r->sio_mode && r->conn_l && jc_l.state == JC_STATE_INIT_DONE);
	check("joycon_sio_buttons", r && r->buttons == 0x051234);
	check("joycon_sio_sticks", r && r->lstick_x == 0x800 && r->lstick_y == 0x800 &&
	      r->rstick_x == 0x321 && r->rstick_y == 0x654);

	/* A status report with a short payload is discarded (packet size check). */
	frames[nframes] = short_status; frame_len[nframes++] = sizeof(short_status);
	hk_fake_ms += 20;
	r = joycon_poll();
	check("joycon_sio_short_report_ignored", r && r->buttons == 0x051234);

	/* Bad header CRC is ignored too. */
	static u8 bad[8 + 12];
	memcpy(bad, status, sizeof(bad)); bad[7] ^= 1; bad[8 + 3] = 0;
	frames[nframes] = bad; frame_len[nframes++] = sizeof(bad);
	hk_fake_ms += 20;
	r = joycon_poll();
	check("joycon_sio_bad_crc_ignored", r && r->buttons == 0x051234);
	jc_deinit();
}

static void test_ini(void)
{
	static const char ini[] =
		"[config]\r\nautoboot=0\r\ntimeout=3\r\n"
		"{-- Custom --}\n"
		"[Linux]\nl4t=1\nboot_prefixes=switchroot/\n"
		"[Payload]\npayload=bootloader/payloads/x.bin\nicon=a.bmp\n";
	link_t secs; list_init(&secs);
	hk_file_set((const u8 *)ini, sizeof(ini) - 1);
	int rc = ini_parse(&secs, "hekate_ipl.ini", false);
	check("ini_parse_ok", rc == 0);

	int nsec = 0, ok_cfg = 0, ok_l4t = 0, ok_pl = 0, ncap = 0;
	LIST_FOREACH_ENTRY(ini_sec_t, s, &secs, link)
	{
		nsec++;
		if (s->type == INI_CAPTION && !strcmp(s->name, "-- Custom --"))
			ncap++;
		if (!strcmp(s->name, "config"))
		{
			int k = 0;
			LIST_FOREACH_ENTRY(ini_kv_t, kv, &s->kvs, link)
			{
				if ((k == 0 && !strcmp(kv->key, "autoboot") && !strcmp(kv->val, "0")) ||
				    (k == 1 && !strcmp(kv->key, "timeout") && !strcmp(kv->val, "3")))
					ok_cfg++;
				k++;
			}
		}
		if (!strcmp(s->name, "Linux") && ini_check_special_section(s) == (char *)-1)
			ok_l4t = 1;
		if (!strcmp(s->name, "Payload"))
		{
			char *p = ini_check_special_section(s);
			ok_pl = p && !strcmp(p, "bootloader/payloads/x.bin");
		}
	}
	check("ini_sections", nsec == 4 && ncap == 1);
	check("ini_config_kvs", ok_cfg == 2);
	check("ini_special_l4t", ok_l4t);
	check("ini_special_payload", ok_pl);
	ini_free(&secs);
	hk_heap_reset();
}

static void test_kippatch(void)
{
	static const char pini[] =
		"# comment\n"
		"[FS:0123456789ABCDEF]\n"
		".nosigchk=0:0x1234:0x2:AABB,CCDD\n"
		".nocmac=2:0x10:0x1:01,02\n";
	link_t kips; list_init(&kips);
	hk_file_set((const u8 *)pini, sizeof(pini) - 1);
	int rc = ini_patch_parse(&kips, "patches.ini");
	int nk = 0, ok_hash = 0, np = 0, ok0 = 0, ok1 = 0;
	LIST_FOREACH_ENTRY(ini_kip_sec_t, k, &kips, link)
	{
		nk++;
		static const u8 h[8] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
		ok_hash = !strcmp(k->name, "FS") && !memcmp(k->hash, h, 8);
		LIST_FOREACH_ENTRY(ini_patchset_t, pt, &k->pts, link)
		{
			if (np == 0)
				ok0 = !strcmp(pt->name, "nosigchk") && pt->offset == 0x1234 && pt->length == 2 &&
				      pt->src_data[0] == 0xAA && pt->src_data[1] == 0xBB &&
				      pt->dst_data[0] == 0xCC && pt->dst_data[1] == 0xDD;
			if (np == 1)
				ok1 = !strcmp(pt->name, "nocmac") && pt->offset == ((2u << 29) | 0x10) &&
				      pt->length == 1 && pt->src_data[0] == 1 && pt->dst_data[0] == 2;
			np++;
		}
	}
	check("kippatch_parse_ok", rc == 0 && nk == 1 && np == 2);
	check("kippatch_hash", ok_hash);
	check("kippatch_patch0", ok0);
	check("kippatch_patch1", ok1);
	hk_heap_reset();
}

static void test_lz4(void)
{
	/* Hand-built block: token 0x50 = 5 literals, no match (last sequence). */
	static const char blk[] = { 0x50, 'h', 'e', 'l', 'l', 'o' };
	char out[64] = { 0 };
	int n = LZ4_decompress_safe(blk, out, sizeof(blk), sizeof(out));
	check("lz4_literals", n == 5 && !memcmp(out, "hello", 5));

	/* Literal "abcd" + match offset 4 len 4+4=8, then 5 trailing literals. */
	static const char blk2[] = { 0x44, 'a', 'b', 'c', 'd', 0x04, 0x00, 0x50, 'x', 'y', 'z', 'z', 'y' };
	n = LZ4_decompress_safe(blk2, out, sizeof(blk2), sizeof(out));
	check("lz4_match", n == 17 && !memcmp(out, "abcdabcdabcdxyzzy", 17));

	/* Output bound is enforced. */
	n = LZ4_decompress_safe(blk2, out, sizeof(blk2), 8);
	check("lz4_bound", n < 0);
}

static void test_blz(void)
{
	/*
	 * KIP-style section: "KIP1" stored uncompressed, then a BLZ region that
	 * decodes (backwards) to "ABC" x 16: three literals, then fifteen
	 * 3-byte back-references at distance 3. Footer: cmp_and_hdr_size = 48,
	 * header_size = 12 (the footer), addl_size = 0.
	 */
	u8 src[52];
	memcpy(src, "KIP1", 4);
	u8 *cmp = src + 4;
	int idx = 36;
#define PUT(x) (cmp[--idx] = (u8)(x))
#define REF()  do { PUT(0x00); PUT(0x00); } while (0) /* size 3, distance 3 */
	PUT(0x1F); PUT('C'); PUT('B'); PUT('A');
	for (int i = 0; i < 5; i++) REF();
	PUT(0xFF);
	for (int i = 0; i < 8; i++) REF();
	PUT(0xC0);
	for (int i = 0; i < 2; i++) REF();
#undef PUT
#undef REF
	u32 f[3] = { 48, 12, 0 };
	memcpy(src + 40, f, 12);

	blz_footer ft;
	const blz_footer *p = blz_get_footer(src, sizeof(src), &ft);
	check("blz_footer", idx == 0 && p == (const blz_footer *)(src + 40) &&
	      ft.cmp_and_hdr_size == 48 && ft.header_size == 12 && ft.addl_size == 0);

	u8 dst[52], want[52];
	memcpy(want, "KIP1", 4);
	for (int i = 0; i < 48; i++)
		want[4 + i] = "ABC"[i % 3];
	int ok = blz_uncompress_srcdest(src, sizeof(src), dst, sizeof(dst));
	check("blz_decompress", ok == 1 && !memcmp(dst, want, sizeof(want)));
}

int main(void)
{
	void *m = mmap((void *)(uintptr_t)APB_MISC_BASE, 0x10000, PROT_READ | PROT_WRITE,
		       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (m != (void *)(uintptr_t)APB_MISC_BASE)
	{
		printf("FAIL mmap_apb_misc\n");
		return 1;
	}
	test_joycon_sio();
	test_ini();
	test_kippatch();
	test_lz4();
	test_blz();
	printf("SELFTEST passed=%d failed=%d\n", passed, failed);
	return failed ? 1 : 0;
}

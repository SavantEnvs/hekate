/*
 * fuzz_blz: the backwards-LZ (BLZ) decompressor (bdk/libs/compr/blz.c) that
 * hekate uses to unpack compressed KIP1 sections read from the SD card / eMMC
 * package2 (pkg2.c: blz_uncompress_srcdest). The input is the compressed
 * section including its trailing BLZ footer, as stored in a KIP.
 *
 * Input layout: [dst_size:2 LE][compressed section...]. pkg2.c sizes the
 * destination from the KIP header's decompressed size, which is just as
 * untrusted, so the harness lets the fuzzer choose it (bounded to 64 KiB).
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <libs/compr/blz.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size < 2)
		return 0;
	uint32_t dst_size = (uint32_t)data[0] | ((uint32_t)data[1] << 8);
	data += 2;
	size -= 2;

	/* KIP sections sit in their own (aligned) buffer, as in pkg2.c. */
	uint8_t *src = malloc(size ? size : 1);
	memcpy(src, data, size);
	uint8_t *dst = malloc(dst_size ? dst_size : 1);
	blz_uncompress_srcdest(src, (u32)size, dst, dst_size);
	free(dst);
	free(src);
	return 0;
}

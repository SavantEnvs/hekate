/*
 * fuzz_kippatch: the KIP patch-set parser (bootloader/hos/pkg2_ini_kippatch.c,
 * ini_patch_parse), which reads bootloader/patches.ini from the SD card:
 * "[KIP:hash]" sections and ".name=section:offset:len:src,dst" hex patches.
 * The fuzz input is served as patches.ini through a fake FatFs; the parsed
 * patch sets are walked like pkg2_patch_kips() does before applying them.
 */
#include <stdint.h>
#include <stddef.h>
#include <bdk.h>
#include "../../bootloader/hos/pkg2_ini_kippatch.h"
#include "hk_host.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	link_t kips;
	list_init(&kips);
	hk_file_set(data, (u32)size);

	if (!ini_patch_parse(&kips, "bootloader/patches.ini"))
	{
		volatile u32 n = 0;
		LIST_FOREACH_ENTRY(ini_kip_sec_t, ksec, &kips, link)
		{
			n += ksec->hash[0];
			LIST_FOREACH_ENTRY(ini_patchset_t, pt, &ksec->pts, link)
			{
				if (pt->length && pt->src_data && pt->dst_data)
					n += pt->src_data[0] ^ pt->dst_data[pt->length - 1];
			}
		}
	}
	hk_heap_reset();
	return 0;
}

/*
 * fuzz_ini: hekate's ini config parser (bdk/utils/ini.c), the reader of
 * bootloader/hekate_ipl.ini and the ini/ directory on the SD card (shared by
 * the bootloader and Nyx). The fuzz input is served as the ini file through a
 * fake FatFs; the harness then walks the parsed sections the way the boot
 * menu does (ini_check_special_section) and frees them with ini_free().
 */
#include <stdint.h>
#include <stddef.h>
#include <utils/ini.h>
#include <utils/list.h>
#include "hk_host.h"

/* ini_parse(is_dir=false) never lists a directory. */
#include <utils/dirlist.h>
dirlist_t *dirlist(const char *directory, const char *pattern, u32 flags)
{
	(void)directory; (void)pattern; (void)flags;
	return NULL;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	link_t sections;
	list_init(&sections);
	hk_file_set(data, (u32)size);

	if (!ini_parse(&sections, "bootloader/hekate_ipl.ini", false))
	{
		volatile u32 n = 0;
		LIST_FOREACH_ENTRY(ini_sec_t, sec, &sections, link)
		{
			if (ini_check_special_section(sec))
				n++;
			LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
				n += kv->key[0] + kv->val[0];
		}
		ini_free(&sections);
	}
	hk_heap_reset();
	return 0;
}

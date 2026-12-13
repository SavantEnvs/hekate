/*
 * fuzz_fatfs: hekate's FatFs (bdk/libs/fatfs/ff.c, ChaN FatFs R0.13 with
 * hekate's changes: FAT12/16/32 + exFAT, MBR and the "simple GPT" partition
 * lookup), which reads every file hekate loads from the SD card. The fuzz
 * input is the card image: a RAM disk serves its sectors through the
 * diskio.h interface (sectors past the end of the input read as zeros, writes
 * go to a private copy), configured with the bootloader's ffconf.h.
 *
 * The harness does what hekate does on boot: f_mount, then list and read
 * files (root and one level of subdirectories), stat them, and query free
 * space.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <libs/fatfs/ff.h>
#include <libs/fatfs/diskio.h>
#include "hk_host.h"

#define SECTOR 512
#define DISK_SECTORS 0x400000u /* reported card size: 2 GiB */

static u8 *disk;
static size_t disk_len;

DSTATUS disk_status(BYTE pdrv) { (void)pdrv; return 0; }
DSTATUS disk_initialize(BYTE pdrv) { (void)pdrv; return 0; }

DRESULT disk_read(BYTE pdrv, BYTE *buff, DWORD sector, UINT count)
{
	(void)pdrv;
	for (UINT i = 0; i < count; i++, sector++, buff += SECTOR)
	{
		size_t off = (size_t)sector * SECTOR;
		if (off >= disk_len)
			memset(buff, 0, SECTOR);
		else
		{
			size_t n = disk_len - off < SECTOR ? disk_len - off : SECTOR;
			memcpy(buff, disk + off, n);
			memset(buff + n, 0, SECTOR - n);
		}
	}
	return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, DWORD sector, UINT count)
{
	(void)pdrv;
	for (UINT i = 0; i < count; i++, sector++, buff += SECTOR)
	{
		size_t off = (size_t)sector * SECTOR;
		if (off < disk_len)
			memcpy(disk + off, buff, disk_len - off < SECTOR ? disk_len - off : SECTOR);
	}
	return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
	(void)pdrv;
	switch (cmd)
	{
	case GET_SECTOR_COUNT: *(DWORD *)buff = DISK_SECTORS; break;
	case GET_SECTOR_SIZE:  *(WORD *)buff = SECTOR; break;
	case GET_BLOCK_SIZE:   *(DWORD *)buff = 1; break;
	default: break;
	}
	return RES_OK;
}

DRESULT disk_set_info(BYTE pdrv, BYTE cmd, void *buff) { (void)pdrv; (void)cmd; (void)buff; return RES_OK; }

static void read_file(const char *path)
{
	static u8 buf[4096];
	FIL fp;
	FILINFO fno;
	f_stat(path, &fno);
	if (f_open(&fp, path, FA_READ) != FR_OK)
		return;
	UINT br;
	for (int i = 0; i < 8; i++)
		if (f_read(&fp, buf, sizeof(buf), &br) != FR_OK || br < sizeof(buf))
			break;
	f_lseek(&fp, 0);
	f_gets((TCHAR *)buf, 256, &fp);
	f_close(&fp);
}

static void list_dir(const char *dir, int depth)
{
	DIR dp;
	FILINFO fno;
	char path[300];
	if (f_opendir(&dp, dir) != FR_OK)
		return;
	for (int n = 0; n < 32; n++)
	{
		if (f_readdir(&dp, &fno) != FR_OK || !fno.fname[0])
			break;
		size_t dl = strlen(dir), fl = strlen(fno.fname);
		if (dl + 1 + fl + 1 > sizeof(path))
			continue;
		memcpy(path, dir, dl);
		path[dl] = '/';
		memcpy(path + dl + 1, fno.fname, fl + 1);
		if (fno.fattrib & AM_DIR)
		{
			if (depth < 1)
				list_dir(path, depth + 1);
		}
		else
			read_file(path);
	}
	f_closedir(&dp);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	/* FatFs keeps a pointer to the mounted FATFS; keep it static and
	 * unregister it after every input (mounted or not). */
	static FATFS fs;
	disk = malloc(size ? size : 1);
	memcpy(disk, data, size);
	disk_len = size;

	if (f_mount(&fs, "", 1) == FR_OK)
	{
		DWORD nclst;
		FATFS *pfs;
		list_dir("", 0);
		read_file("bootloader/hekate_ipl.ini");
		f_getfree("", &nclst, &pfs);
	}
	f_mount(NULL, "", 0);
	free(disk);
	hk_heap_reset();
	return 0;
}

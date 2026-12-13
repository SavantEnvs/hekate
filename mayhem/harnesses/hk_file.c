/*
 * Fake FatFs file API (mayhem harness build only): every f_open() opens the
 * fuzz input as a read-only file, so the SD-card config parsers read it
 * exactly as they read hekate_ipl.ini / patches.ini from the card. f_gets()
 * follows FatFs with FF_USE_STRFUNC == 2 (hekate's ffconf.h): '\r' is dropped.
 */
#include <string.h>
#include <utils/types.h>
#include <libs/fatfs/ff.h>
#include "hk_host.h"

static const u8 *hk_fdata;
static u32 hk_fsize;

void hk_file_set(const u8 *data, u32 size)
{
	hk_fdata = data;
	hk_fsize = size;
}

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode)
{
	(void)path;
	if (mode & (FA_WRITE | FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_APPEND))
		return FR_DENIED;
	memset(fp, 0, sizeof(*fp));
	fp->obj.objsize = hk_fsize;
	fp->fptr = 0;
	return FR_OK;
}

FRESULT f_close(FIL *fp)
{
	(void)fp;
	return FR_OK;
}

FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br)
{
	FSIZE_t left = fp->obj.objsize - fp->fptr;
	UINT n = btr > left ? (UINT)left : btr;
	memcpy(buff, hk_fdata + fp->fptr, n);
	fp->fptr += n;
	if (br)
		*br = n;
	return FR_OK;
}

FRESULT f_lseek(FIL *fp, FSIZE_t ofs)
{
	fp->fptr = ofs > fp->obj.objsize ? fp->obj.objsize : ofs;
	return FR_OK;
}

TCHAR *f_gets(TCHAR *buff, int len, FIL *fp)
{
	int nc = 0;
	TCHAR *p = buff;
	while (nc < len - 1 && fp->fptr < fp->obj.objsize)
	{
		TCHAR c = (TCHAR)hk_fdata[fp->fptr++];
		if (c == '\r')
			continue;
		*p++ = c;
		nc++;
		if (c == '\n')
			break;
	}
	*p = 0;
	return nc ? buff : NULL;
}

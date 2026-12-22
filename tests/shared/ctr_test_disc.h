#ifndef CTR_TEST_DISC_H
#define CTR_TEST_DISC_H

#include "ctr_test_scratch.h"
#include <ctr_types.h>

static void TestDisc_WriteLE32(u8 *dst, u32 value)
{
	dst[0] = (u8)value;
	dst[1] = (u8)(value >> 8);
	dst[2] = (u8)(value >> 16);
	dst[3] = (u8)(value >> 24);
}

static void TestDisc_Sector(FILE *file, u32 lba, const u8 *data)
{
	u8 raw[2352] = {0};
	memset(&raw[1], 0xff, 10);
	raw[15] = 2;
	memcpy(&raw[24], data, 2048);
	if (fseek(file, (long)(lba * sizeof(raw)), SEEK_SET) != 0 || fwrite(raw, 1, sizeof(raw), file) != sizeof(raw))
	{
		CtrTest_Bail("could not write test image");
	}
}

static void TestDisc_Create(const char *dir, const char *name, u32 fileLba, u8 marker, const char *boot)
{
	char path[1024];
	u8 data[2048] = {0};
	snprintf(path, sizeof(path), "%s%s", dir, name);
	FILE *file = fopen(path, "wb");
	if (file == NULL)
	{
		CtrTest_Bail("could not create test image");
	}
	data[0] = 1;
	memcpy(&data[1], "CD001", 5);
	data[6] = 1;
	data[156] = 34;
	TestDisc_WriteLE32(&data[158], 17);
	TestDisc_WriteLE32(&data[166], 2048);
	data[181] = 2;
	data[188] = 1;
	TestDisc_Sector(file, 16, data);
	memset(data, 0, sizeof(data));
	data[0] = 43;
	TestDisc_WriteLE32(&data[2], fileLba);
	TestDisc_WriteLE32(&data[10], 2048);
	data[32] = 10;
	memcpy(&data[33], "FILE.BIN;1", 10);
	enum { SYSTEM_LBA = 20 };
	if (boot)
	{
		u8 *record = data + data[0];
		const char name[] = "SYSTEM.CNF;1";
		record[0] = 33 + sizeof(name);
		TestDisc_WriteLE32(record + 2, SYSTEM_LBA);
		TestDisc_WriteLE32(record + 10, (u32)strlen(boot));
		record[32] = sizeof(name) - 1;
		memcpy(record + 33, name, sizeof(name) - 1);
	}
	TestDisc_Sector(file, 17, data);
	if (boot)
	{
		memset(data, 0, sizeof(data));
		memcpy(data, boot, strlen(boot));
		TestDisc_Sector(file, SYSTEM_LBA, data);
	}
	memset(data, marker, sizeof(data));
	TestDisc_Sector(file, fileLba, data);
	fclose(file);
}

#endif

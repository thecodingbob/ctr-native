#include "shared/ctr_test_scratch.h"
#include <platform/native_disc_image.c>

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

// A range longer than one host read block, with a different byte in every sector.
static void TestDisc_RawRange(const char *dir)
{
	enum { FIRST = 3, COUNT = 150, TOTAL = FIRST + COUNT, USER_BYTES = 2336, FILE_LBA = 18 };
	static u8 sectors[COUNT * USER_BYTES];
	char path[1024];
	snprintf(path, sizeof(path), "%sbase test.bin", dir);
	FILE *file = fopen(path, "r+b");
	if (file == NULL)
	{
		CtrTest_Bail("could not extend test image");
	}
	for (int i = 0; i < TOTAL; i++)
	{
		u8 data[2048];
		memset(data, i, sizeof(data));
		TestDisc_Sector(file, FILE_LBA + i, data);
	}
	fclose(file);

	CTR_TEST_CHECK(NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, path), "extended image initializes");
	struct NativeDiscImageFile range = {.lba = FILE_LBA, .size = TOTAL * 2048};
	CTR_TEST_CHECK(NativeDiscImage_ReadRawSectorsOn(NATIVE_DISC_IMAGE_BASE, &range, FIRST, COUNT, sectors), "a long raw range is read");
	bool ordered = true;
	for (int i = 0; i < COUNT; i++)
	{
		// The user data follows the eight subheader bytes of a raw read.
		ordered = ordered && sectors[i * USER_BYTES + 8] == (u8)(FIRST + i) && sectors[i * USER_BYTES + 8 + 2047] == (u8)(FIRST + i);
	}
	CTR_TEST_CHECK(ordered, "every sector of the range lands at its own offset");
	u8 single[USER_BYTES];
	CTR_TEST_CHECK(NativeDiscImage_ReadRawSectors(&range, TOTAL - 1, 1, single) &&
	               memcmp(single, &sectors[(COUNT - 1) * USER_BYTES], USER_BYTES) == 0,
	               "a single STR sector matches the complete block payload including its subheader");
	CTR_TEST_CHECK(!NativeDiscImage_ReadRawSectors(&range, TOTAL, 1, single), "a single sector past the end is rejected");
	CTR_TEST_CHECK(!NativeDiscImage_ReadRawSectorsOn(NATIVE_DISC_IMAGE_BASE, &range, FIRST, TOTAL, sectors), "a range past the file is rejected");
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, NULL);
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_EUROPE, NULL);
}

int main(void)
{
	char dir[768];
	char path[1024];
	struct NativeDiscImageFile base = {0}, europe = {0};
	u8 data[2048];
	CtrTestScratch_Open(dir, sizeof(dir), "test-disc-images", NULL);
	TestDisc_Create(dir, "base test.bin", 18, 'U', "BOOT = cdrom:\\SCUS_944.26;1\r\nTCB = 4");
	TestDisc_Create(dir, "eu.BIN", 19, 'E', "TCB=4\nboot=CDROM:/SCES_021.05;1\n");
	CTR_TEST_SECTION("independent disc sources");
	snprintf(path, sizeof(path), "%sbase test.bin", dir);
	char boot[32];
	CTR_TEST_CHECK(NativeDiscImage_ReadBoot(path, boot, sizeof(boot)) && strcmp(boot, "SCUS_944.26") == 0, "read the boot executable without the ISO version");
	CTR_TEST_CHECK(!NativeDiscImage_ReadBoot(path, boot, 4), "never truncate the executable name");
	CTR_TEST_CHECK(NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, path), "base image initializes");
	u32 generation = NativeDiscImage_Generation();
	snprintf(path, sizeof(path), "%seu.BIN", dir);
	CTR_TEST_CHECK(NativeDiscImage_ReadBoot(path, boot, sizeof(boot)) && strcmp(boot, "SCES_021.05") == 0, "probe a second disc with a different BOOT layout");
	CTR_TEST_CHECK(!NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, dir), "a directory cannot replace a mounted disc");
	CTR_TEST_CHECK(NativeDiscImage_Generation() == generation, "probing and failed replacement leave language caches intact");
	CTR_TEST_CHECK(NativeDiscImage_Mount(NATIVE_DISC_IMAGE_EUROPE, path), "PAL mounts by path");
	CTR_TEST_CHECK(NativeDiscImage_Generation() != generation, "mounting a new disc invalidates language caches");
	CTR_TEST_CHECK(NativeDiscImage_FindFile("FILE.BIN", &base), "legacy lookup uses the base image");
	CTR_TEST_CHECK(NativeDiscImage_FindFileOn(NATIVE_DISC_IMAGE_EUROPE, "FILE.BIN", &europe), "European image has its own directory");
	CTR_TEST_CHECK(base.lba == 18 && europe.lba == 19, "each image resolves its own file location");
	CTR_TEST_CHECK(NativeDiscImage_ReadDataSectorsOn(NATIVE_DISC_IMAGE_EUROPE, &europe, 0, 1, data) && data[0] == 'E', "European reads use European sectors");
	CTR_TEST_CHECK(NativeDiscImage_ReadDataSectors(&base, 0, 1, data) && data[0] == 'U', "base reads remain independent after European reads");
	CTR_TEST_CHECK(!NativeDiscImage_FindFileOn(NATIVE_DISC_IMAGE_COUNT, "FILE.BIN", &base), "invalid image IDs are rejected");
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, NULL);
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_EUROPE, NULL);
	snprintf(path, sizeof(path), "%seu.BIN", dir);
	TestDisc_Create(dir, "eu.BIN", 19, 'E', NULL);
	CTR_TEST_CHECK(!NativeDiscImage_ReadBoot(path, boot, sizeof(boot)), "missing SYSTEM.CNF is rejected");
	TestDisc_Create(dir, "eu.BIN", 19, 'E', "BOOT = cdrom:;1");
	CTR_TEST_CHECK(!NativeDiscImage_ReadBoot(path, boot, sizeof(boot)), "empty executable is rejected");
	remove(path);
	snprintf(path, sizeof(path), "%sbase test.bin", dir);
	CTR_TEST_CHECK(NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, path), "base image initializes without the optional European image");
	CTR_TEST_CHECK(!NativeDiscImage_FindFileOn(NATIVE_DISC_IMAGE_EUROPE, "FILE.BIN", &europe), "missing European image is unavailable");
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_BASE, NULL);
	NativeDiscImage_Mount(NATIVE_DISC_IMAGE_EUROPE, NULL);
	TestDisc_RawRange(dir);
	CtrTestScratch_Remove("test-disc-images", "base test.bin");
	return CtrTest_Summary();
}

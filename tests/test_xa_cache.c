#include <shared/ctr_test_scratch.h>
#include <platform/custom-characters/native_character_voice.c>
#include <platform/native_audio.c>
#include <platform/native_task.c>

NativeConfig g_config;
static int s_reads, s_rawReads;
static char s_path[1024];

static unsigned s_libraryGeneration;
unsigned NativeCharacterLibrary_Generation(void) { return s_libraryGeneration; }

static u32 s_discGeneration = 1;
static bool s_palMounted;
struct NativeDiscImage { enum NativeDiscImageId id; };
static struct NativeDiscImage s_base = {NATIVE_DISC_IMAGE_BASE};
static struct NativeDiscImage s_pal = {NATIVE_DISC_IMAGE_EUROPE};
static struct NativeDiscImage s_reader = {NATIVE_DISC_IMAGE_EUROPE};
static int s_readerOpens, s_readerCloses;
static SDL_Semaphore *s_releaseReader;

struct NativeDiscImage *NativeDiscImage_Get(enum NativeDiscImageId id)
{
	return id == NATIVE_DISC_IMAGE_BASE ? &s_base : &s_pal;
}

const char *NativeDiscImage_Path(enum NativeDiscImageId id)
{
	return id == NATIVE_DISC_IMAGE_EUROPE && s_palMounted ? "optional.bin" : NULL;
}

struct NativeDiscImage *NativeDiscImage_OpenReader(const char *path)
{
	if (s_releaseReader && !SDL_WaitSemaphoreTimeout(s_releaseReader, 5000)) { return NULL; }
	s_readerOpens++;
	return strcmp(path, "optional.bin") == 0 ? &s_reader : NULL;
}

void NativeDiscImage_CloseReader(struct NativeDiscImage *reader)
{
	if (reader == &s_reader) { s_readerCloses++; }
}

u32 NativeDiscImage_Generation(void) { return s_discGeneration; }

int NativeDiscImage_ReadDataSectorsOn(enum NativeDiscImageId id, const struct NativeDiscImageFile *file, u32 start, u32 count, void *dst)
{
	(void)id; (void)file; (void)start; (void)count; (void)dst;
	return 0;
}

#include <platform/text/native_language_disc.c>

// One interleaved file per category. Both game clips start at sector zero,
// but each has a different channel and XNF scan limit.
static int ReadTable(u8 **bytes, int *size)
{
	enum { EXTRA_COUNT = XA_WRONG_WAY_EVIL + 1, GAME_COUNT = 17, HEADER = 68 };
	s_reads++;
	*size = HEADER + 4 * (EXTRA_COUNT + GAME_COUNT);
	u8 *x = *bytes = calloc(1, *size);
	if (x == NULL) { CtrTest_Bail("fixture allocation failed"); }
	memcpy(x, "XINF", 4);
	x[4] = 102;
	x[8] = 3;
	x[16] = EXTRA_COUNT + GAME_COUNT;
	x[48] = EXTRA_COUNT;
	x[52] = GAME_COUNT;
	x[64] = EXTRA_COUNT;
	x[HEADER + 4 * XA_WRONG_WAY_GOOD + 2] = 1;
	x[HEADER + 4 * XA_WRONG_WAY_EVIL + 2] = 3;
	u8 *game = x + HEADER + 4 * EXTRA_COUNT;
	game[2] = 3;
	game[16 * 4] = 1;
	game[16 * 4 + 2] = 2;
	return 1;
}

void NativeAssets_FreeBytes(struct NativeAssetsByteBuffer *bytes) { free(bytes->data); }

int NativeAssets_ReadBytes(const char *path, int mode, struct NativeAssetsByteBuffer *out)
{
	(void)mode;
	return strcmp(path, "XA/ENG.XNF") == 0 && ReadTable(&out->data, &out->size);
}

int NativeDiscImage_ReadFileBytesOn(enum NativeDiscImageId id, const char *path, int raw, u8 **bytes, int *size)
{
	(void)raw;
	return s_palMounted && id == NATIVE_DISC_IMAGE_EUROPE && strcmp(path, "XA/ITL.XNF") == 0 && ReadTable(bytes, size);
}

int NativeDiscImage_ReadFileBytesFrom(struct NativeDiscImage *reader, const char *path, int raw, u8 **bytes, int *size)
{
	(void)raw;
	return reader == &s_reader && !strcmp(path, "XA/ITL.XNF") && ReadTable(bytes, size);
}

int NativeAssets_ResolvePath(const char *path, char *out, size_t size)
{
	(void)path; (void)out; (void)size;
	s_reads++;
	return 0;
}

int NativeDiscImage_FindFileOn(enum NativeDiscImageId id, const char *path, struct NativeDiscImageFile *out)
{
	(void)id; (void)path;
	s_reads++;
	*out = (struct NativeDiscImageFile){.size = 3 * XA_FORM2_SECTOR_SIZE};
	return 1;
}

int NativeDiscImage_FindFileFrom(struct NativeDiscImage *reader, const char *path, struct NativeDiscImageFile *out)
{
	return NativeDiscImage_FindFileOn(reader->id, path, out);
}

int NativeDiscImage_ReadRawSectorsFrom(struct NativeDiscImage *reader, const struct NativeDiscImageFile *file, u32 start, u32 count, void *dst)
{
	(void)file;
	s_rawReads++;
	s_reads++;
	for (u32 i = 0; i < count; i++)
	{
		u8 *sector = (u8 *)dst + i * XA_FORM2_SECTOR_SIZE;
		memset(sector, 0, XA_FORM2_SECTOR_SIZE);
		sector[0] = 1;
		sector[1] = (u8)((start + i) % 2);
		sector[2] = 4;
		sector[3] = reader == &s_pal ? 4 : 0;
	}
	return 1;
}

static const char *Override(int category, int track)
{
	return category == NATIVE_XA_GAME && track == 0 ? s_path : NULL;
}

static void TestVoiceRefresh(void)
{
	CTR_TEST_SECTION("live retail voice cache refresh");
	u8 *playing = s_audio.xaStream.sectors;
	s_releaseReader = SDL_CreateSemaphore(0);
	if (!s_releaseReader) { CtrTest_Bail("cannot gate XA worker"); }
	NativeAudio_StepVBlank();
	NativeAudio_StepVBlank();
	CTR_TEST_CHECK(NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0) == 3,
	               "duration remains available on demand while the reader is waiting");
	int raw = s_rawReads;
	SDL_SignalSemaphore(s_releaseReader);
	Uint64 start = SDL_GetTicks();
	while (s_voicePreload && SDL_GetTicks() - start < 5000)
	{
		SDL_Delay(1);
		NativeAudio_StepVBlank();
	}
	if (s_voicePreload) { CtrTest_Bail("XA worker did not publish on VBlank"); }
	SDL_DestroySemaphore(s_releaseReader);
	s_releaseReader = NULL;
	CTR_TEST_CHECK(s_readerOpens == 1 && s_readerCloses == 1 && s_rawReads == raw + 2,
	               "replacement rebuilds only the two localized sources with a private reader");
	CTR_TEST_CHECK(s_audio.xaStream.sectors == playing && s_audio.xa.sampleRate == XA_SAMPLE_RATE_18900,
	               "refresh keeps the playing stream and its original rate");
	int before = s_reads;
	NativeAudio_UpdateVoiceCache();
	CTR_TEST_CHECK(NativeAudio_PlayLocalizedXATrack(NATIVE_XA_GAME, 0, 100, 100) &&
	               s_audio.xa.sampleRate == XA_SAMPLE_RATE_37800, "next voice comes from the new bank");
	CTR_TEST_CHECK(NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0) == 3 &&
	               NativeAudio_PlayLocalizedXATrack(NATIVE_XA_GAME, 0, 100, 100) &&
	               NativeAudio_GetXATrackLength(NATIVE_XA_EXTRA, XA_WRONG_WAY_GOOD) == 1 && s_reads == before,
	               "repeated playback, lengths and warnings need no more I/O");
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 16, 100, 100) && s_reads == before,
	               "English fallback remains cached");

	s_discGeneration++;
	NativeAudio_UpdateVoiceCache();
	s_discGeneration++;
	s_palMounted = false;
	NativeAudio_FinishVoicePreload();
	NativeAudio_UpdateVoiceCache();
	CTR_TEST_CHECK(!NativeAudio_PlayLocalizedXATrack(NATIVE_XA_GAME, 0, 100, 100) && s_readerOpens == 2 &&
	               s_readerCloses == 2, "removal discards an unfinished replacement without opening another reader");

	s_palMounted = true;
	s_discGeneration++;
	NativeAudio_UpdateVoiceCache();
	NativeAudio_FinishVoicePreload();
	before = s_reads;
	CTR_TEST_CHECK(NativeAudio_PlayLocalizedXATrack(NATIVE_XA_GAME, 0, 100, 100) && s_reads == before,
	               "mount after an empty slot restores cached playback");
}

static int musicTicks;

static void CountMusicTick(void)
{
	musicTicks++;
}

static void TestMusicClock(void)
{
	CTR_TEST_SECTION("music clock");
	CTR_TEST_CHECK(NativeAudio_SyncMusic(CountMusicTick), "without a device HOWL follows VBlank");
	const SDL_AudioSpec spec = {SDL_AUDIO_S16, NATIVE_AUDIO_CHANNELS, NATIVE_AUDIO_SAMPLE_RATE};
	// An unbound stream lets the test supply exact callback requests.
	s_audio.output.stream = SDL_CreateAudioStream(&spec, &spec);
	if (!s_audio.output.stream)
	{
		CtrTest_Bail("create test stream");
	}
	CTR_TEST_CHECK(!NativeAudio_SyncMusic(CountMusicTick), "only SDL drives live music");
	const int bytes = NATIVE_AUDIO_CHANNELS * sizeof(s16);
	NativeAudio_StreamCallback(NULL, s_audio.output.stream, NATIVE_AUDIO_SAMPLE_RATE * bytes, 0);
	CTR_TEST_CHECK_EQ(musicTicks, 60, "the first sample and 59 NTSC boundaries advance the song");
	CTR_TEST_CHECK(!NativeAudio_SyncMusic(CountMusicTick), "VBlank cannot double-tick live music");
	NativeAudio_StreamCallback(NULL, s_audio.output.stream, NATIVE_AUDIO_VBLANK_FRAMES * bytes, 0);
	CTR_TEST_CHECK_EQ(musicTicks, 61, "the next callback preserves fractional carry");
	NativeAudio_SyncMusic(NULL);
	NativeAudio_StreamCallback(NULL, s_audio.output.stream, NATIVE_AUDIO_SAMPLE_RATE * bytes, 0);
	CTR_TEST_CHECK_EQ(musicTicks, 61, "unregistering stops all ticks before song storage is reused");
	NativeAudio_SetDeterministicRenderMode(1);
	CTR_TEST_CHECK(NativeAudio_SyncMusic(CountMusicTick) && NativeAudio_SyncMusic(CountMusicTick),
	               "replay advances exactly once per VBlank without device requests");
	NativeAudio_SetDeterministicRenderMode(0);
	SDL_DestroyAudioStream(s_audio.output.stream);
	s_audio.output.stream = NULL;
}

static int TestXaPeak(int frames)
{
	int peak = 0;
	for (int i = 0; i < frames; i++)
	{
		int left = 0, right = 0;
		NativeMusicXa_Mix(&left, &right, NATIVE_AUDIO_SPU_FADE_FRAMES);
		peak = SDL_max(peak, SDL_max(SDL_abs(left), SDL_abs(right)));
	}
	return peak;
}

static const u8 *testTracks[2];
static size_t testSizes[2];

static bool TestTrackResolver(const char *identity, unsigned char *streams[2], size_t sizes[2])
{
	if (strcmp(identity, "fixture")) { return false; }
	for (int i = 0; i < 2; i++)
	{
		sizes[i] = testSizes[i];
		if (!sizes[i]) { return false; }
		streams[i] = malloc(sizes[i]);
		if (!streams[i]) { return false; }
		memcpy(streams[i], testTracks[i], sizes[i]);
	}
	return true;
}

static void TestTrackXa(const char *path, const char *last)
{
	CTR_TEST_SECTION("independent stereo track music");
	unsigned char silent[TRACK_XA_SECTOR] = {1, 0, 0x64, 1, 1, 0, 0x64, 1};
	size_t size = sizeof(silent), finalSize = sizeof(silent);
	unsigned char *bytes = path ? SDL_LoadFile(path, &size) : silent;
	unsigned char *final = last ? SDL_LoadFile(last, &finalSize) : silent;
	if (!bytes || !size || !final || !finalSize) { CtrTest_Bail("missing stereo track fixture"); }
	NativeMusicXa_SetResolver(TestTrackResolver);
	testTracks[0] = bytes;
	testTracks[1] = final;
	testSizes[0] = size;
	testSizes[1] = finalSize - 1;
	CTR_TEST_CHECK(!NativeMusicXa_Load("fixture", 255), "truncated final lap is rejected");
	testSizes[1] = 0;
	CTR_TEST_CHECK(!NativeMusicXa_Load("fixture", 255), "both XA streams are required");
	testSizes[1] = finalSize;
	if (!NativeMusicXa_Load("fixture", 255)) { CtrTest_Bail("invalid stereo track fixture"); }
	int trim = s_musicXa.trim;
	CTR_TEST_CHECK(trim > 0 && trim <= MUSIC_XA_UNITY && (path || trim == MUSIC_XA_UNITY),
	               "track gain never boosts quiet recordings");
	s_audio.masterVolumeLeft = s_audio.masterVolumeRight = 0x3fff;
	NativeMusicXa_Control(MUSIC_XA_START, 0);
	for (int fast = 0; fast < 2; fast++)
	{
		NativeMusicXa_Control(MUSIC_XA_TEMPO, fast * 20);
		int peak = TestXaPeak(NATIVE_AUDIO_SAMPLE_RATE * 3);
		CTR_TEST_CHECK(s_musicXa.active && s_musicXa.fast == fast && s_musicXa.sector, "lap stream advances and loops");
		if (path)
		{
			printf("fast=%d sectors=%u peak=%d trim=%d/%d\n", fast, (unsigned)s_musicCount[fast], peak, trim, MUSIC_XA_UNITY);
			CTR_TEST_CHECK(peak > 0, "supplied track has audible samples");
		}
		NativeMusicXa_Control(MUSIC_XA_PAUSE, 0);
		u32 phase = s_musicXa.phase;
		CTR_TEST_CHECK(!TestXaPeak(128) && s_musicXa.phase == phase, "pause holds the stream");
		NativeMusicXa_Control(MUSIC_XA_RESUME, 0);
		NativeMusicXa_Control(MUSIC_XA_MASTER, 0);
		CTR_TEST_CHECK(!TestXaPeak(128) && s_musicXa.phase != phase, "muted music keeps its position advancing");
		NativeMusicXa_Control(MUSIC_XA_MASTER, 255);
		CTR_TEST_CHECK(s_musicXa.trim == trim, "the same gain applies across laps and volume changes");
	}
	struct NativeAudioSnapshot *save = SDL_malloc(sizeof(*save));
	if (!save || !NativeAudio_CaptureState(save, sizeof(*save))) { CtrTest_Bail("XA state capture"); }
	NativeMusicXa_Control(MUSIC_XA_TEMPO, 0);
	CTR_TEST_CHECK(NativeAudio_RestoreState(save, sizeof(*save)) && s_musicXa.fast && s_musicXa.phase == save->music.phase,
	               "restore lap and exact XA playback position");
	NativeMusicXa_Load(NULL, 0);
	CTR_TEST_CHECK(NativeAudio_RestoreState(save, sizeof(*save)) && s_musicXa.fast && s_musicStream[1],
	               "restore reopens the saved music after unload");
	save->music.sector = UINT32_MAX;
	CTR_TEST_CHECK(!NativeAudio_RestoreState(save, sizeof(*save)), "invalid XA sector rejected");
	save->version = 5;
	save->size = NativeAudio_V5StateSize();
	CTR_TEST_CHECK(NativeAudio_RestoreState(save, save->size) && !s_musicStream[0], "legacy checkpoint detaches music");
	if (!NativeMusicXa_Load("fixture", 255)) { CtrTest_Bail("XA reload"); }
	NativeMusicXa_Control(MUSIC_XA_START, 0);
	SDL_free(save);
	NativeMusicXa_Control(MUSIC_XA_FADE_OUT, 8);
	u32 sector = s_musicXa.sector;
	int volume = s_musicXa.volume;
	CTR_TEST_CHECK(!NativeMusicXa_TickFade() && s_musicXa.volume == volume - 8 && s_musicXa.sector == sector, "fade without rewinding");
	int ends = 0;
	for (int i = 0; i < 32; i++) { ends += NativeMusicXa_TickFade(); }
	CTR_TEST_CHECK(ends == 1 && !s_musicXa.active, "fade completes once");
	silent[4] ^= 1;
	CTR_TEST_CHECK(!TrackXa_StereoSector(silent), "mismatched XA subheaders rejected");
	NativeMusicXa_Load(NULL, 0);
	CTR_TEST_CHECK(!NativeMusicXa_Control(MUSIC_XA_START, 0), "unloading restores sequenced music");
	s_audio.masterVolumeLeft = s_audio.masterVolumeRight = 0;
	if (path) { SDL_free(bytes); SDL_free(final); }
}

int main(int argc, char **argv)
{
	bool pair = argc == 4 && !strcmp(argv[1], "--music-pair");
	TestTrackXa(pair ? argv[2] : NULL, pair ? argv[3] : NULL);
	TestMusicClock();
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	g_config.voiceLanguage = NATIVE_LANGUAGE_ENGLISH;
	CTR_TEST_CHECK(!NativeLanguageDisc_HasVoice(NATIVE_LANGUAGE_ITALIAN), "missing PAL is cached before import");
	s_palMounted = true;
	CTR_TEST_CHECK(!NativeLanguageDisc_HasVoice(NATIVE_LANGUAGE_ITALIAN), "availability stays cached until the mount is published");
	s_discGeneration++;
	CTR_TEST_CHECK(NativeLanguageDisc_HasVoice(NATIVE_LANGUAGE_ITALIAN), "mounting PAL unlocks the previously missing voice");
	NativeAudio_BeginVoicePreload();
	NativeAudio_FinishVoicePreload();
	CTR_TEST_CHECK_EQ(s_rawReads, 4, "each source file is read once across its channels");
	CTR_TEST_CHECK_EQ(NativeAudio_GetQueuedFramesNoLock(), 0, "preloading queues no PCM");
	int before = s_reads;
	CTR_TEST_CHECK(NativeLanguageDisc_HasVoice(NATIVE_LANGUAGE_ITALIAN) && !NativeLanguageDisc_HasVoice(NATIVE_LANGUAGE_DUTCH),
	               "the menu can list available and missing languages from startup");
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 0, 100, 100), "English voice starts");
	// Inspect the committed stream because the public length is the XNF
	// sector limit, not the number of sectors selected by the channel filter.
	CTR_TEST_CHECK_EQ(s_audio.xaStream.sectorCount, 2, "only channel zero is played");
	CTR_TEST_CHECK_EQ(NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0), 3, "cooldown retains the original scan limit");
	g_config.voiceLanguage = NATIVE_LANGUAGE_ITALIAN;
	NativeAudio_RefreshVoiceLanguage();
	CTR_TEST_CHECK_EQ(s_audio.xa.sampleRate, XA_SAMPLE_RATE_18900, "language change restarts the current voice from the PAL bank");
	CTR_TEST_CHECK(!NativeAudio_PlayLocalizedXATrack(NATIVE_XA_GAME, 16, 100, 100), "localized-only cannot use English");
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 16, 100, 100) && s_audio.xaStream.sectorCount == 1 &&
	               s_audio.xa.sampleRate == XA_SAMPLE_RATE_37800, "an unmapped clip uses its English channel");
	CTR_TEST_CHECK_EQ(NativeAudio_GetXATrackLength(NATIVE_XA_EXTRA, XA_WRONG_WAY_GOOD), 1, "wrong-way warnings are resident");
	CTR_TEST_CHECK_EQ(s_reads, before, "playback, duration and language changes avoid all asset reads");
	s_discGeneration++;
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 0, 100, 100) && s_reads > before, "new disc bypasses stale PAL audio");
	NativeAudio_SetPausedVoices(0, true);
	TestVoiceRefresh();
	NativeAudio_SetPausedVoices(0, false);

	CTR_TEST_SECTION("custom driver lifetime");
	char directory[900];
	CtrTestScratch_Open(directory, sizeof(directory), "test_xa_cache", "voice.xa");
	snprintf(s_path, sizeof(s_path), "%svoice.xa", directory);
	u8 sector[XA_FULL_SECTOR_SIZE] = {[16] = 1, [17] = 5, [18] = 4};
	if (!SDL_SaveFile(s_path, sector, sizeof(sector))) { CtrTest_Bail("write custom fixture"); }
	const char *paths[] = {s_path, s_path};
	NativeAudio_LoadCharacterVoices(paths, 2);
	while (!NativeAudio_FinishCharacterVoices(false)) { SDL_Delay(1); }
	CtrTestScratch_Remove("test_xa_cache", "voice.xa");
	NativeAudio_SetXaOverrideResolver(Override);
	CTR_TEST_CHECK_EQ(NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0), 1, "custom length survives removal of the source file");
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 0, 100, 100) && s_audio.xaStream.sectorBase == 16,
	               "cached full sectors retain their header offset");
	NativeAudio_LoadCharacterVoices(paths, 1);
	CTR_TEST_CHECK(NativeAudio_FinishCharacterVoices(false) && NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0) == 1,
	               "a returning driver reuses the clip without another read or worker");
	s_libraryGeneration++;
	NativeAudio_LoadCharacterVoices(paths, 1);
	CTR_TEST_CHECK(NativeAudio_FinishCharacterVoices(true) && NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0) == 3,
	               "refreshing the library invalidates the old clip even when its path is unchanged");
	NativeAudio_LoadCharacterVoices(NULL, 0);
	CTR_TEST_CHECK_EQ(NativeAudio_GetXATrackLength(NATIVE_XA_GAME, 0), 3, "the next roster drops the old custom clip and falls back");
	CTR_TEST_SECTION("OtherFX samples used as queued character lines");
	CtrTestScratch_Open(directory, sizeof(directory), "test_xa_cache", "voice.sfx");
	NativeAudio_SetDeterministicRenderMode(1);
	snprintf(s_path, sizeof(s_path), "%svoice.sfx", directory);
	u8 sample[8 + 3 * NATIVE_AUDIO_ADPCM_BLOCK_BYTES] = {4, 224, 0xce, 5};
	sample[8 + NATIVE_AUDIO_ADPCM_BLOCK_BYTES + 1] = ADPCM_LOOP_END;
	sample[8 + NATIVE_AUDIO_ADPCM_BLOCK_BYTES + 2] = 0x21;
	if (!SDL_SaveFile(s_path, sample, sizeof(sample))) { CtrTest_Bail("write sample fixture"); }
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 0, 100, 100) &&
	               s_audio.xa.frameCount == 2 * NATIVE_AUDIO_ADPCM_SAMPLES_PER_BLOCK &&
	               s_audio.xa.sampleRate == (0x5ce * 44100 >> 12), "a sample plays at its bank pitch up to its end flag");
	NativeAudio_LoadCharacterVoices(paths, 2);
	NativeAudio_FinishCharacterVoices(true);
	CtrTestScratch_Remove("test_xa_cache", "voice.sfx");
	CTR_TEST_CHECK(NativeAudio_PlayXATrack(NATIVE_XA_GAME, 0, 0x3fff, 0x3fff) &&
	               NativeAudio_GetXAPcmSampleAtFrameNoLock(0, 28) == 4096 &&
	               NativeAudio_GetXAPcmSampleAtFrameNoLock(1, 29) == 8192,
	               "both channels decode the cached sample after the silent initial block");
	s16 frames[256 * NATIVE_AUDIO_CHANNELS] = {0};
	NativeAudio_RenderFrames(frames, 256);
	bool audible = false;
	for (size_t i = 0; i < SDL_arraysize(frames); i++) { audible |= frames[i] != 0; }
	CTR_TEST_CHECK(audible, "a queued sampled voice reaches the stereo mix");
	NativeAudio_Shutdown();
	return CtrTest_Summary();
}

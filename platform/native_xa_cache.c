// Included by native_audio.c. Only the main thread publishes prepared banks.
#include <game/HOWL/VoiceIds.h>
#include <platform/custom-characters/native_character_library.h>

struct XaCachedClip
{
	struct NativeAudioXaTrackInfo info;
	struct NativeAudioXaPreparedStream stream;
};

struct XaVoiceBank
{
	struct XaCachedClip *clips;
	u32 count;
};

struct XaCharacterClip
{
	struct XaCharacterClip *next;
	struct XaCachedClip clip;
	char path[NATIVE_AUDIO_CUSTOM_PATH_BYTES];
};

typedef struct XaVoiceBank XaVoiceBanks[NATIVE_LANGUAGE_DUTCH + 1][NATIVE_XA_CATEGORIES];

struct XaVoicePreload
{
	XaVoiceBanks banks;
	bool startup;
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
};

static XaVoiceBanks s_voiceBanks;
static u32 s_voiceGeneration;
static struct XaVoicePreload s_voiceJob;
static struct XaCharacterClip *s_characterClips;
static SDL_Thread *s_voicePreload;

internal int NativeAudio_UseClip(const struct XaCachedClip *clip, struct NativeAudioXaTrackInfo *info, struct NativeAudioXaSource *source)
{
	if (clip->stream.sectors == NULL) { return 0; }
	*info = clip->info;
	*source = (struct NativeAudioXaSource){.cached = &clip->stream};
	return 1;
}

internal int NativeAudio_FindCachedVoice(int language, int category, int track, struct NativeAudioXaTrackInfo *info, struct NativeAudioXaSource *source)
{
	if ((unsigned)language > NATIVE_LANGUAGE_DUTCH || (unsigned)category >= NATIVE_XA_CATEGORIES) { return 0; }
	const struct XaVoiceBank *bank = &s_voiceBanks[language][category];
	if (language != NATIVE_LANGUAGE_ENGLISH && s_voiceGeneration != NativeDiscImage_Generation()) { return 0; }
	return (u32)track < bank->count && NativeAudio_UseClip(&bank->clips[track], info, source);
}

internal int NativeAudio_FindCachedCharacter(const char *path, struct NativeAudioXaTrackInfo *info, struct NativeAudioXaSource *source)
{
	if (!NativeAudio_FinishCharacterVoices(false)) { return 0; }
	for (const struct XaCharacterClip *item = s_characterClips; item != NULL; item = item->next)
	{
		if (strcmp(item->path, path) == 0) { return NativeAudio_UseClip(&item->clip, info, source); }
	}
	return 0;
}

// The worker owns a snapshot of the selected paths. No library or driver
// pointers survive a refresh, and it never shares a file cursor with the game.
static struct NativeTask *s_characterTask;

internal void NativeAudio_ReadCharacterClips(void *context)
{
	for (struct XaCharacterClip *item = context; item != NULL; item = item->next)
	{
		if (item->clip.stream.sectors != NULL) { continue; }
		struct NativeAudioXaSource source;
		struct NativeAudioXaTrackInfo *info = &item->clip.info;
		if (NativeAudio_OpenCharacterFile(item->path, info, &source))
		{
			NativeAudio_PrepareXAStream(&source, info->channelFilter, info->numSectors, &item->clip.stream);
			NativeAudio_XaSourceClose(&source);
		}
	}
}

bool NativeAudio_FinishCharacterVoices(bool wait)
{
	// Replay frame counts must not depend on host I/O latency.
	if (!wait && !NativeTask_IsDone(s_characterTask) && !NativeAudio_IsDeterministicRenderMode()) { return false; }
	NativeTask_Finish(s_characterTask);
	s_characterTask = NULL;
	return true;
}

void NativeAudio_LoadCharacterVoices(const char *const *paths, size_t count)
{
	NativeAudio_FinishCharacterVoices(true);

	// Reuse only the intersection of consecutive rosters. A library refresh
	// can replace a file in place, so paths alone are not sufficient then.
	static unsigned generation;
	unsigned current = NativeCharacterLibrary_Generation();
	struct XaCharacterClip *old = s_characterClips;
	s_characterClips = NULL;
	bool needsRead = false;
	for (size_t i = 0; i < count; i++)
	{
		const char *path = paths[i];
		if (path == NULL || strlen(path) >= NATIVE_AUDIO_CUSTOM_PATH_BYTES) { continue; }
		struct XaCharacterClip *item = s_characterClips;
		while (item != NULL && strcmp(item->path, path) != 0) { item = item->next; }
		if (item != NULL) { continue; }

		struct XaCharacterClip **match = &old;
		while (*match != NULL && strcmp((*match)->path, path) != 0) { match = &(*match)->next; }
		if (generation == current && *match != NULL)
		{
			item = *match;
			*match = item->next;
		}
		else
		{
			item = calloc(1, sizeof(*item));
			if (item == NULL) { break; }
			memcpy(item->path, path, strlen(path) + 1);
		}
		if (item->clip.stream.sectors == NULL) { needsRead = true; }
		item->next = s_characterClips;
		s_characterClips = item;
	}
	generation = current;
	while (old != NULL)
	{
		struct XaCharacterClip *item = old;
		old = item->next;
		NativeAudio_XaPreparedStreamClose(&item->clip.stream);
		free(item);
	}
	if (needsRead)
	{
		s_characterTask = NativeTask_Start(NativeAudio_ReadCharacterClips, s_characterClips);
	}
}

internal void NativeAudio_FreeBanks(XaVoiceBanks banks, int firstLanguage)
{
	for (int language = firstLanguage; language <= NATIVE_LANGUAGE_DUTCH; language++)
	{
		for (int category = 0; category < NATIVE_XA_CATEGORIES; category++)
		{
			struct XaVoiceBank *bank = &banks[language][category];
			for (u32 i = 0; i < bank->count; i++) { NativeAudio_XaPreparedStreamClose(&bank->clips[i].stream); }
			free(bank->clips);
			*bank = (struct XaVoiceBank){0};
		}
	}
}

// Read the shared prefix once, then use the normal channel filter and decoder
// metadata for each clip. A failed preload leaves the on-demand path available.
internal void NativeAudio_PreloadXaFile(struct NativeDiscImage *disc, struct XaVoiceBank *bank,
                                       int language, int category, int file, int limit)
{
	char path[128];
	struct NativeAudioXaSource source;
	if (!NativeAudio_BuildXAPath(path, sizeof(path), category, file, language) ||
	    !NativeAudio_XaSourceOpenOn(path, disc, &source)) { return; }

	int count = limit < source.totalSectors ? limit : source.totalSectors;
	u8 *bytes = malloc((size_t)count * source.sectorSize);
	if (bytes != NULL && NativeAudio_XaSourceReadSectors(&source, 0, count, bytes))
	{
		source.resident = bytes;
		for (u32 i = 0; i < bank->count; i++)
		{
			struct XaCachedClip *clip = &bank->clips[i];
			if (clip->info.fileNumber == file && clip->info.numSectors > 0)
			{
				NativeAudio_PrepareXAStream(&source, clip->info.channelFilter, clip->info.numSectors, &clip->stream);
			}
		}
	}
	free(bytes);
	NativeAudio_XaSourceClose(&source);
}

internal void NativeAudio_PreloadBank(struct NativeDiscImage *disc, struct XaVoiceBank *bank,
                                     const struct NativeXATable *table, int language, int category)
{
	u32 first, count;
	if (NativeXA_Category(table, category, &first, &count) != NATIVE_XA_OK || count == 0) { return; }
	bank->clips = calloc(count, sizeof(*bank->clips));
	if (bank->clips == NULL) { return; }
	bank->count = count;
	int limits[UINT8_MAX + 1] = {0};
	for (u32 i = 0; i < count; i++)
	{
		if (category == NATIVE_XA_EXTRA && i != XA_WRONG_WAY_GOOD && i != XA_WRONG_WAY_EVIL) { continue; }
		struct NativeAudioXaTrackInfo *info = &bank->clips[i].info;
		const u8 *entry = NativeXA_EntryAt(table, first + i);
		if (NativeAudio_ParseXATrack(entry, info) && info->numSectors > limits[info->fileNumber])
		{
			limits[info->fileNumber] = info->numSectors;
		}
	}
	for (int file = 0; file <= UINT8_MAX; file++)
	{
		if (limits[file] > 0) { NativeAudio_PreloadXaFile(disc, bank, language, category, file, limits[file]); }
	}
}

internal int SDLCALL NativeAudio_PreloadVoices(void *context)
{
	struct XaVoicePreload *job = context;
	struct NativeDiscImage *reader = NULL;
	if (!job->startup)
	{
		reader = NativeDiscImage_OpenReader(job->path);
		if (!reader) { return 0; }
	}
	int first = job->startup ? NATIVE_LANGUAGE_ENGLISH : NATIVE_LANGUAGE_FRENCH;
	for (int language = first; language <= NATIVE_LANGUAGE_DUTCH; language++)
	{
		if (language != NATIVE_LANGUAGE_ENGLISH && language < NATIVE_LANGUAGE_FRENCH) { continue; }
		struct NativeAssetsByteBuffer xnf;
		struct NativeDiscImage *disc = reader;
		if (job->startup)
		{
			// Startup owns the mounted cursors and primes language availability.
			if (!NativeAudio_ReadXNF(language, &xnf)) { continue; }
			disc = NativeAudio_VoiceDisc(language);
		}
		else
		{
			// The language menu may be reading its own index on the main thread.
			char path[32];
			snprintf(path, sizeof(path), NATIVE_LANGUAGE_XNF_FORMAT, NativeLanguageDisc_VoiceCode(language));
			if (!NativeDiscImage_ReadFileBytesFrom(reader, path, 0, &xnf.data, &xnf.size)) { continue; }
		}
		struct NativeXATable table;
		if (NativeXA_Parse(xnf.data, xnf.size, &table) == NATIVE_XA_OK)
		{
			struct XaVoiceBank *banks = job->banks[language];
			NativeAudio_PreloadBank(disc, &banks[NATIVE_XA_GAME], &table, language, NATIVE_XA_GAME);
			NativeAudio_PreloadBank(disc, &banks[NATIVE_XA_EXTRA], &table, language, NATIVE_XA_EXTRA);
		}
		NativeAssets_FreeBytes(&xnf);
	}
	if (reader) { NativeDiscImage_CloseReader(reader); }
	return 0;
}

internal void NativeAudio_PublishVoicePreload(void)
{
	if (s_voiceGeneration == NativeDiscImage_Generation())
	{
		int first = s_voiceJob.startup ? NATIVE_LANGUAGE_ENGLISH : NATIVE_LANGUAGE_FRENCH;
		for (int language = first; language <= NATIVE_LANGUAGE_DUTCH; language++)
		{
			memcpy(s_voiceBanks[language], s_voiceJob.banks[language], sizeof(s_voiceBanks[language]));
		}
	}
	else { NativeAudio_FreeBanks(s_voiceJob.banks, 0); }
	s_voiceJob = (struct XaVoicePreload){0};
}

void NativeAudio_FinishVoicePreload(void)
{
	if (!s_voicePreload) { return; }
	SDL_WaitThread(s_voicePreload, NULL);
	s_voicePreload = NULL;
	NativeAudio_PublishVoicePreload();
}

internal void NativeAudio_StartVoicePreload(bool startup)
{
	int first = startup ? NATIVE_LANGUAGE_ENGLISH : NATIVE_LANGUAGE_FRENCH;
	NativeAudio_FreeBanks(s_voiceBanks, first);
	s_voiceGeneration = NativeDiscImage_Generation();
	s_voiceJob.startup = startup;
	if (!startup)
	{
		const char *path = NativeDiscImage_Path(NATIVE_DISC_IMAGE_EUROPE);
		if (!path) { return; }
		SDL_strlcpy(s_voiceJob.path, path, sizeof(s_voiceJob.path));
	}
	s_voicePreload = SDL_CreateThread(NativeAudio_PreloadVoices, "XA preload", &s_voiceJob);
	// In game, keep on-demand playback if a worker cannot be started.
	if (!s_voicePreload && startup)
	{
		NativeAudio_PreloadVoices(&s_voiceJob);
		NativeAudio_PublishVoicePreload();
	}
}

void NativeAudio_BeginVoicePreload(void)
{
	NativeAudio_FinishVoicePreload();
	NativeAudio_StartVoicePreload(true);
}

internal void NativeAudio_UpdateVoiceCache(void)
{
	if (s_voicePreload)
	{
		if (SDL_GetThreadState(s_voicePreload) != SDL_THREAD_COMPLETE) { return; }
		NativeAudio_FinishVoicePreload();
	}
	if (s_voiceGeneration != NativeDiscImage_Generation()) { NativeAudio_StartVoicePreload(false); }
}

internal void NativeAudio_ClearVoiceCache(void)
{
	NativeAudio_LoadCharacterVoices(NULL, 0);
	NativeAudio_FreeBanks(s_voiceBanks, 0);
}

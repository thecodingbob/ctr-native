/* Included by native_audio.c. Music and dialogue have independent XA
 * decoder histories, so voice cues never replace the backing track. */
#include <platform/native_music_xa.h>
#include <platform/custom-tracks/native_track_xa.h>

static NativeMusicXaResolver s_musicResolver;

void NativeMusicXa_SetResolver(NativeMusicXaResolver resolver)
{
	s_musicResolver = resolver;
}

/* Match the level of sequenced music before applying the user's volume.
 * Measure the normal mix once outside the audio lock. Keep the same trim
 * for the last lap and never amplify a quiet recording. */
static int NativeMusicXa_Trim(const u8 *src, u32 count)
{
	enum { TARGET_RMS = 3000, PROBE_SECONDS = 10,
	       PROBE_SECTORS = PROBE_SECONDS * XA_SAMPLE_RATE_37800 * 2 / XA_SECTOR_MAX_SAMPLES };
	struct NativeAudioXaDecodeState decoder = {0};
	s16 samples[XA_SECTOR_MAX_SAMPLES];
	u64 energy = 0;
	count = SDL_min(count, PROBE_SECTORS);
	for (u32 i = 0; i < count; i++)
	{
		struct NativeAudioPcmBuffer out = {.samples = samples, .capacity = XA_SECTOR_MAX_SAMPLES};
		if (!NativeAudio_DecodeXASectorStereo(src + i * TRACK_XA_SECTOR, 0, &decoder, &out)) { return 0; }
		for (int j = 0; j < out.count; j++) { energy += samples[j] * samples[j]; }
	}
	double rms = SDL_sqrt((double)energy / (count * XA_SECTOR_MAX_SAMPLES));
	return rms > TARGET_RMS ? (int)(MUSIC_XA_UNITY * TARGET_RMS / rms + 0.5) : MUSIC_XA_UNITY;
}

static bool NativeMusicXa_Valid(const u8 *data, size_t size)
{
	if (!data || !size || size > TRACK_XA_LIMIT || size % TRACK_XA_SECTOR) { return false; }
	for (size_t i = 0; i < size; i += TRACK_XA_SECTOR)
	{
		if (!TrackXa_StereoSector(data + i)) { return false; }
	}
	return true;
}

static void NativeMusicXa_ClearStreams(void)
{
	for (int i = 0; i < 2; i++)
	{
		free(s_musicStream[i]);
		s_musicStream[i] = NULL;
		s_musicCount[i] = 0;
	}
}

static bool NativeMusicXa_Open(const char *identity, int volume, const struct NativeMusicXaState *restore)
{
	u8 *streams[2] = {NULL, NULL};
	size_t sizes[2] = {0};
	int trim = 0;
	u32 fingerprint = 0;
	if (identity)
	{
		bool valid = *identity && strlen(identity) < sizeof(s_musicXa.identity) && s_musicResolver &&
		             s_musicResolver(identity, streams, sizes);
		for (int i = 0; valid && i < 2; i++)
		{
			valid = NativeMusicXa_Valid(streams[i], sizes[i]);
			if (valid) { fingerprint = SDL_crc32(fingerprint, streams[i], sizes[i]); }
		}
		if (valid && restore)
		{
			valid = restore->fingerprint == fingerprint && restore->sector <= sizes[restore->fast] / TRACK_XA_SECTOR;
		}
		if (valid) { trim = restore ? restore->trim : NativeMusicXa_Trim(streams[0], sizes[0] / TRACK_XA_SECTOR); }
		if (!trim)
		{
			free(streams[0]);
			free(streams[1]);
			return false;
		}
	}
	NativeAudio_LockOutput();
	NativeMusicXa_ClearStreams();
	memset(&s_musicXa, 0, sizeof(s_musicXa));
	if (identity)
	{
		SDL_strlcpy(s_musicXa.identity, identity, sizeof(s_musicXa.identity));
		s_musicXa.fingerprint = fingerprint;
		for (int i = 0; i < 2; i++)
		{
			s_musicStream[i] = streams[i];
			s_musicCount[i] = sizes[i] / TRACK_XA_SECTOR;
		}
		s_musicXa.master = volume;
		s_musicXa.trim = trim;
	}
	NativeAudio_UnlockOutput();
	return true;
}

bool NativeMusicXa_Load(const char *identity, int volume)
{
	return NativeMusicXa_Open(identity, volume, NULL);
}

static bool NativeMusicXa_PrepareRestore(const struct NativeMusicXaState *state)
{
	if (!memchr(state->identity, 0, sizeof(state->identity)) || state->fast > 1 || state->paused > 1 ||
	    state->active > 1 || state->phase >= XA_SECTOR_MAX_SAMPLES / 2 * NATIVE_AUDIO_SAMPLE_RATE + XA_SAMPLE_RATE_37800 ||
	    (unsigned)state->volume > 255 || (unsigned)state->master > 255 || (unsigned)state->fadeStep > 255 ||
	    (unsigned)state->trim > MUSIC_XA_UNITY) { return false; }
	if (!state->identity[0]) { return !state->active; }
	for (int i = 0; i < 2; i++)
	{
		if (state->decoder.old[i] != (s16)state->decoder.old[i] ||
		    state->decoder.older[i] != (s16)state->decoder.older[i]) { return false; }
	}
	if (strcmp(state->identity, s_musicXa.identity))
	{
		return NativeMusicXa_Open(state->identity, state->master, state);
	}
	return state->sector <= s_musicCount[state->fast] && state->fingerprint == s_musicXa.fingerprint;
}

bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value)
{
	struct NativeMusicXaState *music = &s_musicXa;
	NativeAudio_LockOutput();
	bool loaded = s_musicStream[0] != NULL;
	if (loaded)
	{
		switch (command)
		{
		case MUSIC_XA_START:
			music->fadeStep = 0;
			music->active = true;
			music->paused = false;
			music->volume = MUSIC_XA_LEVEL_VOLUME;
			music->fast = value > 0;
			music->sector = 0;
			break;
		case MUSIC_XA_STOP: music->active = false; break;
		case MUSIC_XA_PAUSE: music->paused = true; break;
		case MUSIC_XA_RESUME: music->paused = false; break;
		case MUSIC_XA_FADE_OUT: music->fadeStep = SDL_max(1, value & 255); break;
		case MUSIC_XA_TEMPO:
			if (music->fast != (value > 0))
			{
				music->fast = value > 0;
				music->sector = 0;
			}
			break;
		case MUSIC_XA_VOLUME: music->volume = value & 255; break;
		case MUSIC_XA_MASTER: music->master = value & 255; break;
		}
	}
	NativeAudio_UnlockOutput();
	return loaded;
}

bool NativeMusicXa_TickFade(void)
{
	if (!s_musicXa.active || !s_musicXa.fadeStep) { return false; }
	s_musicXa.volume = SDL_max(0, s_musicXa.volume - s_musicXa.fadeStep);
	if (s_musicXa.volume) { return false; }
	s_musicXa.active = false;
	s_musicXa.fadeStep = 0;
	return true;
}

internal void NativeMusicXa_Mix(int *left, int *right, int fade)
{
	enum { SECTOR_PHASE = XA_SECTOR_MAX_SAMPLES / 2 * NATIVE_AUDIO_SAMPLE_RATE };
	struct NativeMusicXaState *music = &s_musicXa;
	if (!music->active || music->paused) { return; }
	if (!music->sector || music->phase >= SECTOR_PHASE)
	{
		if (music->sector == s_musicCount[music->fast]) { music->sector = 0; }
		if (!music->sector)
		{
			memset(&music->decoder, 0, sizeof(music->decoder));
			music->phase = 0;
		}
		else { music->phase -= SECTOR_PHASE; }
		struct NativeAudioPcmBuffer out = {.samples = music->samples, .capacity = XA_SECTOR_MAX_SAMPLES};
		const u8 *src = s_musicStream[music->fast] + music->sector++ * TRACK_XA_SECTOR;
		if (!NativeAudio_DecodeXASectorStereo(src, 0, &music->decoder, &out))
		{
			music->active = false;
			return;
		}
	}
	int frame = music->phase / NATIVE_AUDIO_SAMPLE_RATE;
	music->phase += XA_SAMPLE_RATE_37800;
	int gain = music->volume * music->master * music->trim / (2 * MUSIC_XA_UNITY);
	gain = gain * fade / NATIVE_AUDIO_SPU_FADE_FRAMES;
	*left += NativeAudio_ApplyVolume(music->samples[frame * 2], gain, s_audio.masterVolumeLeft);
	*right += NativeAudio_ApplyVolume(music->samples[frame * 2 + 1], gain, s_audio.masterVolumeRight);
}

/* Included by native_audio.c. Music and dialogue have independent XA
 * decoder histories, so voice cues never replace the backing track. */
#include <platform/native_music_xa.h>
#include <platform/custom-tracks/native_track_xa.h>
#include <platform/native_bytes.h>

struct NativeMusicXa
{
	const u8 *stream[2];
	u32 count[2], sector, phase;
	bool active, paused, fast;
	int volume, master, trim;
	struct NativeAudioXaDecodeState decoder;
	s16 samples[XA_SECTOR_MAX_SAMPLES];
};

static struct NativeMusicXa s_musicXa;

enum { MUSIC_XA_UNITY = 256, MUSIC_XA_LEVEL_VOLUME = 190 };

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

bool NativeMusicXa_Attach(const unsigned char *data, size_t size, int volume)
{
	u32 normal = 0, fast = 0;
	if (data)
	{
		if (size < TRACK_XA_HEADER || memcmp(data, TRACK_XA_MAGIC, 4)) { return false; }
		normal = NativeBytes_ReadLE32(data + 4);
		fast = NativeBytes_ReadLE32(data + 8);
		if (!normal || !fast || normal > TRACK_XA_MAX_SECTORS || fast > TRACK_XA_MAX_SECTORS ||
		    size != TRACK_XA_HEADER + (normal + fast) * TRACK_XA_SECTOR) { return false; }
	}
	int trim = data ? NativeMusicXa_Trim(data + TRACK_XA_HEADER, normal) : 0;
	if (data && !trim) { return false; }
	NativeAudio_LockOutput();
	memset(&s_musicXa, 0, sizeof(s_musicXa));
	if (data)
	{
		s_musicXa.stream[0] = data + TRACK_XA_HEADER;
		s_musicXa.stream[1] = s_musicXa.stream[0] + normal * TRACK_XA_SECTOR;
		s_musicXa.count[0] = normal;
		s_musicXa.count[1] = fast;
		s_musicXa.master = volume;
		s_musicXa.trim = trim;
	}
	NativeAudio_UnlockOutput();
	return true;
}

bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value)
{
	struct NativeMusicXa *music = &s_musicXa;
	NativeAudio_LockOutput();
	bool loaded = music->stream[0] != NULL;
	if (loaded)
	{
		switch (command)
		{
		case MUSIC_XA_START:
			music->active = true;
			music->paused = false;
			music->volume = MUSIC_XA_LEVEL_VOLUME;
			music->fast = value > 0;
			music->sector = 0;
			break;
		case MUSIC_XA_STOP: music->active = false; break;
		case MUSIC_XA_PAUSE: music->paused = true; break;
		case MUSIC_XA_RESUME: music->paused = false; break;
		case MUSIC_XA_RESTART: music->sector = 0; break;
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

internal void NativeMusicXa_Mix(int *left, int *right, int fade)
{
	enum { SECTOR_PHASE = XA_SECTOR_MAX_SAMPLES / 2 * NATIVE_AUDIO_SAMPLE_RATE };
	struct NativeMusicXa *music = &s_musicXa;
	if (!music->active || music->paused) { return; }
	if (!music->sector || music->phase >= SECTOR_PHASE)
	{
		if (music->sector == music->count[music->fast]) { music->sector = 0; }
		if (!music->sector)
		{
			memset(&music->decoder, 0, sizeof(music->decoder));
			music->phase = 0;
		}
		else { music->phase -= SECTOR_PHASE; }
		struct NativeAudioPcmBuffer out = {.samples = music->samples, .capacity = XA_SECTOR_MAX_SAMPLES};
		const u8 *src = music->stream[music->fast] + music->sector++ * TRACK_XA_SECTOR;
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

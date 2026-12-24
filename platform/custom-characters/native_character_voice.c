#include <platform/custom-characters/native_character_library.h>
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

int NativeCharacterLibrary_ReadVoiceFile(const char *path, struct NativeCharacterVoiceSample *sample)
{
	if (sample == NULL) { return 0; }
	memset(sample, 0, sizeof(*sample));
	if (path == NULL) { return 0; }
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE || info.size <= 8 || info.size > 512 * 1024 || (info.size - 8) % 16 != 0) { return 0; }
	size_t size = 0;
	unsigned char *bytes = SDL_LoadFile(path, &size);
	if (bytes == NULL || size != info.size) { SDL_free(bytes); return 0; }
	sample->flags = bytes[0];
	sample->volume = bytes[1];
	sample->pitch = (unsigned short)((unsigned int)bytes[2] | (unsigned int)bytes[3] << 8);
	sample->duration = (unsigned short)((unsigned int)bytes[6] | (unsigned int)bytes[7] << 8);
	sample->size = size - 8;
	sample->data = malloc(sample->size);
	if (sample->data != NULL) { memcpy(sample->data, bytes + 8, sample->size); }
	SDL_free(bytes);
	return sample->data != NULL;
}

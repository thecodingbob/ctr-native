#include <SDL3/SDL.h>
#include <platform/graphics/native_render_scale.h>

// Keep the full source for Native so a window resize never needs a reload.
static SDL_Surface *NativeIntro_PrepareImage(SDL_Surface *source, int width, int height, int mode)
{
	if (mode != NATIVE_RENDER_SCALE_MODE_NATIVE && (width <= 0 || height <= 0))
	{
		return NULL;
	}
	SDL_Surface *image = SDL_ConvertSurface(source, SDL_PIXELFORMAT_RGBA32);
	if (mode == NATIVE_RENDER_SCALE_MODE_NATIVE)
	{
		return image;
	}

	width = NativeRenderScale_TargetDimForMode(width, mode, 0);
	height = NativeRenderScale_TargetDimForMode(height, mode, 0);
	// A single bilinear sample from 4K can miss entire strokes at PSX resolution.
	while (image && (image->w != width || image->h != height))
	{
		const int w = SDL_max(width, image->w / 2);
		const int h = SDL_max(height, image->h / 2);
		SDL_Surface *next = SDL_ScaleSurface(image, w, h, SDL_SCALEMODE_LINEAR);
		SDL_DestroySurface(image);
		image = next;
	}
	return image;
}

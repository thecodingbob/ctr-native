#include "text/native_credits.c"

static struct NativeCredits s_credits;
static toml_result_t s_creditDocument;

static uint32_t NativeCredits_LoadLogo(const char *base)
{
	char *path = NULL;
	if (SDL_asprintf(&path, "%sresources/logo.png", base) < 0)
	{
		return 0;
	}
	SDL_Surface *logo = SDL_LoadPNG(path);
	SDL_free(path);
	if (!logo)
	{
		return 0;
	}
	// PSX icons discard fully transparent texels but draw faint glows as solid
	// color. Composite against the credits backdrop before uploading the logo.
	uint32_t texture = 0;
	SDL_Surface *canvas = SDL_CreateSurface(logo->w, logo->h, SDL_PIXELFORMAT_RGBA32);
	if (canvas && SDL_FillSurfaceRect(canvas, NULL, SDL_MapSurfaceRGB(canvas, 0, 0, 0)) &&
	    SDL_SetSurfaceBlendMode(logo, SDL_BLENDMODE_BLEND) && SDL_BlitSurface(logo, NULL, canvas, NULL))
	{
		texture = NativeRenderer_UploadUITexture(0, canvas->pixels, canvas->w, canvas->h, false);
	}
	SDL_DestroySurface(canvas);
	SDL_DestroySurface(logo);
	return texture;
}

void NativeCredits_Release(void)
{
	if (s_credits.logo)
	{
		NativeRenderer_DestroyTexture(s_credits.logo);
	}
	free(s_credits.lines);
	s_credits = (struct NativeCredits){0};
	toml_free(s_creditDocument);
	s_creditDocument = (toml_result_t){0};
}

const struct NativeCredits *NativeCredits_Load(void)
{
	const char *base = SDL_GetBasePath();
	char *path = NULL;
	if (!base || SDL_asprintf(&path, "%sresources/credits/expanded.toml", base) < 0)
	{
		return NULL;
	}
	size_t size;
	char *text = SDL_LoadFile(path, &size);
	SDL_free(path);
	if (!text || size > INT_MAX)
	{
		SDL_free(text);
		return NULL;
	}
	s_creditDocument = toml_parse(text, (int)size);
	SDL_free(text);
	if (!s_creditDocument.ok || !NativeCredits_BuildLines(&s_credits, s_creditDocument.toptab))
	{
		NativeCredits_Release();
		return NULL;
	}
	s_credits.logo = NativeCredits_LoadLogo(base);
	return &s_credits;
}

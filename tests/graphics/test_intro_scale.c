#include <shared/ctr_test.h>
#include <platform/graphics/native_intro.c>

static void CheckPage(const char *path)
{
	SDL_Surface *source = SDL_LoadPNG(path);
	CTR_TEST_CHECK(source != NULL, "intro PNG loads");
	if (!source)
	{
		return;
	}
	for (int mode = NATIVE_RENDER_SCALE_MODE_NATIVE; mode <= NATIVE_RENDER_SCALE_MODE_MAX; mode++)
	{
		SDL_Surface *image = NativeIntro_PrepareImage(source, 512, 216, mode);
		const bool native = mode == NATIVE_RENDER_SCALE_MODE_NATIVE;
		CTR_TEST_CHECK(image && image->format == SDL_PIXELFORMAT_RGBA32, "intro upload uses RGBA pixels");
		CTR_TEST_CHECK(image && image->w == (native ? source->w : 512 * mode), "intro raster width");
		CTR_TEST_CHECK(image && image->h == (native ? source->h : 216 * mode), "intro raster height");
		SDL_DestroySurface(image);
	}
	SDL_DestroySurface(source);
}

int main(void)
{
	CTR_TEST_SECTION("Presents");
	CheckPage(CTR_INTRO_DIR "/presents.png");
	CTR_TEST_SECTION("Copyright");
	CheckPage(CTR_INTRO_DIR "/copyright.png");
	return CtrTest_Summary();
}

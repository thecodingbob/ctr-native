#include "ExpandedCredits.h"
#include <game/DecalGlobal.h>
#include <platform/native_credits.h>

static struct
{
	const struct NativeCredits *page;
	struct DecalIconTexture binding;
	struct Icon logo;
} s_expandedCredits;

static void CS_ExpandedCredits_Line(const char *text, int y, int color, int intensity)
{
	if (!text || !*text)
	{
		return;
	}
	color = CS_Credits_FadedColor(color, intensity);
	if (color < 0)
	{
		return;
	}
	const int maxWidth = 460;
	int width = DecalFont_GetLineWidth((char *)text, FONT_CREDITS);
	int scale = width > maxWidth ? maxWidth * FP_ONE / width : FP_ONE;
	DecalFont_DrawLineScaledOT((char *)text, CREDIT_CENTER_X, y, FONT_CREDITS, JUSTIFY_CENTER | color,
	                           scale, GAME_TRACKER->pushBuffer_UI.ptrOT);
}

static void CS_ExpandedCredits_Logo(int intensity)
{
	if (s_expandedCredits.page->logo)
	{
		struct GameTracker *game = GAME_TRACKER;
		const int brightness = intensity / 2;
		Color tint = MakeColor(brightness, brightness, brightness);
		DecalHUD_DrawPolyGT4(&s_expandedCredits.logo, CREDIT_CENTER_X - CREDIT_LOGO_WIDTH / 2, 10, &game->backBuffer->primMem,
		                     game->pushBuffer_UI.ptrOT, tint, tint, tint, tint, 0, FP_ONE);
	}
	else
	{
		CS_ExpandedCredits_Line("Crash Team Racing Expanded", 72, ORANGE, intensity);
	}
	CS_ExpandedCredits_Line("By TheCodingBob", 154, WHITE, intensity);
	CS_ExpandedCredits_Line("2026", 178, ORANGE, intensity);
}

static void CS_ExpandedCredits_Scroll(struct ExpandedCreditsScroll *scroll)
{
	const struct NativeCredits *page = s_expandedCredits.page;
	if (CreditsScroll_Advance(&scroll->top))
	{
		scroll->first++;
	}
	int y = scroll->top;
	for (int i = scroll->first; i < page->count && y < CREDIT_SCREEN_HEIGHT; i++, y += CS_CREDITS_LINE_HEIGHT)
	{
		int fade = CS_Credits_FadeAmount(y, CS_CREDITS_LINE_HEIGHT, CREDIT_SCREEN_HEIGHT);
		const struct NativeCreditLine *line = &page->lines[i];
		CS_ExpandedCredits_Line(line->text, y, line->heading ? ORANGE : WHITE, fade);
	}
}

static void CS_ExpandedCredits_Destroy(struct Thread *thread)
{
	(void)thread;
	DecalGlobal_UnregisterIconTexture(&s_expandedCredits.binding);
	NativeCredits_Release();
	s_expandedCredits.page = NULL;
}

static void CS_ExpandedCredits_Tick(struct Thread *thread)
{
	int elapsed = GAME_TRACKER->msInThisLEV;
	const struct NativeCredits *page = s_expandedCredits.page;
	struct ExpandedCreditsScroll *scroll = thread->object;
	int handoff = elapsed - scroll->handoffStart;
	if (!page || (scroll->first >= page->count && handoff >= CREDIT_HANDOFF_MS) || (GAMEPADS->gamepad[0].buttonsTapped & BTN_START))
	{
		thread->flags |= THREAD_FLAG_DEAD;
		CS_Cutscene_StartRetail();
		return;
	}
	if (elapsed < CREDIT_LOGO_MS)
	{
		CS_ExpandedCredits_Logo(CS_Credits_FadeAmount(elapsed, CREDIT_FADE_MS, CREDIT_LOGO_MS));
	}
	else if (scroll->first < page->count)
	{
		CS_ExpandedCredits_Scroll(scroll);
		if (scroll->first == page->count)
		{
			scroll->handoffStart = elapsed;
		}
	}
	else
	{
		int fade = CS_Credits_FadeAmount(handoff, CREDIT_FADE_MS, CREDIT_HANDOFF_MS);
		CS_ExpandedCredits_Line("Crash Team Racing", 72, ORANGE, fade);
		CS_ExpandedCredits_Line("Original Credits", 100, WHITE, fade);
		CS_ExpandedCredits_Line("1999", 128, WHITE, fade);
	}
}

static bool CS_ExpandedCredits_LoadResources(void)
{
	const struct NativeCredits *page = NativeCredits_Load();
	if (!page)
	{
		return false;
	}
	s_expandedCredits.page = page;
	// Logical PSX pixels are narrower than square pixels on a 4:3 screen.
	struct Icon *logo = &s_expandedCredits.logo;
	logo->texLayout.u1 = logo->texLayout.u3 = CREDIT_LOGO_WIDTH;
	logo->texLayout.v2 = logo->texLayout.v3 = CREDIT_LOGO_HEIGHT;
	logo->texLayout.tpage = 0x100;
	DecalGlobal_RegisterIconTexture(&s_expandedCredits.binding, logo, page->logo);
	return true;
}

void CS_ExpandedCredits_RestoreResources(void)
{
	// Checkpoints replace the thread pool without running its destructors.
	struct GameTracker *game = GAME_TRACKER;
	if (game && game->levelID == CREDITS_CRASH)
	{
		for (struct Thread *thread = game->threadBuckets[CAMERA].thread; thread; thread = thread->siblingThread)
		{
			if (thread->funcThTick == CS_ExpandedCredits_Tick && !(thread->flags & THREAD_FLAG_DEAD))
			{
				if (!s_expandedCredits.page)
				{
					// A missing page falls back to retail on the next tick.
					CS_ExpandedCredits_LoadResources();
				}
				return;
			}
		}
	}
	if (s_expandedCredits.page)
	{
		CS_ExpandedCredits_Destroy(NULL);
	}
}

static bool CS_ExpandedCredits_Start(void)
{
	if (!CS_ExpandedCredits_LoadResources())
	{
		return false;
	}
	// The retail camera joins this same bucket on the next tick, after Start is consumed.
	struct Thread *thread = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct ExpandedCreditsScroll), NONE, SMALL, CAMERA),
	                                             CS_ExpandedCredits_Tick, "Expanded Credits", NULL);
	if (!thread)
	{
		CS_ExpandedCredits_Destroy(NULL);
		return false;
	}
	thread->funcThDestroy = CS_ExpandedCredits_Destroy;
	struct ExpandedCreditsScroll *scroll = thread->object;
	*scroll = (struct ExpandedCreditsScroll){.top = CREDIT_SCREEN_HEIGHT};
	return true;
}

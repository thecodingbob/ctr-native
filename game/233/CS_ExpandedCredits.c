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
	if (!text || !*text || intensity <= 0)
	{
		return;
	}
	if (intensity < 256)
	{
		const u8 *src = (const u8 *)CS_COLOR_POINTERS[color];
		for (int i = 0; i < 4; i++)
		{
			u8 *dst = (u8 *)&CS_CREDITS_FADE_PALETTE[i];
			for (int channel = 0; channel < 3; channel++)
			{
				dst[channel] = src[i * 4 + channel] * intensity >> 8;
			}
		}
		color = CREDITS_FADE;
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

static void CS_ExpandedCredits_Scroll(int elapsed)
{
	const struct NativeCredits *page = s_expandedCredits.page;
	int offset = elapsed * CREDIT_ROW_HEIGHT / CREDIT_ROW_MS;
	int first = offset > CREDIT_SCREEN_HEIGHT ? (offset - CREDIT_SCREEN_HEIGHT) / CREDIT_ROW_HEIGHT : 0;
	for (int i = first; i < page->count && i < first + CREDIT_VISIBLE_ROWS; i++)
	{
		int y = CREDIT_SCREEN_HEIGHT + i * CREDIT_ROW_HEIGHT - offset;
		int fade = CS_Credits_FadeAmount(y, CREDIT_ROW_HEIGHT, CREDIT_SCREEN_HEIGHT);
		const struct NativeCreditLine *line = &page->lines[i];
		CS_ExpandedCredits_Line(line->text, y, line->heading ? ORANGE : WHITE, fade * 256 / CREDIT_ROW_HEIGHT);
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
	int scroll = page ? ExpandedCredits_ScrollMS(page->count) : 0;
	int handoff = elapsed - CREDIT_LOGO_MS - scroll;
	if (!page || handoff >= CREDIT_HANDOFF_MS || (GAMEPADS->gamepad[0].buttonsTapped & BTN_START))
	{
		thread->flags |= THREAD_FLAG_DEAD;
		CS_Cutscene_StartRetail();
		return;
	}
	if (elapsed < CREDIT_LOGO_MS)
	{
		CS_ExpandedCredits_Logo(ExpandedCredits_Fade(elapsed, CREDIT_LOGO_MS));
	}
	else if (handoff < 0)
	{
		CS_ExpandedCredits_Scroll(elapsed - CREDIT_LOGO_MS);
	}
	else
	{
		int fade = ExpandedCredits_Fade(handoff, CREDIT_HANDOFF_MS);
		CS_ExpandedCredits_Line("Crash Team Racing", 72, ORANGE, fade);
		CS_ExpandedCredits_Line("Original Credits", 100, WHITE, fade);
		CS_ExpandedCredits_Line("1999", 128, WHITE, fade);
	}
}

static bool CS_ExpandedCredits_Start(void)
{
	const struct NativeCredits *page = NativeCredits_Load();
	if (!page)
	{
		return false;
	}
	// The retail camera joins this same bucket on the next tick, after Start is consumed.
	struct Thread *thread = PROC_BirthWithObject(SMALL | CAMERA, CS_ExpandedCredits_Tick, "Expanded Credits", NULL);
	if (!thread)
	{
		NativeCredits_Release();
		return false;
	}
	thread->funcThDestroy = CS_ExpandedCredits_Destroy;
	s_expandedCredits.page = page;
	// Logical PSX pixels are narrower than square pixels on a 4:3 screen.
	struct Icon *logo = &s_expandedCredits.logo;
	logo->texLayout.u1 = logo->texLayout.u3 = CREDIT_LOGO_WIDTH;
	logo->texLayout.v2 = logo->texLayout.v3 = CREDIT_LOGO_HEIGHT;
	logo->texLayout.tpage = 0x100;
	DecalGlobal_RegisterIconTexture(&s_expandedCredits.binding, logo, page->logo);
	return true;
}

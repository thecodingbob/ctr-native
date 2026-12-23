#include <shared/ctr_test.h>
#include <game/233/ExpandedCredits.h>
#include <platform/text/native_credits.c>

static void CheckInvalid(const char *text)
{
	toml_result_t parsed = toml_parse(text, (int)strlen(text));
	struct NativeCredits credits = {0};
	CTR_TEST_CHECK(parsed.ok && !NativeCredits_BuildLines(&credits, parsed.toptab), "invalid section falls back to original credits");
	free(credits.lines);
	toml_free(parsed);
}

int main(void)
{
	CTR_TEST_SECTION("Expanded credits");
	toml_result_t parsed = toml_parse_file_ex(CTR_CREDIT_FILE);
	struct NativeCredits page = {0};
	bool loaded = parsed.ok && NativeCredits_BuildLines(&page, parsed.toptab);
	CTR_TEST_CHECK(loaded, "the shipped credits load");
	if (loaded)
	{
		CTR_TEST_CHECK(page.lines[0].heading && !page.lines[1].heading && !page.lines[2].text && page.lines[3].heading,
		               "section order and blank line before the next heading");
		CTR_TEST_CHECK(strcmp(page.lines[1].text, "TheCodingBob") == 0, "project credit comes first");
		int16_t top = CREDIT_SCREEN_HEIGHT;
		int first = 0;
		int ticks = CREDIT_SCREEN_HEIGHT + page.count * CS_CREDITS_LINE_HEIGHT;
		bool steady = true;
		for (int tick = 1; tick <= ticks; tick++)
		{
			if (CreditsScroll_Advance(&top))
			{
				first++;
			}
			steady &= top - first * CS_CREDITS_LINE_HEIGHT == CREDIT_SCREEN_HEIGHT - tick;
		}
		CTR_TEST_CHECK(steady, "scroll advances one pixel per tick across every row boundary");
		CTR_TEST_CHECK(first == page.count - 1 && CreditsScroll_Advance(&top), "handoff waits for the last row to clear");
	}
	free(page.lines);
	toml_free(parsed);
	CheckInvalid("");
	CheckInvalid("role = []");
	CheckInvalid("role = [1]");
	CheckInvalid("role = ['@Bob']");
	CheckInvalid("role = ['[Bob']");
	CheckInvalid("role = ['Bob^']");
	CheckInvalid("role = ['Bob*']");
	CheckInvalid("role = ['~01Bob']");
	CheckInvalid("'~01role' = ['Bob']");
	CheckInvalid("role = [\"line\\nbreak\"]");
	CTR_TEST_CHECK(CS_Credits_FadeAmount(0, CREDIT_FADE_MS, CREDIT_LOGO_MS) == 0 &&
	               CS_Credits_FadeAmount(CREDIT_FADE_MS, CREDIT_FADE_MS, CREDIT_LOGO_MS) == 256 &&
	               CS_Credits_FadeAmount(CREDIT_LOGO_MS, CREDIT_FADE_MS, CREDIT_LOGO_MS) == 0, "logo fades in and out");
	CTR_TEST_CHECK(CS_Credits_FadeAmount(CREDIT_HANDOFF_MS - CREDIT_FADE_MS / 2, CREDIT_FADE_MS, CREDIT_HANDOFF_MS) == 128,
	               "handoff reaches half brightness halfway through fade-out");
	for (int y = -CS_CREDITS_LINE_HEIGHT; y <= CREDIT_SCREEN_HEIGHT + CS_CREDITS_LINE_HEIGHT; y++)
	{
		int edge = y < CREDIT_SCREEN_HEIGHT / 2 ? y : CREDIT_SCREEN_HEIGHT - y;
		int expected = edge <= 0 ? 0 : edge >= 20 ? 256 : edge * 256 / 20;
		CTR_TEST_CHECK(CS_Credits_FadeAmount(y, CS_CREDITS_LINE_HEIGHT, CREDIT_SCREEN_HEIGHT) == expected,
		               "scroll preserves the original 20-pixel fade at both edges");
	}
	return CtrTest_Summary();
}

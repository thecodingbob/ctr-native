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
		int duration = CREDIT_LOGO_MS + ExpandedCredits_ScrollMS(page.count) + CREDIT_HANDOFF_MS;
		CTR_TEST_CHECK(duration >= 28000 && duration <= 35000, "shipped roll runs for about thirty seconds");
	}
	free(page.lines);
	toml_free(parsed);
	CheckInvalid("");
	CheckInvalid("role = []");
	CheckInvalid("role = [1]");
	CheckInvalid("role = [\"line\\nbreak\"]");
	CTR_TEST_CHECK(ExpandedCredits_Fade(0, CREDIT_LOGO_MS) == 0 &&
	               ExpandedCredits_Fade(CREDIT_FADE_MS, CREDIT_LOGO_MS) == 256 &&
	               ExpandedCredits_Fade(CREDIT_LOGO_MS, CREDIT_LOGO_MS) == 0, "logo fades in and out");
	return CtrTest_Summary();
}

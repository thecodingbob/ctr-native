#include <platform/native_credits.h>
#include <tomlc17.h>
#include <stdlib.h>
#include <string.h>

static bool NativeCredits_ValidText(const char *text, int length)
{
	// No embedded font commands or line breaks in a single scrolling row.
	for (int i = 0; i < length; i++)
	{
		unsigned char c = (unsigned char)text[i];
		if (c < ' ' || c > '~' || strchr("@[^*", c) ||
		    (c == '~' && i + 2 < length && text[i + 1] >= '0' && text[i + 1] <= '9' &&
		     text[i + 2] >= '0' && text[i + 2] <= '9'))
		{
			return false;
		}
	}
	return true;
}

// Borrow strings from the parsed document, inserting one gap between groups.
static bool NativeCredits_BuildLines(struct NativeCredits *credits, toml_datum_t table)
{
	int count = 0;
	for (int i = 0; i < table.u.tab.size; i++)
	{
		toml_datum_t names = table.u.tab.value[i];
		if (!table.u.tab.len[i] || !NativeCredits_ValidText(table.u.tab.key[i], table.u.tab.len[i]) ||
		    names.type != TOML_ARRAY || !names.u.arr.size)
		{
			return false;
		}
		for (int j = 0; j < names.u.arr.size; j++)
		{
			toml_datum_t name = names.u.arr.elem[j];
			if (name.type != TOML_STRING || !NativeCredits_ValidText(name.u.s, name.u.str.len))
			{
				return false;
			}
		}
		count += (i != 0) + 1 + names.u.arr.size;
	}
	if (!count)
	{
		return false;
	}
	struct NativeCreditLine *lines = calloc(count, sizeof(*lines));
	if (!lines)
	{
		return false;
	}
	int row = 0;
	for (int i = 0; i < table.u.tab.size; i++)
	{
		toml_datum_t names = table.u.tab.value[i];
		if (i != 0)
		{
			row++;
		}
		lines[row++] = (struct NativeCreditLine){table.u.tab.key[i], true};
		for (int j = 0; j < names.u.arr.size; j++)
		{
			lines[row++].text = names.u.arr.elem[j].u.s;
		}
	}
	credits->count = count;
	credits->lines = lines;
	return true;
}

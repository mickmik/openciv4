// Checks the texts' markup (apps/oc4core/Text.h): a link whose target is an argument of the text
// ("[LINK=%s1_UnitType]%s2_UnitName[\LINK]", as Caveman2Cosmos writes them) is a whole link.

#include "Text.h"

#include <cstdio>

using namespace oc4::host;

namespace
{
	int failures = 0;

	void check(bool ok, const char* what)
	{
		if (!ok)
		{
			std::printf("FAILED: %s\n", what);
			++failures;
		}
	}
}

int main()
{
	TextManager text;
	text.add("TXT_KEY_RECEIVES", L"Receives a [LINK=%s1_UnitType]%s2_UnitName[\\LINK].", nullptr, nullptr);
	text.add("TXT_KEY_PLAIN", L"Leads to [LINK=TECH_X]%s1[\\LINK] and %d2 more", nullptr, nullptr);
	text.add("TXT_KEY_TWO", L"[LINK=%s1]%s2[\\LINK], [LINK=%s3]%s4[\\LINK]", nullptr, nullptr);
	text.add("TXT_KEY_UNIT_CHASER", L"Chaser", nullptr, nullptr);

	const auto receives = text.get(L"TXT_KEY_RECEIVES", { std::wstring(L"UNIT_CHASER"), std::wstring(L"TXT_KEY_UNIT_CHASER") });
	check(receives == L"Receives a <link=UNIT_CHASER>Chaser</link>.", "a link whose target is an argument");

	const auto plain = text.get(L"TXT_KEY_PLAIN", { std::wstring(L"Trapping"), 3LL });
	check(plain == L"Leads to <link=TECH_X>Trapping</link> and 3 more", "a link with its own target, an argument outside a tag");

	const auto two = text.get(L"TXT_KEY_TWO", { std::wstring(L"A"), std::wstring(L"a"), std::wstring(L"B"), std::wstring(L"b") });
	check(two == L"<link=A>a</link>, <link=B>b</link>", "two links whose targets are arguments");

	const auto bracket = text.formatRaw(L"[%s1 not a tag", { std::wstring(L"x") });
	check(bracket == L"[x not a tag", "a bracket left open is no tag");

	// The bracketed placeholders ("%[s1_CivName]", as mods' messages and the original's German
	// texts write them); a "%" before a tag stays a percent sign.
	text.add("TXT_KEY_SAMPLE", L"The %[s2_Thing] of %[s1_Owner] lost %[d3_amount], %[d4] of %[d5] left", nullptr, nullptr);
	const auto sample = text.get(L"TXT_KEY_SAMPLE", { std::wstring(L"Japan"), std::wstring(L"Warrior"), 12LL, 88LL, 100LL });
	check(sample == L"The Warrior of Japan lost 12, 88 of 100 left", "bracketed placeholders");
	const auto german = text.formatRaw(L"in %[s1]em Gebiet", { std::wstring(L"ihr") });
	check(german == L"in ihrem Gebiet", "a bracketed placeholder before a word");
	text.add("TXT_KEY_PERCENT", L"+%d1%[COLOR_REVERT] and %d2%%[COLOR_REVERT]", nullptr, nullptr);
	const auto percent = text.get(L"TXT_KEY_PERCENT", { 5LL, 7LL });
	check(percent == L"+5%</color> and 7%</color>", "a percent sign before a tag");

	return failures ? 1 : 0;
}

// Finding a small sign in the table (IconTable.h) and drawing it (Icons.h).
#include "Icons.h"

#include "IconTable.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	const Website::FSign* FindSign(std::string_view Name)
	{
		const auto Found = std::ranges::find(Website::Signs, Name, &Website::FSign::Name);
		return Found == Website::Signs.end() ? nullptr : &*Found;
	}
} // namespace

std::vector<std::string_view> Website::IconNames()
{
	std::vector<std::string_view> Names;
	std::ranges::transform(Signs, std::back_inserter(Names), &FSign::Name);
	return Names;
}

bool Website::IsIcon(std::string_view Name)
{
	return FindSign(Name) != nullptr;
}

std::string Website::DrawSignLine(std::string_view Line, bool bFilled, std::string_view Classes)
{
	const std::string_view Pen = bFilled ? R"(fill="currentColor")" : R"(fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round")";
	return std::format(R"(<svg class="{}" viewBox="0 0 24 24" width="24" height="24" {} aria-hidden="true"><path d="{}"/></svg>)", Classes, Pen, Line);
}

std::string Website::DrawIcon(std::string_view Name)
{
	const FSign* const Found = FindSign(Name);
	// The arrow points to where one reads on, which is the left in some languages (StylesheetControls.h).
	return Found != nullptr ? DrawSignLine(Found->Line, false, Name == "arrow" ? "icon ahead" : "icon") : std::string();
}

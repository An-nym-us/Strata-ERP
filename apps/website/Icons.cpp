// The table of the small signs (Icons.h).
#include "Icons.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	struct FSign
	{
		std::string_view Name, Line;
	};

	constexpr auto Signs = std::to_array<FSign>({
		{.Name = "tick", .Line = "M5 13l4 4L19 7"},
		{.Name = "star", .Line = "M12 3l2.7 5.8 6.3.8-4.6 4.4 1.2 6.3L12 17.2l-5.6 3.1 1.2-6.3L3 9.6l6.3-.8z"},
		{.Name = "heart", .Line = "M12 20C5 15 3 11.5 3 8.5a4.5 4.5 0 019-1 4.5 4.5 0 019 1c0 3-2 6.5-9 11.5z"},
		{.Name = "clock", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM12 7v5l3 2"},
		{.Name = "calendar", .Line = "M4 6h16v14H4zM4 10h16M8 3v4M16 3v4"},
		{.Name = "place", .Line = "M12 21c-4.5-5-7-8.5-7-11.5a7 7 0 0114 0c0 3-2.5 6.5-7 11.5zM12 7a2.5 2.5 0 100 5 2.5 2.5 0 000-5z"},
		{.Name = "house", .Line = "M4 11l8-7 8 7v9h-5v-6H9v6H4z"},
		{.Name = "phone", .Line = "M6 3h4l1.5 5L9 10a12 12 0 005 5l2-2.5 5 1.5v4a2 2 0 01-2 2A16 16 0 014 5a2 2 0 012-2z"},
		{.Name = "mail", .Line = "M3 6h18v12H3zM3 7l9 7 9-7"},
		{.Name = "speech", .Line = "M4 5h16v11h-9l-5 4v-4H4z"},
		{.Name = "people", .Line = "M9 5a3 3 0 100 6 3 3 0 000-6zM3 20c0-4 2.5-6 6-6s6 2 6 6M16 5.5a3 3 0 010 5.5M18 14.5c2 .8 3 2.7 3 5.5"},
		{.Name = "person", .Line = "M12 4a4 4 0 100 8 4 4 0 000-8zM4 21c0-4.5 3-7 8-7s8 2.5 8 7"},
		{.Name = "hands", .Line = "M3 12l4-5 5 2 5-2 4 5-4 5-5 3-5-3zM12 9l-3 4 2 1 3-2 3 3"},
		{.Name = "gear", .Line = "M12 9a3 3 0 100 6 3 3 0 000-6zM12 2v4M12 18v4M2 12h4M18 12h4M5 5l2.8 2.8M16.2 16.2L19 19M19 5l-2.8 2.8M7.8 16.2L5 19"},
		{.Name = "wrench", .Line = "M20 7l-4 4-3-3 4-4a5 5 0 00-6.5 6.5L4 17l3 3 6.5-6.5A5 5 0 0020 7z"},
		{.Name = "brush", .Line = "M20 4L10 14M7 13a3 3 0 014 4c-1.5 2.5-5 3-8 3 2-1.5 1-5 4-7z"},
		{.Name = "leaf", .Line = "M5 19C4 10 9 4 20 4c0 11-6 16-15 15zM5 19c3-5 6-8 10-10"},
		{.Name = "sun", .Line = "M12 8a4 4 0 100 8 4 4 0 000-8zM12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2"},
		{.Name = "flash", .Line = "M13 2L5 14h6l-1 8 8-12h-6z"},
		{.Name = "flame", .Line = "M12 3c1 4 6 6 6 11a6 6 0 01-12 0c0-2 1-3.5 2-4.5 0 2 1 3 2 3 1-3-1-5 2-9.5z"},
		{.Name = "shield", .Line = "M12 3l8 3v6c0 5-3.5 8-8 9-4.5-1-8-4-8-9V6zM9 12l2 2 4-4"},
		{.Name = "lock", .Line = "M6 11h12v9H6zM8 11V8a4 4 0 018 0v3"},
		{.Name = "key", .Line = "M8 11a4 4 0 100 8 4 4 0 000-8zM11 12l9-9M16 7l3 3"},
		{.Name = "truck", .Line = "M2 6h12v10H2zM14 9h4l4 4v3h-8M7 16a2 2 0 100 4 2 2 0 000-4zM17 16a2 2 0 100 4 2 2 0 000-4z"},
		{.Name = "box", .Line = "M12 3l8 4v10l-8 4-8-4V7zM4 7l8 4 8-4M12 11v10"},
		{.Name = "basket", .Line = "M4 10h16l-2 10H6zM8 10l3-6M16 10l-3-6"},
		{.Name = "coin", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM15 9c-.5-1.2-1.5-2-3-2-1.8 0-3 1-3 2.5 0 3.5 6 1.5 6 5 0 1.5-1.2 2.5-3 2.5-1.5 0-2.6-.8-3-2M12 5v2M12 17v2"},
		{.Name = "tag", .Line = "M3 12V4h8l10 10-8 8zM7.5 8h.01"},
		{.Name = "gift", .Line = "M4 11h16v10H4zM3 7h18v4H3zM12 7v14M12 7C9 7 7 6 7 4.5S10 3 12 7zM12 7c3 0 5-1 5-2.5S14 3 12 7z"},
		{.Name = "cup", .Line = "M5 8h12v7a5 5 0 01-5 5h-2a5 5 0 01-5-5zM17 10h2a2 2 0 010 5h-2M8 2v3M12 2v3"},
		{.Name = "camera", .Line = "M3 7h4l2-3h6l2 3h4v13H3zM12 9.5a4 4 0 100 8 4 4 0 000-8z"},
		{.Name = "book", .Line = "M4 4h7a2 2 0 011 2 2 2 0 011-2h7v15h-7a1 1 0 00-1 1 1 1 0 00-1-1H4zM12 6v14"},
		{.Name = "chart", .Line = "M4 4v16h16M8 16v-4M12 16V8M16 16v-6"},
		{.Name = "music", .Line = "M9 18V5l11-2v13M6 15.5a3 3 0 100 5 3 3 0 003-2.5 3 3 0 00-3-2.5zM17 13.5a3 3 0 103 2.5 3 3 0 00-3-2.5z"},
		{.Name = "globe", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM3 12h18M12 3c5 5 5 13 0 18M12 3c-5 5-5 13 0 18"},
		{.Name = "question", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM9.5 9.5a2.5 2.5 0 114 2c-1 .7-1.5 1.2-1.5 2.5M12 17h.01"},
	});

	const FSign* FindSign(std::string_view Name)
	{
		const auto Found = std::ranges::find(Signs, Name, &FSign::Name);
		return Found == Signs.end() ? nullptr : &*Found;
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

std::string Website::DrawIcon(std::string_view Name)
{
	const FSign* const Found = FindSign(Name);
	return (Found != nullptr) ? std::format(R"(<svg class="icon" viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="{}"/></svg>)", Found->Line) : std::string();
}

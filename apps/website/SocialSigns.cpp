// The table of the signs for places elsewhere (SocialSigns.h).
#include "SocialSigns.h"

#include "Icons.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace
{
	struct FSocialSign
	{
		std::string_view Place, Line;
		bool bFilled = false; // else it is drawn along its line
	};

	// These are marks of others. We draw them plainly, in the colour of the words, and they stand only for a link to the owner's own
	// page there, or for sharing this one there.
	constexpr auto Marks = std::to_array<FSocialSign>({
		{.Place = "Facebook", .Line = "M14 21v-8h3l.5-3.5H14v-2C14 6.5 14.5 6 15.5 6h2V3h-3c-2.5 0-4 1.7-4 4v2.5h-3V13h3v8z", .bFilled = true},
		{.Place = "Instagram", .Line = "M8.5 3.5h7a5 5 0 015 5v7a5 5 0 01-5 5h-7a5 5 0 01-5-5v-7a5 5 0 015-5zM12 8a4 4 0 100 8 4 4 0 000-8zM17 7h.01"},
		{.Place = "LinkedIn", .Line = "M5.5 3a2 2 0 100 4 2 2 0 000-4zM3.7 9h3.6v12H3.7zM10 9h3.5v1.7c.7-1.2 2-2 3.7-2 2.8 0 4 1.8 4 5V21h-3.7v-6.5c0-1.5-.5-2.3-1.7-2.3s-2.1.8-2.1 2.3V21H10z", .bFilled = true},
		{.Place = "Mastodon", .Line = "M16 20.5c-6 1.5-12 .5-12-8.5 0-5 0-9 8-9s8.5 4 8.5 8.5c0 4.5-2.5 6-11 5M8 13.5V9.2a2 2 0 014 0V12 9.2a2 2 0 014 0v4.3"},
		{.Place = "Pinterest", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM9.7 20.5L12.3 10M9 13.3c-1.5-2.5 0-6 3.5-6s5 3 3.7 5.7c-1.2 2.6-4 2.7-5.2 1.2"},
		{.Place = "TikTok", .Line = "M14 3v12.5a4.5 4.5 0 11-4.5-4.5M14 3c.3 3.2 2.2 5 5.5 5.3"},
		{.Place = "WhatsApp", .Line = "M3.5 20.5l1.3-4.3A8.7 8.7 0 117.9 19.3zM9 8.2c-1 3 3.5 7.7 6.7 6.8M9 8.2l1.3 2M15.7 15l-2-1.3"},
		{.Place = "X", .Line = "M4 4h4l12 16h-4zM19.5 4l-7 7.7M11 13.3L4.5 20"},
		{.Place = "YouTube", .Line = "M6 5.5h12a3.5 3.5 0 013.5 3.5v6a3.5 3.5 0 01-3.5 3.5H6A3.5 3.5 0 012.5 15V9A3.5 3.5 0 016 5.5zM10 9v6l5-3z"},
		{.Place = "Bluesky", .Line = "M12 11C10.8 8.5 7.5 5 5 4 3.5 3.5 2.7 4.2 2.7 6c0 1.5.6 5 1 6 .8 2 3 2.5 5 2.2-3.5.6-4.5 2.3-2.5 4.3 3 3 5-1 5.8-3 .8 2 2.8 6 5.8 3 2-2 1-3.7-2.5-4.3 2 .3 4.2-.2 5-2.2.4-1 1-4.5 1-6 0-1.8-.8-2.5-2.3-2-2.5 1-5.8 4.5-7 7z", .bFilled = true},
		{.Place = "Discord", .Line = "M9 5.5c-1.5.3-3 .8-4.2 1.5-2 3.5-2.6 7-2.3 10.5 1.5 1.2 3 2 4.8 2.5l1.2-2.2M15 5.5c1.5.3 3 .8 4.2 1.5 2 3.5 2.6 7 2.3 10.5-1.5 1.2-3 2-4.8 2.5l-1.2-2.2M6.5 16.8c3.5 1.7 7.5 1.7 11 0M7.5 7.8c3-1 6-1 9 0M9 12.5v.5M15 12.5v.5"},
		{.Place = "GitHub", .Line = "M9.5 21v-3.5c0-1 .2-1.6.6-2C7.1 15.1 5 13.9 5 10c0-1.3.5-2.5 1.3-3.4-.3-1-.2-2 .2-3.1 1.2 0 2.5.5 3.5 1.3a11 11 0 014 0c1-.8 2.3-1.3 3.5-1.3.4 1.1.5 2.1.2 3.1.8.9 1.3 2.1 1.3 3.4 0 3.9-2.1 5.1-5.1 5.5.4.4.6 1 .6 2V21M9.5 18.5c-2.5.7-4-.2-5-2.5"},
		{.Place = "Reddit", .Line = "M12 9.5c5 0 9 2.3 9 5.7S17 21 12 21s-9-2.3-9-5.8 4-5.7 9-5.7zM12 9.5V6c0-1.5.8-2 2-1.9l2.7.4M9 14v.5M15 14v.5M8.5 17.3c2 1.3 5 1.3 7 0M4.3 11.8a2 2 0 112.7-1.8M19.7 11.8A2 2 0 1017 10M18 3.7a1.1 1.1 0 100 2.2 1.1 1.1 0 000-2.2z"},
		{.Place = "Snapchat", .Line = "M12 3C9 3 7 5 7 8v2.5c-.8.3-1.7-.2-2.3 0 .2 1.3 1.8 1.2 2 2C6 15 4.5 16.2 3 16.7c.3 1.2 2 1 3 1.5.3.5.2 1.2.6 1.3 2 0 3-.3 5.4 1.5 2.4-1.8 3.4-1.5 5.4-1.5.4-.1.3-.8.6-1.3 1-.5 2.7-.3 3-1.5-1.5-.5-3-1.7-3.7-4.2.2-.8 1.8-.7 2-2-.6-.2-1.5.3-2.3 0V8c0-3-2-5-5-5z"},
		{.Place = "Telegram", .Line = "M21 4L2.5 11.5l6 2L18 7l-7 8v5l3-3.3 4 2.8z"},
		{.Place = "Threads", .Line = "M17.5 8C16.7 5 14.7 3.5 12 3.5 8 3.5 5.7 6.5 5.7 12S8 20.5 12 20.5c3.3 0 6-1.8 6-4.7 0-2.4-2.2-4-5.5-4-2.2 0-3.7 1-3.7 2.5S10 16.7 11.7 16.7c2.7 0 3.4-2 3.4-4.2 0-2.6-1.2-3.9-3-3.9-1.3 0-2.2.5-2.7 1.4"},
		{.Place = "Vimeo", .Line = "M2.8 8.2c1.5-1.4 3.5-3.3 5-3.4 1.7-.2 2.7 1 3.1 3.5.4 2.7 1 6 1.6 6 .5 0 2-2.3 2.1-3.4.1-1-.4-1.4-1.8-.9.7-2.7 2.3-4.7 4.9-4.7 2.4 0 3.5 1.3 3.3 3.7C20.7 13 14.5 20 11 20c-2.6 0-3.2-3.5-4.5-9-.3-1.4-.9-1.8-2.2-.9z", .bFilled = true},
		{.Place = "Xing", .Line = "M4.5 7H8l2 3.5L7 15.5H3.5l3-5zM16.5 3h3.7l-6.2 11 4 7h-3.7l-4-7z", .bFilled = true},
	});
} // namespace

std::string Website::DrawSocialSign(std::string_view Place)
{
	const auto Found = std::ranges::find(Marks, Place, &FSocialSign::Place);
	return Found == Marks.end() ? DrawIcon("globe") : DrawSignLine(Found->Line, Found->bFilled);
}

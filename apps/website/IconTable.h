// The table of the small signs (Icons.h): the name of each and the one line it is drawn with, on a field of 24 by 24, 1.8 wide with
// round ends. They are drawn by us, none after a sign of somebody else's.
#pragma once

#include <array>
#include <string_view>

namespace Website
{
	struct FSign
	{
		std::string_view Name, Line;
	};

	// A page keeps the name of its sign. So none is ever taken away or renamed, only drawn better. What each is called for people, and by
	// what else it is found, says editor/src/search-words.js.
	inline constexpr auto Signs = std::to_array<FSign>({
		// The first ones.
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

		// Everyday.
		{.Name = "cross", .Line = "M6 6l12 12M18 6L6 18"},
		{.Name = "plus", .Line = "M12 5v14M5 12h14"},
		{.Name = "minus", .Line = "M5 12h14"},
		{.Name = "info", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM12 11v6M12 7.5h.01"},
		{.Name = "warning", .Line = "M12 4L2.8 20h18.4zM12 10v4.5M12 17.3h.01"},
		{.Name = "bell", .Line = "M4 18c1.5-1.5 2-3 2-7a6 6 0 0112 0c0 4 .5 5.5 2 7zM10 21h4M12 5V3"},
		{.Name = "pin", .Line = "M8 3h8M9.5 3l.5 6.5L6 14h12l-4-4.5.5-6.5M12 14v7"},
		{.Name = "flag", .Line = "M5 21V4c5-2 8 2.5 14 .5V14c-6 2-9-2.5-14-.5"},
		{.Name = "bookmark", .Line = "M6 3h12v18l-6-5-6 5z"},
		{.Name = "search", .Line = "M10.5 4a6.5 6.5 0 100 13 6.5 6.5 0 000-13zM15.5 15.5L21 21"},
		{.Name = "eye", .Line = "M2 12c3-5 6-7 10-7s7 2 10 7c-3 5-6 7-10 7s-7-2-10-7zM12 9a3 3 0 100 6 3 3 0 000-6z"},
		{.Name = "arrow", .Line = "M4 12h16M14 6l6 6-6 6"},
		{.Name = "link", .Line = "M10 8H7a4 4 0 000 8h3M14 8h3a4 4 0 010 8h-3M8.5 12h7"},
		{.Name = "quote", .Line = "M10 7c-3.5.5-5.5 3-5.5 6.5V17H10v-4.5H5M19.5 7c-3.5.5-5.5 3-5.5 6.5V17h5.5v-4.5h-5"},
		{.Name = "smile", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM8 14c1 2 2.4 3 4 3s3-1 4-3M9 9.5h.01M15 9.5h.01"},
		{.Name = "thumb", .Line = "M3 11h4v9H3zM7 11l4-8c2 0 3 1.3 2.6 3.2L13 9h6a2 2 0 012 2.4l-1.4 7A2 2 0 0117.6 20H7"},

		// People and talking.
		{.Name = "child", .Line = "M12 3a3 3 0 100 6 3 3 0 000-6zM5.5 9l6.5 4 6.5-4M12 13v3M8 21l4-5 4 5"},
		{.Name = "baby", .Line = "M4 11h16c0 4-3 6-6 6h-4c-3 0-6-2-6-6zM12 11V4a8 7 0 018 7M4 11L3 7M8 18a1.5 1.5 0 100 3 1.5 1.5 0 000-3zM16 18a1.5 1.5 0 100 3 1.5 1.5 0 000-3z"},
		{.Name = "headset", .Line = "M4 14v-2a8 8 0 0116 0v2M4 13h3.5v6H6a2 2 0 01-2-2zM20 13h-3.5v6H18a2 2 0 002-2zM18 19c0 2-2 2.5-5 2.5"},
		{.Name = "letter", .Line = "M3 10l9-7 9 7v11H3zM3 10l9 6 9-6"},
		{.Name = "megaphone", .Line = "M4 10v5h4l10 5V5L8 10zM8 15l1 5.5h3L11 16.5M21 10.5v4"},
		{.Name = "medal", .Line = "M12 9a6 6 0 100 12 6 6 0 000-12zM8.5 10L5 3h4.5L12 8l2.5-5H19l-3.5 7M10.8 13.5l1.5-1.2V18"},
		{.Name = "crown", .Line = "M3 8l4.5 4L12 5l4.5 7L21 8l-2 11H5zM5 15.5h14"},

		// Places and time.
		{.Name = "map", .Line = "M3 6l6-2 6 2 6-2v14l-6 2-6-2-6 2zM9 4v14M15 6v14"},
		{.Name = "compass", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM15.5 8.5l-2 5-5 2 2-5z"},
		{.Name = "signpost", .Line = "M5 5h11l3 2.5-3 2.5H5zM19 12H8l-3 2.5L8 17h11zM12 3v2M12 10v2M12 17v4"},
		{.Name = "door", .Line = "M6 21V3h12v18M3 21h18M14.5 12v1"},
		{.Name = "shop", .Line = "M4.5 12v9h15v-9M3 9l2-5h14l2 5a3 3 0 01-6 0 3 3 0 01-6 0 3 3 0 01-6 0zM10 21v-5h4v5"},
		{.Name = "factory", .Line = "M3 20v-9l5.5 4v-4l5.5 4 1-11h4l2 16zM8 17h.01M12 17h.01M16 17h.01"},
		{.Name = "office", .Line = "M5 21V3h14v18M3 21h18M9 7h1M14 7h1M9 11h1M14 11h1M10 21v-5h4v5"},
		{.Name = "school", .Line = "M2 9l10-5 10 5-10 5zM6 11.5V16c3 3 9 3 12 0v-4.5M22 9v6"},
		{.Name = "church", .Line = "M12 2v5M10 4h4M6 21v-8l6-6 6 6v8zM10 21v-4a2 2 0 014 0v4"},
		{.Name = "bridge", .Line = "M2 15h20M7 5v15M17 5v15M2 12c3 0 5-4 5-7 1 5 3 7 5 7s4-2 5-7c0 3 2 7 5 7M12 12v3"},
		{.Name = "hourglass", .Line = "M6 3h12M6 21h12M7 3c0 5 5 6 5 9s-5 4-5 9M17 3c0 5-5 6-5 9s5 4 5 9M10 18h4"},
		{.Name = "stopwatch", .Line = "M12 6.5a7.5 7.5 0 100 15 7.5 7.5 0 000-15zM12 14v-4M10 3h4M12 3v3.5M18 7l1.5-1.5"},
		{.Name = "castle", .Line = "M4 21V5h3v2.5h3V5h4v2.5h3V5h3v16zM4 11h16M10 21v-4a2 2 0 014 0v4"},

		// Trade and tools.
		{.Name = "hammer", .Line = "M4 4h10c3 0 5 1.5 6 4.5h-6V10H4zM8 10v11h3.5V10"},
		{.Name = "screwdriver", .Line = "M18.5 3l2.5 2.5-5.5 6-3-3zM14 10l-8 8M4.8 16.8l2.4 2.4L4 21l-1-1z"},
		{.Name = "saw", .Line = "M9 6l12 5v3l-2 2-2-2-2 2-2-2-2 2-2-2M9 6H4a1 1 0 00-1 1v8a3 3 0 003 3h3zM6 10v4"},
		{.Name = "ruler", .Line = "M3 16L16 3l5 5L8 21zM7 12l2 2M10 9l3 3M13 6l2 2"},
		{.Name = "pencil", .Line = "M4 20l1-5L16 4l4 4L9 19zM13.5 6.5l4 4"},
		{.Name = "roller", .Line = "M4 4h13v5H4zM17 6.5h4V12h-9v3M10.5 15h3v6h-3z"},
		{.Name = "bucket", .Line = "M4 9c0-1.5 3.6-2.5 8-2.5s8 1 8 2.5-3.6 2.5-8 2.5S4 10.5 4 9zM4 9l2 11c2 1.5 10 1.5 12 0l2-11C19 1 5 1 4 9"},
		{.Name = "ladder", .Line = "M7 3v18M17 3v18M7 7h10M7 12h10M7 17h10"},
		{.Name = "helmet", .Line = "M4 17a8 8 0 0116 0M2.5 17h19v3h-19zM10 13V6h4v7"},
		{.Name = "drill", .Line = "M3 4h11v6H3zM14 5.5h3v3h-3M17 7h5M5 10l1 7h4.5l-1-7M4.5 17h7.5v4H4.5z"},
		{.Name = "scissors", .Line = "M6 4a2.5 2.5 0 100 5 2.5 2.5 0 000-5zM6 15a2.5 2.5 0 100 5 2.5 2.5 0 000-5zM8 8l12 10M8 16L20 6"},
		{.Name = "needle", .Line = "M3.5 20.5L15.5 7.5c.3-2.5 2-4.3 5-4.5 0 3-2 4.7-5 4.5zM18.5 5.5c3.5 2.5 2.5 6-.5 7s-4.5 2.5-3 4.5 1 4-2.5 4"},
		{.Name = "tap", .Line = "M4 9.5h9a5 5 0 015 5V16h-4v-1.5a1 1 0 00-1-1H4zM4 7.5v8M9 9.5V5M5.5 5h7M16 19v2"},
		{.Name = "plug", .Line = "M9 3v5M15 3v5M6 8h12v4a6 6 0 01-12 0zM12 18v4"},
		{.Name = "bulb", .Line = "M9 17c0-2.5-3-3.5-3-8a6 6 0 0112 0c0 4.5-3 5.5-3 8zM10 20.5h4M10 10.5l2 2 2-2M12 12.5V17"},
		{.Name = "battery", .Line = "M3 7h15v10H3zM21 10.5v3M7 10v4M10.5 10v4M14 10v4"},
		{.Name = "toolbox", .Line = "M3 9h18v11H3zM8 9V5h8v4M3 14h7M14 14h7M10 12.5h4v3h-4z"},

		// Shop and money.
		{.Name = "card", .Line = "M3 5h18v14H3zM3 8.5h18M3 11h18M7 15.5h4"},
		{.Name = "wallet", .Line = "M20 9H5a2 2 0 010-4h12v4M3 7v11a2 2 0 002 2h15V9M20 12.5h-4a2 2 0 000 4h4"},
		{.Name = "receipt", .Line = "M5 3v18l2.3-2 2.4 2 2.3-2 2.3 2 2.4-2L19 21V3zM9 8h6M9 12h6"},
		{.Name = "percent", .Line = "M18.5 5.5l-13 13M7 4.5a2.5 2.5 0 100 5 2.5 2.5 0 000-5zM17 14.5a2.5 2.5 0 100 5 2.5 2.5 0 000-5z"},
		{.Name = "scales", .Line = "M12 3v18M8 21h8M5 6.5h14M5 6.5L2.2 14a3 3 0 005.6 0zM2.2 14h5.6M19 6.5L16.2 14a3 3 0 005.6 0zM16.2 14h5.6"},
		{.Name = "bag", .Line = "M5 8h14l1 13H4zM9 11V7a3 3 0 016 0v4"},
		{.Name = "bank", .Line = "M3 9l9-6 9 6zM6 9v8M10 9v8M14 9v8M18 9v8M4 17h16M3 20.5h18"},
		{.Name = "safe", .Line = "M3 4h18v15H3zM6 19v2M18 19v2M6.5 8v2M6.5 13v2M13.5 8a3.5 3.5 0 100 7 3.5 3.5 0 000-7zM13.5 11.5l2-2"},
		{.Name = "document", .Line = "M5 3h9l5 5v13H5zM14 3v5h5M9 13h6M9 17h6"},
		{.Name = "folder", .Line = "M3 5h6l2 3h10v12H3z"},
		{.Name = "clipboard", .Line = "M8 5H5v16h14V5h-3M8 3h8v4H8zM8.5 14l2.5 2.5 4.5-5"},
		{.Name = "stamp", .Line = "M9.5 13c0-2-1.5-3-1.5-5a4 4 0 018 0c0 2-1.5 3-1.5 5M4 13h16v4.5H4zM5 21h14"},

		// Eating and drinking.
		{.Name = "cutlery", .Line = "M5 3v5a3 3 0 006 0V3M8 3v18M18 21V3c-3 2-4 6-3.5 11H18"},
		{.Name = "pot", .Line = "M4 11h16v7a2 2 0 01-2 2H6a2 2 0 01-2-2zM2 14h2M20 14h2M4 11c0-3 3-4.5 8-4.5s8 1.5 8 4.5M12 6.5V4"},
		{.Name = "bread", .Line = "M3 13c0-4 3-6.5 9-6.5s9 2.5 9 6.5-1 5-3 5H6c-2 0-3-1-3-5zM7.5 8l2 4M12 7.5l2 4M16.3 8.5l1.7 3.5"},
		{.Name = "apple", .Line = "M12 8c-2-1.5-7-1.5-7 4.5C5 17 8 21 10 21c1 0 1.3-.5 2-.5s1 .5 2 .5c2 0 5-4 5-8.5 0-6-5-6-7-4.5zM12 8c0-2.5 1-4 3-5"},
		{.Name = "carrot", .Line = "M3.5 20.5C5 14 8 9 11 8.5c3-.5 5 1.5 4.5 4.5-.5 3-5.5 6-12 7.5zM14 10c0-3 .5-5 2-7M14 10l6-6M14 10c3 0 5-.5 7-2M8.5 13l2 2"},
		{.Name = "fish", .Line = "M3 12c3-7 11-7 14 0-3 7-11 7-14 0zM17 12l4-4v8zM7.5 10.5h.01"},
		{.Name = "egg", .Line = "M6 13c0-5 3-10 6-10s6 5 6 10M4 13h16c0 3.5-3 5.5-6 5.5h-4c-3 0-6-2-6-5.5zM8 21.5h8M12 18.5v3"},
		{.Name = "cake", .Line = "M4 12h16v9H4zM4 16c2.7 2 2.7 2 5.3 0 2.7 2 2.7 2 5.4 0 2.6 2 2.6 2 5.3 0M12 12V9M12 3c2 2.5 1 3.5 0 3.5s-2-1 0-3.5z"},
		{.Name = "pizza", .Line = "M3 6c6-3 12-3 18 0l-9 15zM4.7 8.8c5-2.3 9.6-2.3 14.6 0M10 12.5h.01M13.8 11.8h.01M12 16h.01"},
		{.Name = "glass", .Line = "M7 3h10l.5 5a5.5 5.5 0 01-11 0zM12 13.5V21M8 21h8M6.5 8h11"},
		{.Name = "bottle", .Line = "M10 3h4v5l2.5 3v10h-9V11L10 8zM7.5 13.5h9M7.5 18h9"},
		{.Name = "mug", .Line = "M5 9h11v12H5zM16 11.5h3.5V18H16M5 9a2.5 2.5 0 012-4.5 4 4 0 017 0A2.5 2.5 0 0116 9M9 13v4M12 13v4"},
		{.Name = "icecream", .Line = "M5.5 11a6.5 6.5 0 0113 0zM7.5 11L12 21.5 16.5 11M10 16.5l3.8-5.5"},
		{.Name = "chefhat", .Line = "M7 14a4.5 4.5 0 01-.5-8.5 6 6 0 0111 0A4.5 4.5 0 0117 14v7H7zM7 17.5h10"},

		// On the way.
		{.Name = "car", .Line = "M5 17H3v-5l3-1 2-5h7l4 5 2 1v5h-2M9 17h6M6 11h13M12 6v5M7 15a2 2 0 100 4 2 2 0 000-4zM17 15a2 2 0 100 4 2 2 0 000-4z"},
		{.Name = "bus", .Line = "M5.5 18H3V5h18v13h-2.5M9.5 18h5M3 11h18M9 5v6M15 5v6M7.5 16a2 2 0 100 4 2 2 0 000-4zM16.5 16a2 2 0 100 4 2 2 0 000-4z"},
		{.Name = "train", .Line = "M6 5a2 2 0 012-2h8a2 2 0 012 2v11a2 2 0 01-2 2H8a2 2 0 01-2-2zM6 11h12M9 14.5h.01M15 14.5h.01M8.5 18L6 21.5M15.5 18l2.5 3.5"},
		{.Name = "plane", .Line = "M21 3c-1.5-1-3 0-4.5 1.5L13 8 5 5.5 3.5 7l6.5 4-3.5 3.5L4 14l-1 1 3.5 2 2 3.5 1-1L9 17l3.5-3 4 6.5L18 19l-2.5-8L19 7.5C20.5 6 22 4.5 21 3z"},
		{.Name = "ship", .Line = "M3 14h18l-2.5 6H5.5zM6 14V9.5h9l2.5 4.5M9 9.5V5h3.5v4.5"},
		{.Name = "bicycle", .Line = "M6 12a4 4 0 100 8 4 4 0 000-8zM18 12a4 4 0 100 8 4 4 0 000-8zM6 16l3.5-7H15l3 7M9.5 9l3 7H6M12.5 16L15 9l-.8-3H17M8 7h3M9.5 9V7"},
		{.Name = "scooter", .Line = "M5.5 15.5a2.5 2.5 0 100 5 2.5 2.5 0 000-5zM18.5 15.5a2.5 2.5 0 100 5 2.5 2.5 0 000-5zM8 18h5c0-4 1.5-6 4-6.5L15.5 5H12M17 11.5l1.5 4M3 14c0-2 1.5-3 3.5-3H11l1.5 3.5M5.5 8.5H11"},
		{.Name = "suitcase", .Line = "M3 8h18v12H3zM9 8V4h6v4M7.5 8v12M16.5 8v12"},
		{.Name = "bed", .Line = "M3 5v15M3 17h18v3M21 17v-3a3 3 0 00-3-3H3M6 11V8.5h5V11"},
		{.Name = "tent", .Line = "M12 5L2.5 20h19zM12 5l-1.3-2M12 5l1.3-2M12 12l-4 8M12 12l4 8"},
		{.Name = "mountain", .Line = "M2 20L9 5l4.5 8.5L16 10l6 10zM6.7 10l2.3 1.5L11.5 10"},
		{.Name = "anchor", .Line = "M12 3a2 2 0 100 4 2 2 0 000-4zM12 7v14M8.5 10.5h7M4 13c0 5 3.5 8 8 8s8-3 8-8M2.3 15.5L4 13l2.5 1.5M21.7 15.5L20 13l-2.5 1.5"},
		{.Name = "fuel", .Line = "M4 21V4h9v17M2.5 21h12M6.5 7h4v4h-4zM13 12.5h2.5V17a1.8 1.8 0 003.5 0V9l-3.5-3.5"},
		{.Name = "parking", .Line = "M4 4h16v16H4zM10 17V7h3a3 3 0 010 6h-3"},
		{.Name = "wheel", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM12 6.5a5.5 5.5 0 100 11 5.5 5.5 0 000-11zM12 12L12 6.5M12 12L17.23 10.3M12 12L15.23 16.45M12 12L8.77 16.45M12 12L6.77 10.3"},

		// Nature and weather.
		{.Name = "tree", .Line = "M8 16a4.5 4.5 0 01-2.5-8A6.5 6.5 0 0112 3a6.5 6.5 0 016.5 5A4.5 4.5 0 0116 16zM12 21V11M12 15l3-2.5"},
		{.Name = "flower", .Line = "M9.47 4.72A2.9 2.9 0 0114.53 4.72A2.9 2.9 0 0116.09 9.53A2.9 2.9 0 0112 12.5A2.9 2.9 0 017.91 9.53A2.9 2.9 0 019.47 4.72zM12 6.7a1.5 1.5 0 100 3 1.5 1.5 0 000-3zM12 14.5v7M12 21c.3-3 2.5-4.5 6.5-4.5-.3 3-2.5 4.5-6.5 4.5z"},
		{.Name = "sprout", .Line = "M12 21v-8M12 13c.5-4-2.5-6-8-6 0 4.5 3 6.5 8 6zM12 11c0-4 3-6.5 8-6.5 0 5-3 7-8 6.5z"},
		{.Name = "drop", .Line = "M12 3c4 5 6.5 8 6.5 11.5a6.5 6.5 0 01-13 0C5.5 11 8 8 12 3zM9 15a3 3 0 003 3"},
		{.Name = "cloud", .Line = "M7 19a4.5 4.5 0 01-.5-9 6 6 0 0111.5 1 4 4 0 01-.5 8z"},
		{.Name = "snow", .Line = "M19.79 16.5L4.21 7.5M12 21L12 3M4.21 16.5L19.79 7.5M17.35 17.95L16.33 14.5L19.83 13.66M9.53 19.61L12 17L14.47 19.61M4.17 13.66L7.67 14.5L6.65 17.95M6.65 6.05L7.67 9.5L4.17 10.34M14.47 4.39L12 7L9.53 4.39M19.83 10.34L16.33 9.5L17.35 6.05"},
		{.Name = "moon", .Line = "M20 14.5A8.5 8.5 0 019.5 4 8.5 8.5 0 1020 14.5z"},
		{.Name = "waves", .Line = "M2 8c2.5 0 2.5-2 5-2s2.5 2 5 2 2.5-2 5-2 2.5 2 5 2M2 13c2.5 0 2.5-2 5-2s2.5 2 5 2 2.5-2 5-2 2.5 2 5 2M2 18c2.5 0 2.5-2 5-2s2.5 2 5 2 2.5-2 5-2 2.5 2 5 2"},
		{.Name = "paw", .Line = "M12 12c-2.5 0-5 3-5 5.5 0 2 1.5 2.5 2.5 2.5h5c1 0 2.5-.5 2.5-2.5C17 15 14.5 12 12 12zM9 4.7a1.8 1.8 0 100 3.6 1.8 1.8 0 000-3.6zM15 4.7a1.8 1.8 0 100 3.6 1.8 1.8 0 000-3.6zM5 9.3a1.7 1.7 0 100 3.4 1.7 1.7 0 000-3.4zM19 9.3a1.7 1.7 0 100 3.4 1.7 1.7 0 000-3.4z"},
		{.Name = "bird", .Line = "M21.5 8.5l-3-1.5A4.5 4.5 0 0010 9c0 2-3 4.5-7 8 6 3.5 15.5 1.5 15.5-7zM14.5 8h.01M8 14c3 1.5 6 .5 7-2M11 19v2M14 18.3V21"},

		// Health, sport, free time.
		{.Name = "stethoscope", .Line = "M6 3H4v5a5 5 0 0010 0V3h-2M9 13v3a5 5 0 0010 0v-2M19 10a2 2 0 100 4 2 2 0 000-4z"},
		{.Name = "pill", .Line = "M4.5 12.5l8-8a4.95 4.95 0 017 7l-8 8a4.95 4.95 0 01-7-7zM8.5 8.5l7 7"},
		{.Name = "tooth", .Line = "M12 6c-2-1.5-3.5-2-5-2-2 0-3 2-3 4.5 0 4.5 2.5 5.5 3 12h2c.7-3 1-5.5 3-5.5s2.3 2.5 3 5.5h2c.5-6.5 3-7.5 3-12C20 6 19 4 17 4c-1.5 0-3 .5-5 2z"},
		{.Name = "firstaid", .Line = "M3 7h18v13H3zM8 7V4h8v3M12 10.5v6M9 13.5h6"},
		{.Name = "heartbeat", .Line = "M12 20C5 15 3 11.5 3 8.5a4.5 4.5 0 019-1 4.5 4.5 0 019 1c0 3-2 6.5-9 11.5zM6.5 11.5h3l1.5-2.5 2 5 1.5-2.5h3"},
		{.Name = "ball", .Line = "M12 3a9 9 0 100 18 9 9 0 000-18zM12 8l3.8 2.8-1.5 4.4H9.7l-1.5-4.4zM12 8V3M15.8 10.8l4.8-1.6M14.3 15.2l3 4.1M9.7 15.2l-3 4.1M8.2 10.8L3.4 9.2"},
		{.Name = "dumbbell", .Line = "M6.5 6v12M3.2 8.5v7M17.5 6v12M20.8 8.5v7M6.5 12h11"},
		{.Name = "bath", .Line = "M3 12h18v2a5 5 0 01-5 5H8a5 5 0 01-5-5zM7 19l-1 2M17 19l1 2M5.5 12V5.5a2.5 2.5 0 015 0M9 7h3"},
		{.Name = "trophy", .Line = "M7 4h10v6a5 5 0 01-10 0zM7 6H3.5c0 3.5 1.5 5 3.7 5M17 6h3.5c0 3.5-1.5 5-3.7 5M12 15v3.5M8 21c0-1.5 1.5-2.5 4-2.5s4 1 4 2.5z"},
		{.Name = "dice", .Line = "M4 4h16v16H4zM8 8.3h.6M8.3 8v.6M15.4 8.3h.6M15.7 8v.6M11.7 12h.6M12 11.7v.6M8 15.7h.6M8.3 15.4v.6M15.4 15.7h.6M15.7 15.4v.6"},
		{.Name = "ticket", .Line = "M3 6h18v4a2 2 0 000 4v4H3v-4a2 2 0 000-4zM14.5 6v2M14.5 11v2M14.5 16v2"},
		{.Name = "microphone", .Line = "M9 6a3 3 0 016 0v5a3 3 0 01-6 0zM5.5 11a6.5 6.5 0 0013 0M12 17.5V21M8.5 21h7"},
		{.Name = "film", .Line = "M3 10h18v10H3zM3 10l-.7-3.5L20 3l.7 3.5zM7.5 5.5l2.5 3M13 4.4l2.5 3"},
		{.Name = "palette", .Line = "M12 3a9 9 0 000 18c1.5 0 2-1 1.5-2.2-.7-1.6.5-2.8 2-2.8H18c2 0 3-1.5 3-4 0-5-4-9-9-9zM7.5 12.5h.01M9 8h.01M14 7h.01M17.5 10.5h.01"},

		// Computers.
		{.Name = "computer", .Line = "M5 5h14v11H5zM5 16l-2.5 3.5h19L19 16"},
		{.Name = "mobile", .Line = "M7 5a2 2 0 012-2h6a2 2 0 012 2v14a2 2 0 01-2 2H9a2 2 0 01-2-2zM11 18h2"},
		{.Name = "wifi", .Line = "M2.5 9.5a13.5 13.5 0 0119 0M5.8 13a8.8 8.8 0 0112.4 0M9 16.3a4.3 4.3 0 016 0M12 19.7h.01"},
		{.Name = "printer", .Line = "M7 9V3h10v6M7 18H3V9h18v9h-4M7 14h10v7H7z"},
		{.Name = "download", .Line = "M12 3v12M7 10l5 5 5-5M4 18v3h16v-3"},
		{.Name = "chip", .Line = "M7 7h10v10H7zM10 3v4M14 3v4M10 17v4M14 17v4M3 10h4M3 14h4M17 10h4M17 14h4"},
		{.Name = "rocket", .Line = "M12 2.5c3.5 3 4.5 6 4.5 9.5L15 17H9l-1.5-5c0-3.5 1-6.5 4.5-9.5zM7.5 12l-3 3.5V19L9 17M16.5 12l3 3.5V19L15 17M10.5 19.5L12 22l1.5-2.5M12 7.7a1.8 1.8 0 100 3.6 1.8 1.8 0 000-3.6z"},
	});
} // namespace Website

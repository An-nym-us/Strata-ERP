// Reading a theme and painting with it (Theme.h). Mixtures are worked out here, so that a drawing holds plain colours.
#include "Theme.h"
#include "Content.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view White = "#ffffff", Black = "#1c1405"; // of words on a colour: a warm black
	constexpr int LeastSeen = 15;                                    // parts of a hundred of another colour that one still sees

	int NumberIn(std::string_view Digits, int Base) noexcept
	{
		int Value = 0;
		Strata::ReadNumber(Digits, Value, Base);
		return Value;
	}

	// The five colours of a theme, in the order an address says them.
	std::array<std::string*, 5> ColoursOf(Website::FTheme& Theme) noexcept
	{
		return {{&Theme.Main, &Theme.Second, &Theme.Spark, &Theme.Ground, &Theme.Ink}};
	}

	std::string FamilyOf(std::string_view Key)
	{
		return std::string(std::ranges::find(Website::Fonts, Key, &Website::FLetters::Key)->Family);
	}

	// Two colours mixed: `Percent` parts of a hundred of the first.
	std::string Mixed(std::string_view First, int Percent, std::string_view Other)
	{
		std::string Out = "#";
		for (const size_t At : {size_t{1}, size_t{3}, size_t{5}}) // red, green, blue
		{
			const int Part = ((NumberIn(First.substr(At, 2), 16) * Percent) + (NumberIn(Other.substr(At, 2), 16) * (100 - Percent)) + 50) / 100;
			Out += std::format("{:02x}", Part);
		}
		return Out;
	}

	// How bright a colour is to the eye, from 0 to 1 (WCAG 2, "relative luminance").
	double BrightnessOf(std::string_view Colour)
	{
		double Sum = 0;
		for (const auto& [At, Weight] : {std::pair{size_t{1}, 0.2126}, std::pair{size_t{3}, 0.7152}, std::pair{size_t{5}, 0.0722}})
		{
			const double Part = NumberIn(Colour.substr(At, 2), 16) / 255.0;
			Sum += Weight * (Part <= 0.03928 ? Part / 12.92 : std::pow((Part + 0.055) / 1.055, 2.4));
		}
		return Sum;
	}

	std::string_view WordsOn(std::string_view Colour)
	{
		return Website::ContrastOf(White, Colour) >= Website::ContrastOf(Black, Colour) ? White : Black;
	}

	// What a theme has under this name; the patterns are ours, and ask for nothing else.
	std::string PieceOf(const Website::FTheme& Theme, std::string_view Name)
	{
		const auto Pieces = std::to_array<std::pair<std::string_view, std::string>>({{"main", Theme.Main}, {"second", Theme.Second}, {"spark", Theme.Spark}, {"ground", Theme.Ground}, {"ink", Theme.Ink}, {"white", std::string(White)}, {"black", "#000000"}, {"heading", FamilyOf(Theme.Heading)}, {"text", FamilyOf(Theme.Text)}, {"corner", std::to_string(Theme.Corner)}, {"room", std::to_string(Theme.Room)}});
		const auto Found = std::ranges::find(Pieces, Name, &std::pair<std::string_view, std::string>::first);
		return Found == Pieces.end() ? std::string() : Found->second;
	}

	std::vector<std::string_view> SplitAtDashes(std::string_view Text)
	{
		std::vector<std::string_view> Out;
		for (size_t Dash = Text.find('-'); Dash != std::string_view::npos; Dash = Text.find('-'))
		{
			Out.push_back(Text.substr(0, Dash));
			Text.remove_prefix(Dash + 1);
		}
		Out.push_back(Text);
		return Out;
	}

	// A whole number between two others, written without anything else.
	bool ReadNumber(std::string_view Written, int64_t Least, int64_t Most, int64_t& Number) noexcept
	{
		return Strata::ReadNumber(Written, Number).bWholeText && Number >= Least && Number <= Most;
	}
} // namespace

bool Website::IsFont(std::string_view Key)
{
	return std::ranges::find(Fonts, Key, &FLetters::Key) != Fonts.end();
}

double Website::ContrastOf(std::string_view One, std::string_view Other)
{
	const double First = BrightnessOf(One) + 0.05, Second = BrightnessOf(Other) + 0.05;
	return std::max(First, Second) / std::min(First, Second);
}

// review: that words can be read on a gradient and on a shape rests on this. Both ends may do while the middle does not: dark
// words on green that runs into pink.
std::string Website::ReadableMix(std::string_view From, std::string_view To, std::string_view Words)
{
	constexpr int Step = 5, Between = 10; // parts of a hundred
	const auto IsReadable = [&](std::string_view End)
	{
		for (int Percent = 0; Percent <= 100; Percent += Between)
		{
			if (ContrastOf(Mixed(End, Percent, From), Words) < Readable)
			{
				return false;
			}
		}
		return true;
	};
	for (int Percent = 100; Percent >= LeastSeen; Percent -= Step)
	{
		if (std::string End = Mixed(To, Percent, From); IsReadable(End))
		{
			return End;
		}
	}
	return "";
}

std::string Website::ReadableWords(std::string_view Colour, std::string_view Words, std::string_view Ground)
{
	constexpr int Step = 5; // parts of a hundred
	for (int Percent = 100; Percent > 0; Percent -= Step)
	{
		if (std::string Near = Mixed(Colour, Percent, Words); ContrastOf(Near, Ground) >= Readable)
		{
			return Near;
		}
	}
	return std::string(Words);
}

std::string Website::ShadeAwayFrom(std::string_view From, std::string_view Words)
{
	return Mixed(BrightnessOf(Words) > BrightnessOf(From) ? "#000000" : White, LeastSeen, From);
}

bool Website::IsDark(const FTheme& Theme)
{
	return BrightnessOf(Theme.Ink) > BrightnessOf(Theme.Ground);
}

Website::FTheme Website::ThemeFrom(const Studio::FDocument& Written)
{
	FTheme Out;
	const auto Colours = std::to_array<std::pair<const char*, std::string*>>({{"main", &Out.Main}, {"second", &Out.Second}, {"spark", &Out.Spark}, {"ground", &Out.Ground}, {"ink", &Out.Ink}});
	for (const auto& [Key, Colour] : Colours)
	{
		if (const std::string_view Said = TextIn(MemberOf(Written, Key)); IsColour(Said))
		{
			*Colour = Said;
		}
	}
	for (const auto& [Key, Font] : {std::pair{"heading", &Out.Heading}, std::pair{"text", &Out.Text}})
	{
		if (const std::string_view Said = TextIn(MemberOf(Written, Key)); IsFont(Said))
		{
			*Font = Said;
		}
	}
	Out.Corner = NumberWithin(MemberOf(Written, "corner"), 0, MostCorner, Out.Corner);
	Out.Room = NumberWithin(MemberOf(Written, "room"), LeastRoom, MostRoom, Out.Room);
	return Out;
}

std::string Website::ColoursInAddress(const FTheme& Theme)
{
	std::string Out;
	for (const std::string_view Colour : {std::string_view(Theme.Main), std::string_view(Theme.Second), std::string_view(Theme.Spark), std::string_view(Theme.Ground), std::string_view(Theme.Ink)})
	{
		Out.append(Out.empty() ? "" : "-").append(Colour.substr(1));
	}
	return Out;
}

std::string Website::ThemeInAddress(const FTheme& Theme)
{
	return std::format("{}-{}-{}-{}-{}", ColoursInAddress(Theme), Theme.Heading, Theme.Text, Theme.Corner, Theme.Room);
}

bool Website::ReadColours(std::string_view Written, FTheme& Theme)
{
	const std::vector<std::string_view> Parts = SplitAtDashes(Written);
	const std::array<std::string*, 5> Colours = ColoursOf(Theme);
	bool bRead = Parts.size() == Colours.size();
	for (size_t Nth = 0; bRead && Nth < Colours.size(); ++Nth)
	{
		std::string& Colour = *Colours.at(Nth);
		Colour = "#" + std::string(Parts.at(Nth));
		bRead = IsColour(Colour);
	}
	return bRead;
}

bool Website::ReadTheme(std::string_view Written, FTheme& Theme)
{
	const std::vector<std::string_view> Parts = SplitAtDashes(Written);
	if (Parts.size() != 9 || !ReadColours(Written.substr(0, Strata::NumberAs<size_t>(Parts.at(5).data() - Written.data()) - 1), Theme))
	{
		return false;
	}
	const auto ReadFont = [](std::string_view Part, std::string& Font)
	{
		const bool bRead = IsFont(Part);
		Font = bRead ? std::string(Part) : Font;
		return bRead;
	};
	return ReadFont(Parts.at(5), Theme.Heading) && ReadFont(Parts.at(6), Theme.Text) && ReadNumber(Parts.at(7), 0, MostCorner, Theme.Corner) && ReadNumber(Parts.at(8), LeastRoom, MostRoom, Theme.Room);
}

std::string Website::Painted(std::string_view Pattern, const FTheme& Theme)
{
	std::string Out;
	size_t At = 0;
	for (size_t Open = Pattern.find('['); Open != std::string_view::npos; Open = Pattern.find('[', At))
	{
		const size_t Close = Pattern.find(']', Open);
		const std::string_view Asked = Pattern.substr(Open + 1, Close - Open - 1);
		const size_t First = Asked.find(' ');
		const size_t Last = Asked.rfind(' ');
		Out += Pattern.substr(At, Open - At);
		if (First == std::string_view::npos)
		{
			Out += PieceOf(Theme, Asked);
		}
		else if (First == Last)
		{
			Out += WordsOn(PieceOf(Theme, Asked.substr(First + 1)));
		}
		else
		{
			Out += Mixed(PieceOf(Theme, Asked.substr(0, First)), NumberIn(Asked.substr(First + 1, Last - First - 1), 10), PieceOf(Theme, Asked.substr(Last + 1)));
		}
		At = Close + 1;
	}
	Out += Pattern.substr(At);
	return Out;
}

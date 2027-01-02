// How a sheet of labels may be divided (LabelSheets.h). The numbers are those src/documents/Labels.cpp refuses others by when it prints.
#include "ChangeParts.h"
#include "Changes.h"
#include "LabelSheets.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Studio"

namespace Studio
{
	namespace
	{
		constexpr int64_t MostAcross = 10, MostDown = 40;
		constexpr int64_t LeastSheet = 10, LeastLetter = 50, MostSheet = 1200; // millimetres
		constexpr double LeastWide = 15, LeastHigh = 8;                        // millimetres of one label, as the sentence about it says too

		// The two numbers of a text AreSides took.
		std::array<int64_t, 2> SidesOf(std::string_view Value)
		{
			const size_t Between = Value.find('x');
			std::array<int64_t, 2> Out{};
			Strata::ReadNumber(Value.substr(0, Between), Out[0]);
			Strata::ReadNumber(Value.substr(Between + 1), Out[1]);
			return Out;
		}

		// "57x32" for [57, 32].
		std::string SidesIn(const FDocument& Pair)
		{
			if (Pair.size() != 2 || !Pair.at(0).is_number_integer() || !Pair.at(1).is_number_integer() || IsTooGreat(Pair.at(0)) || IsTooGreat(Pair.at(1)))
			{
				RefuseChange();
			}
			return std::to_string(Pair.at(0).get<int64_t>()) + "x" + std::to_string(Pair.at(1).get<int64_t>());
		}
	} // namespace

	bool AreLabels(std::string_view Value)
	{
		return AreSides(Value, 1, MostAcross, MostDown);
	}

	bool IsSheetSize(std::string_view Value)
	{
		return AreSides(Value, LeastSheet, MostSheet, MostSheet);
	}

	bool IsLetterPaper(std::string_view Value)
	{
		return AreSides(Value, LeastLetter, MostSheet, MostSheet);
	}

	bool HasRoomForLine(std::string_view Labels, std::string_view Size)
	{
		if (Size.empty())
		{
			return true;
		}
		const std::array<int64_t, 2> Count = SidesOf(Labels), Paper = SidesOf(Size);
		return static_cast<double>(Paper[0]) >= LeastWide * static_cast<double>(Count[0]) && static_cast<double>(Paper[1]) >= LeastHigh * static_cast<double>(Count[1]);
	}

	void RefuseSmallLabel()
	{
		throw Strata::FError(LOCTEXT("LabelSmall", "On a label this small no line has room. Take at least 15 by 8 millimetres."));
	}

	std::string NewSheetOf(std::string_view Sheet)
	{
		if (Sheet.empty())
		{
			return {};
		}
		const FDocument Said = Received(Sheet);
		RequireOnly(Said, {"across", "down", "paper"});
		const std::string Labels = std::to_string(NumberOf(Said, "across")) + "x" + std::to_string(NumberOf(Said, "down"));
		const FDocument None = FDocument::array();
		const std::string Size = MemberOf(Said, "paper") == nullptr ? std::string() : SidesIn(ListOf(Said, "paper", None));
		if (!AreLabels(Labels) || (!Size.empty() && !IsSheetSize(Size)))
		{
			RefuseChange();
		}
		if (!HasRoomForLine(Labels, Size))
		{
			RefuseSmallLabel();
		}
		return " labels=\"" + Labels + "\"" + (Size.empty() ? "" : " paper=\"" + Size + "\"");
	}
} // namespace Studio

#undef LOCTEXT_NAMESPACE

// Reading the values attributes of a printed layout may have (LayoutValues.h).
#include "documents/LayoutValues.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "documents/Document.h"
#include "documents/Paper.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Documents
{

	void RefuseValue(const pugi::xml_node& Node, const char* Name, std::string_view Takes)
	{
		throw FError(std::string("<") + Node.name() + " " + Name + "=\"" + Node.attribute(Name).value() + "\"> of a document takes " + std::string(Takes));
	}

	std::optional<int64_t> NumberWithin(const pugi::xml_node& Node, const char* Name, int64_t Least, int64_t Most)
	{
		const pugi::xml_attribute Written = Node.attribute(Name);
		if (!Written)
		{
			return std::nullopt;
		}
		const std::optional<int64_t> Said = Core::WholeNumber(Written.value());
		if (!Said || *Said < Least || *Said > Most)
		{
			RefuseValue(Node, Name, "a whole number from " + std::to_string(Least) + " to " + std::to_string(Most));
		}
		return Said;
	}

	std::optional<FColor> ColorSaid(const pugi::xml_node& Node, const char* Name)
	{
		const pugi::xml_attribute Written = Node.attribute(Name);
		const std::optional<FColor> Said = FColor::Read(Written.value());
		if (Written && !Said)
		{
			RefuseValue(Node, Name, "a colour of six digits, like #1f4e79");
		}
		return Said;
	}

	namespace
	{

		// What a word of a closed list stands for; `Otherwise` where the element has no attribute of that name.
		template <class ValueType, class KnownType>
		ValueType ChosenFrom(const pugi::xml_node& Node, const char* Name, const KnownType& Known, ValueType Otherwise, std::string_view Takes)
		{
			const pugi::xml_attribute Written = Node.attribute(Name);
			if (!Written)
			{
				return Otherwise;
			}
			const auto Found = Known.find(Written.value());
			if (Found == Known.end())
			{
				RefuseValue(Node, Name, Takes);
			}
			return Found->second;
		}

	} // namespace

	EAlign AlignSaid(const pugi::xml_node& Node)
	{
		static constexpr auto Known = FixedMap<std::string_view, EAlign>({{"left", EAlign::Left}, {"middle", EAlign::Middle}, {"right", EAlign::Right}});
		return ChosenFrom(Node, "align", Known, EAlign::Left, "left, middle or right");
	}

	double SizeSaid(const pugi::xml_node& Node)
	{
		static constexpr auto Known = FixedMap<std::string_view, double>({{"small", 8.0}, {"normal", 9.5}, {"large", 12.0}, {"larger", 16.0}, {"largest", 22.0}});
		return ChosenFrom(Node, "size", Known, 0.0, "small, normal, large, larger or largest");
	}

	std::optional<std::pair<uint32_t, uint32_t>> PairIn(std::string_view Said, uint32_t Least, uint32_t MostFirst, uint32_t MostSecond) noexcept
	{
		const size_t Between = std::min(Said.find('x'), Said.size());
		const int64_t First = Core::WholeNumber(Said.substr(0, Between)).value_or(-1);
		const int64_t Second = Core::WholeNumber(Said.substr(std::min(Between + 1, Said.size()))).value_or(-1);
		if (std::cmp_less(std::min(First, Second), Least) || std::cmp_greater(First, MostFirst) || std::cmp_greater(Second, MostSecond))
		{
			return std::nullopt;
		}
		return std::pair(NumberCutTo<uint32_t>(First), NumberCutTo<uint32_t>(Second)); // nothing is cut: both were just seen to fit
	}

	FSheet SheetOf(const pugi::xml_node& Root)
	{
		constexpr uint32_t LeastPaper = 50, MostPaper = 1200, MostMargin = 100; // millimetres
		FSheet Out;
		if (const pugi::xml_attribute Written = Root.attribute("paper"))
		{
			const auto Size = PairIn(Written.value(), LeastPaper, MostPaper, MostPaper);
			if (!Size)
			{
				RefuseValue(Root, "paper", "a width and a height in whole millimetres, from 50x50 to 1200x1200");
			}
			Out.Paper = *Size;
		}
		if (const pugi::xml_attribute Written = Root.attribute("margins"))
		{
			const auto Wide = PairIn(Written.value(), 0, MostMargin, MostMargin);
			if (!Wide)
			{
				RefuseValue(Root, "margins", "the margin beside and the one above and below in whole millimetres, from 0x0 to 100x100");
			}
			Out.Margins = *Wide;
		}
		static constexpr auto Ways = FixedMap<std::string_view, std::optional<bool>>({{"portrait", false}, {"landscape", true}});
		Out.bWide = ChosenFrom(Root, "orientation", Ways, std::optional<bool>(), "portrait or landscape");
		Out.bBare = Root.attribute("bare").as_bool();
		return Out;
	}

	std::pair<double, double> SizeOfSheet(const FSheet& Sheet, const std::pair<double, double>& Paper) noexcept
	{
		const auto [Width, Height] = Sheet.Paper.value_or(Paper);
		if (!Sheet.bWide)
		{
			return {Width, Height};
		}
		const auto [Short, Long] = std::minmax(Width, Height);
		return *Sheet.bWide ? std::pair(Long, Short) : std::pair(Short, Long);
	}

} // namespace Strata::Documents

// A text that stands in the code of a test, used as a std::string is: compared, added to and handed to what takes one.
// constexpr FFixedText Refusal = "that is refused";
#pragma once

#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>

struct FFixedText : std::string_view
{
	template <size_t Size>
	consteval FFixedText(const char (&Text)[Size]) noexcept // its bytes, one of 0 among them too
		: std::string_view(std::data(Text), Size - 1)
	{
	}
	consteval explicit FFixedText(std::string_view Text) noexcept
		: std::string_view(Text)
	{
	}
	operator std::string() const
	{
		return {data(), size()};
	}
	operator std::filesystem::path() const
	{
		return std::string(*this);
	}
};

// One side of a sum as a text: of letters in a list, those before the first 0.
template <class PartType>
constexpr std::string_view SideOfSum(const PartType& Part) noexcept
{
	if constexpr (std::is_array_v<PartType>)
	{
		return std::data(Part);
	}
	else
	{
		return Part;
	}
}

template <class LeftType, class RightType>
	requires((std::is_same_v<LeftType, FFixedText> || std::is_same_v<RightType, FFixedText>) && std::is_convertible_v<const LeftType&, std::string_view> && std::is_convertible_v<const RightType&, std::string_view>)
std::string operator+(const LeftType& Left, const RightType& Right)
{
	return std::string(SideOfSum(Left)) += SideOfSum(Right);
}

// Paper for the tests of printed documents: it writes down what is asked of it, a line each. Every letter is half as wide as it is high.
#pragma once

#include <Strata/Sdk.h>
#include <documents/Paper.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>

struct FNotedPaper final : Strata::Documents::IPaper
{
	using FColor = Strata::Documents::FColor;
	using FTextStyle = Strata::Documents::FTextStyle;

	FNotedPaper(const FNotedPaper&) = delete;
	FNotedPaper& operator=(const FNotedPaper&) = delete;
	FNotedPaper(FNotedPaper&&) = delete;
	FNotedPaper& operator=(FNotedPaper&&) = delete;
	~FNotedPaper() override;
	std::string Notes{};
	size_t Count = 0, Here = 0, Measured = 0; // how many bytes it was asked the width of
	std::string Longest{};                    // of the texts written on it

	FNotedPaper(double InWidth, double InHeight) noexcept
	{
		Width = InWidth;
		Height = InHeight;
	}
	void SetLetters(Strata::Documents::ELetters /*Letters*/) noexcept override
	{
	}
	void AddPage() noexcept override
	{
		Here = Count++;
	}
	[[nodiscard]] size_t Pages() const noexcept override
	{
		return Count;
	}
	void GoToPage(size_t Page) noexcept override
	{
		Here = Page;
	}
	double WidthOf(std::string_view Text, const FTextStyle& Style) override
	{
		Measured += Text.size();
		return Style.Size / 2 * static_cast<double>(std::ranges::count_if(Text, [](char One) noexcept
		{ return (Strata::NumberCutTo<unsigned char>(One) & 0xC0U) != 0x80U; }));
	}
	void Write(std::string_view Text, double X, double Y, const FTextStyle& Style) override
	{
		Longest = Text.size() > Longest.size() ? std::string(Text) : Longest;
		Note("write", {X, Y, Style.Size}, Style.Color, std::string(Style.bItalic ? "italic " : "") + (Style.bBold ? "bold \"" : "\"") + std::string(Text) + "\"");
	}
	void FillBox(double X, double Y, double BoxWidth, double BoxHeight, const FColor& Color) override
	{
		Note("fill", {X, Y, BoxWidth, BoxHeight}, Color, "");
	}
	void DrawLine(double X, double Y, double ToX, double ToY, double Thick, const FColor& Color) override
	{
		Note("line", {X, Y, ToX, ToY, Thick}, Color, "");
	}
	void DrawPicture(const Strata::Documents::FPicture& /*Picture*/, double X, double Y, double BoxWidth, double BoxHeight) override
	{
		Note("picture", {X, Y, BoxWidth, BoxHeight}, {}, "");
	}

private:
	void Note(const char* What, std::initializer_list<double> Numbers, const FColor& Color, const std::string& Words)
	{
		Notes += "page " + std::to_string(Here + 1) + " " + What;
		for (const double Number : Numbers)
		{
			Notes += std::format(" {:.1f}", Number);
		}
		Notes += std::format(" #{:02x}{:02x}{:02x} {}\n", std::lround(Color.Red * 255), std::lround(Color.Green * 255), std::lround(Color.Blue * 255), Words);
	}
};

inline size_t CountOf(const std::string& Text, const std::string& Part) noexcept
{
	size_t Out = 0;
	for (size_t At = Text.find(Part); At != std::string::npos; At = Text.find(Part, At + Part.size()))
	{
		++Out;
	}
	return Out;
}

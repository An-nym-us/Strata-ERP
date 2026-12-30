// Drawing what is the same on every page (Pages.h), and the plain pieces that all parts of a document are made of.
#include "documents/Pages.h"
#include "Strata/Sdk.h"
#include "documents/Document.h"
#include "documents/Paper.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		FShape ShapeOf(const std::string& Name) noexcept
		{
			if (Name == "bold")
			{
				return {.bBand = true, .bFrames = false, .bFilled = true, .bStripes = false, .TitleSize = 24};
			}
			if (Name == "boxed")
			{
				return {.bBand = false, .bFrames = true, .bFilled = true, .bStripes = false, .TitleSize = 18};
			}
			return Name == "striped" ? FShape{.bBand = false, .bFrames = false, .bFilled = false, .bStripes = true, .TitleSize = 20} : FShape{};
		}

		std::string PageWordsOf(std::string Words, size_t Page, size_t Pages)
		{
			for (const auto& [Place, Number] : {std::pair("{0}", Page), std::pair("{1}", Pages)})
			{
				const size_t At = Words.find(Place);
				Words = At == std::string::npos ? Words : Words.replace(At, 3, std::to_string(Number));
			}
			return Words;
		}

	} // namespace

	FLookOnPaper::FLookOnPaper(const FLook& Look, double PaperWidth)
		: Primary(Look.Primary), Secondary(Look.Secondary), Shape(ShapeOf(Look.Name)), Side(std::clamp(PaperWidth * 0.08, 14.0, 50.0)), Right(PaperWidth - Side), Inside(Right - Side)
	{
	}

	FPages::FPages(IPaper& InPaper, const FSender& InSender, const FLook& InLook)
		: Paper(InPaper), Sender(InSender), Look(InLook, InPaper.Width)
	{
		const double Gap = std::min(12.0, Paper.Height * 0.04);
		const double Most = (Look.Inside * 0.5) - 10;
		// On a label the head leaves room for what the page is about.
		const auto MostLines = NumberCutTo<size_t>(Paper.Height * 0.2 / Step(AddressStyle()));
		for (const std::string& Text : Sender.Lines)
		{
			std::vector<std::string> Broken = Paper.LinesOf(Text, AddressStyle(), Most, MostLines - Address.size());
			Address.insert(Address.end(), std::make_move_iterator(Broken.begin()), std::make_move_iterator(Broken.end()));
		}
		HeadDeep = std::max(LogoHeight(), static_cast<double>(Address.size() + 1) * Step(AddressStyle())) + Gap;
		if (!Sender.Logo)
		{
			Name = LinesWithin(HeadDeep, Sender.Name, Most, NameStyle());
			Tagline = LinesWithin(HeadDeep - (static_cast<double>(Name.size()) * Step(NameStyle())), Sender.Tagline, Most, AddressStyle());
		}
	}

	std::vector<std::string> FPages::LinesWithin(double Depth, std::string_view Text, double Most, const FTextStyle& Style)
	{
		return Paper.LinesOf(Text, Style, Most, NumberCutTo<size_t>(std::ceil(std::max(Depth, 0.0) / Step(Style))));
	}

	double FPages::DeepOf(std::string_view Text, double Most, const FTextStyle& Style)
	{
		return static_cast<double>(LinesWithin(Paper.Height, Text, Most, Style).size()) * Step(Style);
	}

	void FPages::WriteAt(std::string_view Text, double FromLeft, double Top, const FTextStyle& Style, bool bToRight)
	{
		const IPaper::FBeginning Fits = Paper.BeginningOf(Text, Style, bToRight ? FromLeft : Paper.Width - FromLeft);
		Paper.Write(Text.substr(0, Fits.Size), bToRight ? FromLeft - Fits.Width : FromLeft, Top + (Style.Size * 1.05), Style);
	}

	double FPages::WriteBroken(const std::vector<std::string>& Lines, double FromLeft, double Top, const FTextStyle& Style, bool bToRight)
	{
		for (const std::string& Line : Lines)
		{
			WriteAt(Line, FromLeft, Top, Style, bToRight);
			Top += Step(Style);
		}
		return Top;
	}

	double FPages::WriteLines(const std::vector<std::string>& Texts, double FromLeft, double Top, double Most, const FTextStyle& Style, bool bToRight)
	{
		for (const std::string& Text : Texts)
		{
			Top = WriteBroken(LinesWithin(Paper.Height - Top, Text, Most, Style), FromLeft, Top, Style, bToRight);
		}
		return Top;
	}

	void FPages::Frame(double FromLeft, double Top, double BoxWidth, double BoxHeight)
	{
		const FColor Line = Look.Secondary.Lighter(0.5F);
		for (const double Level : {Top, Top + BoxHeight})
		{
			Paper.DrawLine(FromLeft, Level, FromLeft + BoxWidth, Level, 0.6, Line);
		}
		for (const double Place : {FromLeft, FromLeft + BoxWidth})
		{
			Paper.DrawLine(Place, Top, Place, Top + BoxHeight, 0.6, Line);
		}
	}

	void FPages::MakeRoom(double Needed)
	{
		if (Written + Needed > Bottom()) // untested (> as >=): what fits to the last point stays well either way
		{
			StartPage();
		}
	}

	void FPages::StartPage()
	{
		Paper.AddPage();
		DrawHead();
		Written = HeadTop() + HeadDeep;
		if (!Look.Shape.bBand)
		{
			Paper.DrawLine(Look.Side, Written, Look.Right, Written, Look.Shape.bStripes ? 2 : 0.8, Look.Shape.bStripes ? Look.Primary : Look.Secondary.Lighter(0.4F));
		}
		Written += std::min(18.0, Paper.Height * 0.06);
		Began = Written;
	}

	// The company at the head of a page: its logo or its name, and how to reach it.
	void FPages::DrawHead()
	{
		const double Top = HeadTop();
		const FTextStyle Style = AddressStyle();
		if (Look.Shape.bBand)
		{
			Paper.FillBox(0, 0, Paper.Width, Top + HeadDeep, Look.Primary);
		}
		double Reach = Top;
		if (Sender.Logo)
		{
			const double Scale = std::min(LogoHeight() / Sender.Logo->Height, Look.Inside * 0.5 / Sender.Logo->Width);
			Paper.DrawPicture(*Sender.Logo, Look.Side, Top, Sender.Logo->Width * Scale, Sender.Logo->Height * Scale);
			// a logo may not say whose it is
			WriteAt(Sender.Name, Look.Right, Top, {.Size = Style.Size, .bBold = true, .Color = Style.Color}, true);
			Reach += Step(Style);
		}
		WriteBroken(Tagline, Look.Side, WriteBroken(Name, Look.Side, Top, NameStyle()), Style);
		WriteBroken(Address, Look.Right, Reach, Style, true);
	}

	void FPages::DrawFeet(const std::string& Words, size_t First)
	{
		const size_t Pages = Paper.Pages() - First;
		const double Top = Paper.Height - (Look.Side * 0.7) - Step(Look.Small);
		// The last page's words are the widest.
		const double Beside = Paper.BeginningOf(PageWordsOf(Words, Pages, Pages), Look.Small, Look.Right).Width;
		const std::vector<std::string> Lines = Paper.LinesOf(Sender.Footer, Look.Small, Look.Inside - Beside - 20, 2);
		for (size_t Page = 0; Page < Pages; ++Page)
		{
			Paper.GoToPage(First + Page);
			Paper.DrawLine(Look.Side, Top - 5, Look.Right, Top - 5, 0.5, Look.Secondary.Lighter(0.6F));
			WriteAt(PageWordsOf(Words, Page + 1, Pages), Look.Right, Top, Look.Small, true);
			WriteBroken(Lines, Look.Side, Top, Look.Small);
		}
	}

} // namespace Strata::Documents

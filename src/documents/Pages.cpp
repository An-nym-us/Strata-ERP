// Drawing what is the same on every page (Pages.h), and the plain pieces that all parts of a document are made of.
#include "documents/Pages.h"
#include "Strata/Sdk.h"
#include "documents/Document.h"
#include "documents/LayoutValues.h"
#include "documents/Paper.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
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

		constexpr double PartAbove = 0.8; // of the margin below, where the layout asks for none

		// The margin beside a page, in points: what the layout asks for, but something is left between the two.
		double MarginBeside(const FSheet& Sheet, double Width) noexcept
		{
			return Sheet.Margins ? std::min(Sheet.Margins->first * PointsPerMillimetre, Width / 3) : std::clamp(Width * 0.08, 14.0, 50.0);
		}
		// The one above and below: what the layout asks for, or as beside the page. Beside the company's head and foot, which on small paper
		// take 0.3 of the height and 44 points at the most, a quarter of the height is left to write on, however low and wide the sheet.
		double MarginAbove(const FSheet& Sheet, double Height, double Beside) noexcept
		{
			const double Most = Sheet.bBare ? Height / 4 : std::clamp((Height * 0.225) - 22, 0.0, Height / 4);
			return std::min(Sheet.Margins ? Sheet.Margins->second * PointsPerMillimetre : Beside, Sheet.Margins ? Most : Most / PartAbove);
		}

		// How far from the end of the paper the first line of a page's foot ends. Two stand there, so on a sheet that is low for its width the
		// second needs room for its tails.
		double RoomUnderFoot(double Edge, double Beside, double OfLine) noexcept
		{
			return Edge < Beside ? std::max(Edge * 0.7, OfLine + 3) : Edge * 0.7;
		}

	} // namespace

	FLookOnPaper::FLookOnPaper(const FLook& Look, const FSheet& Sheet, double PaperWidth, double PaperHeight) noexcept
		: Primary(Look.Primary), Secondary(Look.Secondary), Shape(ShapeOf(Look.Name)), Side(MarginBeside(Sheet, PaperWidth)), Right(PaperWidth - Side), Inside(Right - Side),
		  Edge(MarginAbove(Sheet, PaperHeight, Side)), Above(Sheet.Margins ? Edge : Edge * PartAbove),
		  Foot(PaperHeight - (Sheet.Margins ? Edge + Step(Small) : RoomUnderFoot(Edge, Side, Step(Small))) - Step(Small)),
		  Under(PaperHeight - (Sheet.bBare ? Above : (Sheet.Margins ? Edge + 8 : Edge) + (Step(Small) * 2.2)))
	{
	}

	FPages::FPages(IPaper& InPaper, const FSender& InSender, const FLook& InLook, const FSheet& Sheet)
		: Paper(InPaper), Sender(InSender), Look(InLook, Sheet, InPaper.Width, InPaper.Height), bBare(Sheet.bBare), First(InPaper.Pages())
	{
		if (bBare)
		{
			return;
		}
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
		if (FromLeft >= Paper.Width) // untested (>= as >): what begins at the very edge is not seen either
		{
			return; // of so many columns that the last ones have no room for a letter
		}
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
		const bool bBegun = Written > Began;       // where a page has only just begun no other has more room
		if (bBegun && Written + Needed > Bottom()) // untested (> as >=): what fits to the last point stays well either way
		{
			StartPage();
		}
	}

	void FPages::StartPage()
	{
		Paper.AddPage();
		Written = Began = Look.Above + HeadDeep;
		if (bBare)
		{
			return;
		}
		DrawHead();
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
		const double Top = Look.Above;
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

	void FPages::DrawFeet(const std::string& Words)
	{
		const size_t Pages = bBare ? 0 : Paper.Pages() - First;
		const double Top = Look.Foot;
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

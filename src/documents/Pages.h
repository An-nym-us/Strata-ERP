// The pages a document is drawn on: the company at the head and the foot of each, and how far down the one being written is.
#pragma once

#include "documents/Document.h"

#include <algorithm>

namespace Strata::Documents
{

	// What sets a look apart.
	struct FShape
	{
		bool bBand = false;    // the company stands on a band of its colour across the page
		bool bFrames = false;  // boxes around the addressee, the facts and each line of a table
		bool bFilled = false;  // the headings of a table on its colour
		bool bStripes = false; // every second line of a table tinted
		double TitleSize = 18;
	};

	inline constexpr FColor Ink{.Red = 0.13F, .Green = 0.15F, .Blue = 0.18F}, Quiet{.Red = 0.42F, .Green = 0.45F, .Blue = 0.50F}, White{.Red = 1, .Green = 1, .Blue = 1};

	// From one line of writing to the next.
	constexpr double Step(const FTextStyle& Style) noexcept
	{
		return Style.Size * 1.4;
	}

	// The colours, letters and margins of one look on paper of one width.
	struct FLookOnPaper
	{
		FLookOnPaper(const FLook& Look, const FSheet& Sheet, double PaperWidth, double PaperHeight) noexcept;
		FLookOnPaper(const FLookOnPaper&) = delete;
		FLookOnPaper& operator=(const FLookOnPaper&) = delete;
		FLookOnPaper(FLookOnPaper&&) = delete;
		FLookOnPaper& operator=(FLookOnPaper&&) = delete;
		~FLookOnPaper() = default;

		const FColor Primary, Secondary;
		const FShape Shape;
		const double Side, Right, Inside; // the margin, the right end, and what is between
		const FTextStyle Plain{.Size = 9.5, .bBold = false, .Color = Ink}, Bold{.Size = 9.5, .bBold = true, .Color = Ink}, Small{.Size = 8, .bBold = false, .Color = Quiet};
		const double Edge;               // the margin above and below, as the layout asks for it or beside the page
		const double Above, Foot, Under; // where a page begins, where its foot does, and where the writing has to end

		[[nodiscard]] FTextStyle InPrimary(double Size) const noexcept
		{
			return {.Size = Size, .bBold = true, .Color = Primary};
		}
		// What can be read on the company's colour.
		[[nodiscard]] FColor OnPrimary() const noexcept
		{
			return Primary.IsDark() ? White : Ink;
		}
		// The headings of a table: on the colour, or in it.
		[[nodiscard]] FTextStyle Heading() const noexcept
		{
			return {.Size = 8.5, .bBold = true, .Color = Shape.bFilled ? OnPrimary() : Primary};
		}
	};

	class FPages
	{
	public:
		FPages(IPaper& InPaper, const FSender& InSender, const FLook& InLook, const FSheet& Sheet);
		FPages(const FPages&) = delete;
		FPages& operator=(const FPages&) = delete;
		FPages(FPages&&) = delete;
		FPages& operator=(FPages&&) = delete;
		~FPages() = default;

		[[nodiscard]] const FLookOnPaper& LookOf() const noexcept
		{
			return Look;
		}

		// How far down the page is written, where that began (under the company's head), and where it has to end.
		[[nodiscard]] double Down() const noexcept
		{
			return Written;
		}
		[[nodiscard]] double Top() const noexcept
		{
			return Began;
		}
		[[nodiscard]] double Bottom() const noexcept
		{
			return Look.Under;
		}
		void GoTo(double Place) noexcept
		{
			Written = Place;
		}
		void MoveDown(double By) noexcept
		{
			Written += By;
		}

		void StartPage();
		// A new page when so much does not fit on this one any more.
		void MakeRoom(double Needed);

		// How deep a text is, broken to `Most`; one deeper than the paper is measured no further than that.
		double DeepOf(std::string_view Text, double Most, const FTextStyle& Style);

		// One line of writing whose top is at `Top`, as much of it as is on the paper; `bToRight`: it ends at FromLeft instead of
		// beginning there.
		void WriteAt(std::string_view Text, double FromLeft, double Top, const FTextStyle& Style, bool bToRight = false);
		// Lines under each other, broken to `Most`, down to the paper's lower edge; answers where they end.
		double WriteLines(const std::vector<std::string>& Texts, double FromLeft, double Top, double Most, const FTextStyle& Style, bool bToRight = false);
		void Frame(double FromLeft, double Top, double BoxWidth, double BoxHeight);
		// On all of its pages: the company's last lines and "Page 1 / 3", which `Words` says as "Page {0} / {1}".
		void DrawFeet(const std::string& Words);

	private:
		IPaper& Paper;
		const FSender& Sender;
		const FLookOnPaper Look;
		const bool bBare;   // no head and no foot
		const size_t First; // page of the document
		double Written = 0, Began = 0;

		// The company at the head of each page, broken into lines once: beside its logo there is only its address.
		std::vector<std::string> Name{}, Tagline{}, Address{};
		double HeadDeep = 0;

		[[nodiscard]] double LogoHeight() const noexcept
		{
			return std::min(46.0, Paper.Height * 0.15);
		}
		[[nodiscard]] FTextStyle AddressStyle() const noexcept
		{
			return Look.Shape.bBand ? FTextStyle{.Size = 8, .bBold = false, .Color = Look.OnPrimary()} : Look.Small;
		}
		[[nodiscard]] FTextStyle NameStyle() const noexcept
		{
			return {.Size = 16, .bBold = true, .Color = Look.Shape.bBand ? Look.OnPrimary() : Look.Primary};
		}

		// The lines of a text that begin within this depth.
		std::vector<std::string> LinesWithin(double Depth, std::string_view Text, double Most, const FTextStyle& Style);
		double WriteBroken(const std::vector<std::string>& Lines, double FromLeft, double Top, const FTextStyle& Style, bool bToRight = false);
		void DrawHead();
	};

} // namespace Strata::Documents

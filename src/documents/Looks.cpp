// Draws a document (Document.h) in one of the looks a company chooses from. The looks differ in what is coloured, framed
// and filled; where things stand is the same in all of them, so that a folded letter fits its envelope in each.
#include "documents/Barcode.h"
#include "documents/Document.h"
#include "documents/Pages.h"
#include "documents/Paper.h"
#include "documents/TableDrawing.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		class FDrawing
		{
		public:
			FDrawing(IPaper& InPaper, const FDocument& InDocument, const FSender& Sender, const FLook& InLook)
				: Paper(InPaper), Document(InDocument), Pages(InPaper, Sender, InLook), Look(Pages.LookOf())
			{
			}
			FDrawing(const FDrawing&) = delete;
			FDrawing& operator=(const FDrawing&) = delete;
			FDrawing(FDrawing&&) = delete;
			FDrawing& operator=(FDrawing&&) = delete;
			~FDrawing() = default;

			void DrawAll(const std::string& PageWords)
			{
				const size_t First = Paper.Pages();
				Pages.StartPage();
				DrawOpening();
				for (const FPart& Part : Document.Parts)
				{
					if (Part.Kind == FPart::EKind::Facts)
					{
						DrawFacts(Part);
					}
					else if (Part.Kind == FPart::EKind::Table)
					{
						DrawTable(Paper, Pages, Part);
					}
					else if (Part.Kind == FPart::EKind::Totals)
					{
						DrawTotals(Part);
					}
					else if (Part.Kind == FPart::EKind::Barcode)
					{
						DrawCode(Part);
					}
					else
					{
						DrawWords(Part);
					}
				}
				Pages.DrawFeet(PageWords, First);
			}

		private:
			IPaper& Paper;
			const FDocument& Document;
			FPages Pages;
			const FLookOnPaper& Look;

			// Whom it is for, at the right, as a window envelope shows it; then what it is.
			void DrawOpening()
			{
				const double Wide = Look.Inside * 0.42;
				const double FromLeft = Look.Right - Wide;
				double End = Pages.Down();
				if (!Document.Addressee.empty())
				{
					End = Pages.WriteLines({Document.Addressee.front()}, FromLeft, Pages.Down(), Wide, Look.Bold);
					End = Pages.WriteLines({Document.Addressee.begin() + 1, Document.Addressee.end()}, FromLeft, End, Wide, Look.Plain);
					if (Look.Shape.bFrames)
					{
						Pages.Frame(FromLeft - 8, Pages.Down() - 6, Wide + 8, End - Pages.Down() + 12);
					}
				}
				Pages.GoTo(End + 20);
				const FTextStyle Style = Look.InPrimary(Look.Shape.TitleSize);
				const std::optional<FBarcode> Barcode = BarcodeOf(Document.Barcode);
				const double Beside = Look.Inside * 0.45;
				const bool bBeside = Barcode && BarWithin(*Barcode, Beside) > 0; // too long a one stands below the title
				const double Room = bBeside ? Look.Inside - Beside - 10 : Look.Inside;
				Pages.MakeRoom(std::max(Pages.DeepOf(Document.Title, Room, Style), bBeside ? CodeDeep() : 0));
				const double Top = Pages.Down();
				End = Pages.WriteLines({Document.Title}, Look.Side, Top, Room, Style);
				if (bBeside)
				{
					DrawBarcode(Paper, Document.Barcode, {.FromLeft = Look.Right - Beside, .Width = Beside, .Place = 1}, Top, BarsHigh);
					End = std::max(End, Top + BarsHigh);
				}
				Pages.GoTo(End + 10);
				if (Barcode && !bBeside)
				{
					DrawCode({.Kind = FPart::EKind::Barcode, .Heading = {}, .Text = Document.Barcode, .Facts = {}, .Columns = {}, .Rows = {}});
				}
			}

			static constexpr double BarsHigh = 30; // 1 cm
			[[nodiscard]] double CodeDeep() const noexcept
			{
				return BarsHigh + Step(Look.Small) + 4;
			}

			// The bars, and what they say below them; that alone where no scanner could read the bars.
			void DrawCode(const FPart& Part)
			{
				const bool bHeading = !Part.Heading.empty();
				Pages.MakeRoom(CodeDeep() + (bHeading ? Step(Look.Bold) + 2 : 0));
				if (bHeading)
				{
					Pages.WriteAt(Part.Heading, Look.Side, Pages.Down(), Look.InPrimary(Look.Bold.Size));
					Pages.MoveDown(Step(Look.Bold) + 2);
				}
				const double Wide = DrawBarcode(Paper, Part.Text, {.FromLeft = Look.Side, .Width = Look.Inside, .Place = 0}, Pages.Down(), BarsHigh);
				Pages.MoveDown(Wide > 0 ? BarsHigh + 2 : 0);
				Pages.GoTo(Pages.WriteLines({Part.Text}, Look.Side, Pages.Down(), Look.Inside, Look.Small) + 10);
			}

			// Short ones side by side; one with a lot to say stands below them as a text, which can go on over the pages.
			void DrawFacts(const FPart& Part)
			{
				const size_t MostBeside = std::clamp<size_t>(static_cast<size_t>(Look.Inside / 80), 1, 4);
				std::vector<FFact> Facts;
				std::vector<FPart> Texts;
				for (const FFact& Fact : Part.Facts)
				{
					// untested (> as >=): a fact exactly a third of the page high stands well either way
					if (Pages.DeepOf(Fact.Value, (Look.Inside / static_cast<double>(MostBeside)) - 12, Look.Plain) > (Pages.Bottom() - Pages.Top()) / 3)
					{
						Texts.push_back({.Kind = FPart::EKind::Words, .Heading = Fact.Label, .Text = Fact.Value, .Facts = {}, .Columns = {}, .Rows = {}});
					}
					else
					{
						Facts.push_back(Fact);
					}
				}
				DrawFactRows(Facts, MostBeside);
				for (const FPart& Text : Texts)
				{
					DrawWords(Text);
				}
			}

			void DrawFactRows(const std::vector<FFact>& Facts, size_t MostBeside)
			{
				for (size_t First = 0; First < Facts.size(); First += MostBeside)
				{
					const size_t Beside = std::min(MostBeside, Facts.size() - First);
					const double Wide = Look.Inside / static_cast<double>(Beside);
					double Deep = 0;
					for (size_t Index = 0; Index < Beside; ++Index)
					{
						Deep = std::max(Deep, Pages.DeepOf(Facts.at(First + Index).Value, Wide - 12, Look.Plain));
					}
					Deep += Step(Look.Small);
					Pages.MakeRoom(Deep + 12);
					for (size_t Index = 0; Index < Beside; ++Index)
					{
						const FFact& Fact = Facts.at(First + Index);
						const double FromLeft = Look.Side + (Wide * static_cast<double>(Index)) + (Look.Shape.bFrames ? 6 : 0);
						Pages.WriteAt(Fact.Label, FromLeft, Pages.Down(), {.Size = 8, .bBold = true, .Color = Look.Shape.bStripes || Look.Shape.bBand ? Look.Primary : Quiet});
						Pages.WriteLines({Fact.Value}, FromLeft, Pages.Down() + Step(Look.Small), Wide - 12, Look.Plain);
					}
					if (Look.Shape.bFrames)
					{
						Pages.Frame(Look.Side, Pages.Down() - 5, Look.Inside, Deep + 10);
					}
					Pages.MoveDown(Deep + 14);
				}
			}

			void DrawTotals(const FPart& Part)
			{
				const double Wide = Look.Inside * 0.45;
				const double FromLeft = Look.Right - Wide;
				Pages.MakeRoom((static_cast<double>(Part.Facts.size()) * (Step(Look.Plain) + 6)) + 10);
				for (size_t Index = 0; Index < Part.Facts.size(); ++Index)
				{
					const bool bLast = Index + 1 == Part.Facts.size();
					FTextStyle Style = Look.Plain;
					if (bLast)
					{
						Style = Look.Shape.bBand ? FTextStyle{.Size = 11, .bBold = true, .Color = Look.OnPrimary()} : Look.InPrimary(11);
					}
					const double Deep = Step(Style) + 6;
					Pages.MakeRoom(Deep);
					if (bLast && Look.Shape.bBand)
					{
						Paper.FillBox(FromLeft, Pages.Down(), Wide, Deep, Look.Primary);
					}
					else if (bLast)
					{
						Paper.DrawLine(FromLeft, Pages.Down(), Look.Right, Pages.Down(), 1, Look.Primary);
					}
					const FFact& Fact = Part.Facts.at(Index);
					Pages.WriteAt(Fact.Label, FromLeft + 7, Pages.Down() + 3, Style);
					Pages.WriteAt(Fact.Value, Look.Right - 7, Pages.Down() + 3, Style, true);
					Pages.MoveDown(Deep);
				}
				Pages.MoveDown(16);
			}

			void DrawWords(const FPart& Part)
			{
				if (!Part.Heading.empty())
				{
					Pages.MakeRoom((Step(Look.Bold) * 2) + 4);
					Pages.WriteAt(Part.Heading, Look.Side, Pages.Down(), Look.InPrimary(Look.Bold.Size));
					Pages.MoveDown(Step(Look.Bold) + 2);
				}
				for (const std::string& Line : Paper.LinesOf(Part.Text, Look.Plain, Look.Inside))
				{
					Pages.MakeRoom(Step(Look.Plain));
					Pages.WriteAt(Line, Look.Side, Pages.Down(), Look.Plain);
					Pages.MoveDown(Step(Look.Plain));
				}
				Pages.MoveDown(10);
			}
		};

	} // namespace

	void Draw(IPaper& Paper, const FDocument& Document, const FSender& Sender, const FLook& Look, const std::string& PageWords)
	{
		FDrawing(Paper, Document, Sender, Look).DrawAll(PageWords);
	}

} // namespace Strata::Documents

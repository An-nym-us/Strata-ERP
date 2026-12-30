// Drawing the table of a document (TableDrawing.h): its headings on every page it reaches, and lines that may go on over pages.
#include "documents/TableDrawing.h"
#include "documents/Barcode.h"
#include "documents/Document.h"
#include "documents/Pages.h"
#include "documents/Paper.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		class FTableDrawing
		{
		public:
			FTableDrawing(IPaper& InPaper, FPages& InPages, const FPart& InPart)
				: Paper(InPaper), Pages(InPages), Look(InPages.LookOf()), Part(InPart), Widths(WidthsOf())
			{
			}
			FTableDrawing(const FTableDrawing&) = delete;
			FTableDrawing& operator=(const FTableDrawing&) = delete;
			FTableDrawing(FTableDrawing&&) = delete;
			FTableDrawing& operator=(FTableDrawing&&) = delete;
			~FTableDrawing() = default;

			void DrawAll()
			{
				Pages.MakeRoom((Step(Look.Plain) * 2) + 30); // the headings never stand alone at the foot of a page
				DrawHead();
				for (size_t Row = 0; Row < Part.Rows.size(); ++Row)
				{
					DrawRow(Row);
				}
				Pages.MoveDown(12);
			}

		private:
			IPaper& Paper;
			FPages& Pages;
			const FLookOnPaper& Look;
			const FPart& Part;
			const std::vector<double> Widths;

			// How wide a text is, or all there is for one that is wider.
			[[nodiscard]] double WidthIn(std::string_view Text, const FTextStyle& Style) const
			{
				const IPaper::FBeginning Fits = Paper.BeginningOf(Text, Style, Look.Inside);
				return Fits.Size < Text.size() ? Look.Inside : Fits.Width;
			}

			// How wide a cell wants to be: as its text, or as its bars at their widest.
			[[nodiscard]] double WidthOfCell(const FColumn& Head, const std::string& Said) const
			{
				const std::optional<FBarcode> Barcode = Head.bBarcode ? BarcodeOf(Said) : std::nullopt;
				return std::max(WidthIn(Said, Look.Plain), Barcode ? std::min(WidthOfBars(*Barcode), Look.Inside) : 0);
			}

			// How narrow a cell may be: no word of it is broken, unless one is wider than a third of the page, and its bars stay
			// wide enough for any scanner.
			[[nodiscard]] double LeastOfCell(const FColumn& Head, std::string_view Said) const
			{
				const std::optional<FBarcode> Barcode = Head.bBarcode ? BarcodeOf(Said) : std::nullopt;
				double Least = Barcode ? WidthOfBars(*Barcode) * 0.75 : 0;
				for (size_t At = 0; At < Said.size();)
				{
					const size_t End = std::min(Said.find(' ', At), Said.size());
					Least = std::max(Least, WidthIn(Said.substr(At, End - At), Look.Plain));
					At = End + 1;
				}
				return std::min(Least, Look.Inside / 3);
			}

			// How wide each column is: numbers as wide as their widest, the words share the rest.
			[[nodiscard]] std::vector<double> WidthsOf() const
			{
				std::vector<double> Out;
				std::vector<double> Least; // of the columns of words
				double Numbers = 0;
				double Words = 0;
				double LeastWords = 0;
				for (size_t Column = 0; Column < Part.Columns.size(); ++Column)
				{
					const FColumn& Head = Part.Columns.at(Column);
					double Widest = WidthIn(Head.Label, Look.Heading());
					double Narrowest = Head.bRight ? 0 : Widest;
					for (const std::vector<std::string>& Row : Part.Rows)
					{
						Widest = std::max(Widest, WidthOfCell(Head, Row.at(Column)));
						Narrowest = Head.bRight ? 0 : std::max(Narrowest, LeastOfCell(Head, Row.at(Column)));
					}
					Out.push_back(Widest + 14);
					Least.push_back(Head.bRight ? 0 : std::min(Narrowest, Widest) + 14);
					(Head.bRight ? Numbers : Words) += Out.back();
					LeastWords += Least.back();
				}
				// The words take what the numbers leave, however little they say; numbers alone are spread out.
				const double Left = Words > 0 ? std::max(Look.Inside - Numbers, Look.Inside * 0.3) : 0;
				// Where there is less than they want, each gets what it cannot do without first.
				const double Kept = Left < Words && LeastWords < Left ? LeastWords : 0;
				for (size_t Column = 0; Column < Out.size(); ++Column)
				{
					const double Own = Kept > 0 ? Least.at(Column) : 0;
					const bool bNumber = Part.Columns.at(Column).bRight;
					Out.at(Column) = bNumber ? Out.at(Column) * (Look.Inside - Left) / Numbers : Own + ((Out.at(Column) - Own) * (Left - Kept) / (Words - Kept));
				}
				return Out;
			}

			[[nodiscard]] double HeadDeep() const noexcept
			{
				return Step(Look.Heading()) + 10;
			}

			void DrawHead()
			{
				const FTextStyle Style = Look.Heading();
				const double Deep = HeadDeep();
				if (Look.Shape.bFilled)
				{
					Paper.FillBox(Look.Side, Pages.Down(), Look.Inside, Deep, Look.Primary);
				}
				double FromLeft = Look.Side;
				for (size_t Column = 0; Column < Widths.size(); ++Column)
				{
					const FColumn& Head = Part.Columns.at(Column);
					const double Wide = Widths.at(Column);
					Pages.WriteAt(Head.Label, Head.bRight ? FromLeft + Wide - 7 : FromLeft + 7, Pages.Down() + 5, Style, Head.bRight);
					FromLeft += Wide;
				}
				Pages.MoveDown(Deep);
				if (!Look.Shape.bFilled)
				{
					Paper.DrawLine(Look.Side, Pages.Down(), Look.Right, Pages.Down(), 1.2, Look.Primary);
				}
			}

			// One line of the table. What does not fit on the page goes on over the next ones, under the same headings.
			void DrawRow(size_t Row)
			{
				std::vector<std::vector<std::string>> Cells;
				size_t Lines = 1;
				for (size_t Column = 0; Column < Widths.size(); ++Column)
				{
					const std::string& Said = Part.Rows.at(Row).at(Column);
					Cells.push_back(Paper.LinesOf(Said, Look.Plain, Widths.at(Column) - 12));
					if (HasBars(Row, Column))
					{
						Cells.back().insert(Cells.back().begin(), LinesOfBars, std::string());
					}
					Lines = std::max(Lines, Cells.back().size());
				}
				const double One = Step(Look.Plain);
				size_t Done = 0;
				const auto NextPage = [&]
				{
					Pages.StartPage();
					DrawHead();
				};
				const bool bFirst = Pages.Down() <= Pages.Top() + HeadDeep();                                               // under the headings of a new page: there is no better place for it
				if (!bFirst && Pages.Down() + (static_cast<double>(std::min<size_t>(Lines, 8)) * One) + 8 > Pages.Bottom()) // untested (> as >=): to the point, either way
				{
					NextPage();
				}
				while (Done < Lines)
				{
					const size_t Fits = std::max<size_t>(1, static_cast<size_t>(std::max(0.0, (Pages.Bottom() - Pages.Down() - 8) / One)));
					const size_t Until = std::min(Lines, Done + Fits);
					DrawCells(Cells, Row, Done, Until);
					Done = Until;
					if (Done < Lines)
					{
						NextPage();
					}
				}
			}

			// A cell whose text stands below its bars, which take the room of so many lines of writing.
			static constexpr size_t LinesOfBars = 2;
			[[nodiscard]] bool HasBars(size_t Row, size_t Column) const
			{
				const std::optional<FBarcode> Barcode = Part.Columns.at(Column).bBarcode ? BarcodeOf(Part.Rows.at(Row).at(Column)) : std::nullopt;
				return Barcode && BarWithin(*Barcode, Widths.at(Column) - 8) > 0;
			}

			// The lines from `From` to before `Until` of each cell of a row.
			void DrawCells(const std::vector<std::vector<std::string>>& Cells, size_t Row, size_t From, size_t Until)
			{
				const double Deep = (static_cast<double>(Until - From) * Step(Look.Plain)) + 8;
				if (Look.Shape.bStripes && Row % 2 == 1)
				{
					Paper.FillBox(Look.Side, Pages.Down(), Look.Inside, Deep, Look.Secondary.Lighter(0.88F));
				}
				double FromLeft = Look.Side;
				for (size_t Column = 0; Column < Widths.size(); ++Column)
				{
					const bool bRight = Part.Columns.at(Column).bRight;
					const double Wide = Widths.at(Column);
					const std::vector<std::string>& Lines = Cells.at(Column);
					if (From == 0 && HasBars(Row, Column))
					{
						DrawBarcode(Paper, Part.Rows.at(Row).at(Column), {.FromLeft = FromLeft + 4, .Width = Wide - 8, .Place = 0}, Pages.Down() + 4, (LinesOfBars * Step(Look.Plain)) - 2);
					}
					for (size_t Line = From; Line < std::min(Until, Lines.size()); ++Line)
					{
						Pages.WriteAt(Lines.at(Line), bRight ? FromLeft + Wide - 7 : FromLeft + 7, Pages.Down() + 4 + (static_cast<double>(Line - From) * Step(Look.Plain)), Look.Plain, bRight);
					}
					FromLeft += Wide;
					if (Look.Shape.bFrames && Column + 1 < Widths.size()) // untested (without "Column + 1 < Widths.size()"; < as <=): after the last column the frame draws its side there, the same line
					{
						Paper.DrawLine(FromLeft, Pages.Down(), FromLeft, Pages.Down() + Deep, 0.6, Look.Secondary.Lighter(0.5F));
					}
				}
				if (Look.Shape.bFrames)
				{
					Pages.Frame(Look.Side, Pages.Down(), Look.Inside, Deep);
				}
				else if (!Look.Shape.bStripes)
				{
					Paper.DrawLine(Look.Side, Pages.Down() + Deep, Look.Right, Pages.Down() + Deep, 0.4, Look.Secondary.Lighter(0.7F));
				}
				Pages.MoveDown(Deep);
			}
		};

	} // namespace

	void DrawTable(IPaper& Paper, FPages& Pages, const FPart& Part)
	{
		if (!Part.Rows.empty() && !Part.Columns.empty())
		{
			FTableDrawing(Paper, Pages, Part).DrawAll();
		}
	}

} // namespace Strata::Documents

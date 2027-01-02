// Drawing the table of a document (TableDrawing.h): its headings on every page it reaches, and lines that may go on over pages.
#include "documents/TableDrawing.h"
#include "basics/Text.h"
#include "documents/Barcode.h"
#include "documents/BlockDrawing.h"
#include "documents/Document.h"
#include "documents/Pages.h"
#include "documents/Paper.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		// How wide columns are of which some say so, in hundredths (0: it does not): the others share what is left as their `Wanted`
		// widths are to each other. Together they are as wide as the table, whatever was said, and none is too narrow for a letter.
		std::vector<double> WidthsFrom(const std::vector<double>& Shares, const std::vector<double>& Wanted, double Inside)
		{
			constexpr double LeastOfOne = 5; // hundredths a column gets that the others leave nothing
			double Said = 0;
			double Others = 0;
			double Least = 0;
			for (size_t Column = 0; Column < Shares.size(); ++Column)
			{
				const bool bSaid = Shares.at(Column) > 0;
				Said += Shares.at(Column);
				Others += bSaid ? 0 : Wanted.at(Column);
				Least += bSaid ? 0 : LeastOfOne;
			}
			const double Rest = Least > 0 ? std::max(100 - Said, Least) : 0;
			const double Narrowest = std::min(20.0, Inside / static_cast<double>(2 * Shares.size()));
			std::vector<double> Out;
			double Together = 0;
			for (size_t Column = 0; Column < Shares.size(); ++Column)
			{
				const double Part = Shares.at(Column) > 0 ? Shares.at(Column) : Rest * Wanted.at(Column) / Others;
				Out.push_back(std::max(Inside * Part / (Said + Rest), Narrowest));
				Together += Out.back();
			}
			for (double& Width : Out)
			{
				Width *= Inside / Together;
			}
			return Out;
		}

		// Whether there is a number in what a column of numbers says; all languages whose letters are printed write them with these.
		constexpr bool HoldsNumber(std::string_view Said) noexcept
		{
			return Said.find_first_of("0123456789") != std::string_view::npos;
		}

		class FTableDrawing
		{
		public:
			FTableDrawing(IPaper& InPaper, FPages& InPages, const FPart& InPart)
				: Paper(InPaper), Pages(InPages), Look(InPages.LookOf()), Part(InPart), Widths(WidthsOf()), Labels(LabelsOf())
			{
			}
			FTableDrawing(const FTableDrawing&) = delete;
			FTableDrawing& operator=(const FTableDrawing&) = delete;
			FTableDrawing(FTableDrawing&&) = delete;
			FTableDrawing& operator=(FTableDrawing&&) = delete;
			~FTableDrawing() = default;

			// How much room it needs to begin on a page: its headings never stand alone at the foot of one.
			[[nodiscard]] double RoomToBegin() const noexcept
			{
				return HeadDeep() + (Step(Look.Plain) * 2) + 20 - Step(Look.Heading());
			}

			void DrawAll()
			{
				Pages.MakeRoom(RoomToBegin());
				if (!Part.Bands.empty() && Part.Bands.front().Before == 0)
				{
					Pages.MakeRoom(std::min(HeadDeep() + DeepOfBand(Part.Bands.front()) + RoomOfRow(LinesOfRow(0)), Pages.Bottom() - Pages.Top()));
				}
				DrawHead();
				size_t Band = 0;
				const auto DrawBands = [&](size_t Before)
				{
					for (; Band < Part.Bands.size() && Part.Bands.at(Band).Before == Before; ++Band)
					{
						DrawBand(Part.Bands.at(Band));
					}
				};
				for (size_t Row = 0; Row < Part.Rows.size(); ++Row)
				{
					DrawBands(Row);
					DrawRow(Row);
				}
				DrawBands(Part.Rows.size());
				Pages.MoveDown(12);
			}

		private:
			IPaper& Paper;
			FPages& Pages;
			const FLookOnPaper& Look;
			const FPart& Part;
			const std::vector<double> Widths;
			const std::vector<std::vector<std::string>> Labels; // the lines of each column's heading

			// How wide a text is, or all there is for one that is wider.
			[[nodiscard]] double WidthIn(std::string_view Text, const FTextStyle& Style) const
			{
				const IPaper::FBeginning Fits = Paper.BeginningOf(Text, Style, Look.Inside);
				return Fits.Size < Text.size() ? Look.Inside : Fits.Width;
			}

			// The bars of a cell, where it has any.
			[[nodiscard]] std::optional<FBarcode> BarsOf(size_t Row, size_t Column) const
			{
				const FColumn& Head = Part.Columns.at(Column);
				return Head.bBarcode && !Head.StandIns.contains(Row) ? BarcodeOf(Part.Rows.at(Row).at(Column)) : std::nullopt;
			}

			// How wide a cell wants to be: as its text, or as its bars at their widest.
			[[nodiscard]] double WidthOfCell(size_t Row, size_t Column) const
			{
				const std::optional<FBarcode> Barcode = BarsOf(Row, Column);
				return std::max(WidthIn(Part.Rows.at(Row).at(Column), Look.Plain), Barcode ? std::min(WidthOfBars(*Barcode), Look.Inside) : 0);
			}

			// How narrow a cell may be: no word of it is broken, unless one is wider than a third of the page, and its bars stay
			// wide enough for any scanner.
			[[nodiscard]] double LeastOfCell(size_t Row, size_t Column) const
			{
				const std::string_view Said = Part.Rows.at(Row).at(Column);
				const std::optional<FBarcode> Barcode = BarsOf(Row, Column);
				double Least = Barcode ? WidthOfBars(*Barcode) * 0.75 : 0;
				for (size_t At = 0; At < Said.size();)
				{
					const size_t End = std::min(Said.find(' ', At), Said.size());
					Least = std::max(Least, WidthIn(Said.substr(At, End - At), Look.Plain));
					At = End + 1;
				}
				return std::min(Least, Look.Inside / 3);
			}

			// How wide each column is: as the layout says, or as what stands in it wants.
			[[nodiscard]] std::vector<double> WidthsOf() const
			{
				const std::vector<double> Wanted = WidthsWanted();
				std::vector<double> Shares;
				for (const FColumn& Head : Part.Columns)
				{
					Shares.push_back(Head.Share);
				}
				const bool bSaid = std::ranges::any_of(Shares, [](double Share) noexcept
				{ return Share > 0; });
				return bSaid ? WidthsFrom(Shares, Wanted, Look.Inside) : Wanted;
			}

			// How wide the sums of a column are at the most.
			[[nodiscard]] double WidestSum(size_t Column) const
			{
				double Widest = 0;
				for (const FBand& Band : Part.Bands)
				{
					Widest = std::max(Widest, Band.Cells.empty() ? 0 : WidthIn(Band.Cells.at(Column), Look.Bold));
				}
				return Widest;
			}

			// Numbers as wide as their widest, the words share the rest.
			[[nodiscard]] std::vector<double> WidthsWanted() const
			{
				std::vector<double> Out;
				std::vector<double> Least; // of the columns of words
				double Numbers = 0;
				double Words = 0;
				double LeastWords = 0;
				for (size_t Column = 0; Column < Part.Columns.size(); ++Column)
				{
					const FColumn& Head = Part.Columns.at(Column);
					double Widest = std::max(WidthIn(Head.Label, Look.Heading()), WidestSum(Column));
					double Narrowest = Head.bRight ? 0 : Widest;
					for (size_t Row = 0; Row < Part.Rows.size(); ++Row)
					{
						Widest = std::max(Widest, WidthOfCell(Row, Column));
						Narrowest = Head.bRight ? 0 : std::max(Narrowest, LeastOfCell(Row, Column));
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

			// A long heading goes on in more lines, three at the most, and no more than leave room for a line of the table on a low page.
			[[nodiscard]] std::vector<std::vector<std::string>> LabelsOf() const
			{
				const double Room = Pages.Bottom() - Pages.Top() - 10 - Step(Look.Plain) - 8;
				const auto Most = static_cast<size_t>(std::clamp(Room / Step(Look.Heading()), 1.0, 3.0));
				std::vector<std::vector<std::string>> Out;
				for (size_t Column = 0; Column < Widths.size(); ++Column)
				{
					Out.push_back(Paper.LinesOf(Part.Columns.at(Column).Label, Look.Heading(), Widths.at(Column) - 12, Most));
				}
				return Out;
			}
			[[nodiscard]] double HeadDeep() const noexcept
			{
				size_t Lines = 1;
				for (const std::vector<std::string>& Label : Labels)
				{
					Lines = std::max(Lines, Label.size());
				}
				return (static_cast<double>(Lines) * Step(Look.Heading())) + 10;
			}

			// The lines of a cell, or of a sum with its words. In a column of numbers none is broken: marks stand for one wider than it.
			[[nodiscard]] std::vector<std::string> LinesWithin(const std::string& Said, size_t Column, const FTextStyle& Style, size_t Most) const
			{
				const double Wide = Widths.at(Column) - 12;
				std::vector<std::string> Lines = Paper.LinesOf(Said, Style, Wide, Most);
				if (Part.Columns.at(Column).bRight && Lines.size() > 1)
				{
					std::string Whole;
					for (const std::string& Word : Core::Split(Said, ' '))
					{
						const bool bRoom = !HoldsNumber(Word) || Paper.BeginningOf(Word, Style, Wide).Size == Word.size();
						Whole += (Whole.empty() ? "" : " ") + (bRoom ? Word : MarksWithin(Paper, Style, Wide));
					}
					Lines = Paper.LinesOf(Whole, Style, Wide, Most);
				}
				return Lines;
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
					const bool bRight = Part.Columns.at(Column).bRight;
					const double Wide = Widths.at(Column);
					WriteUnder(Labels.at(Column), bRight ? FromLeft + Wide - 7 : FromLeft + 7, Pages.Down() + 5, Style, bRight);
					FromLeft += Wide;
				}
				Pages.MoveDown(Deep);
				if (!Look.Shape.bFilled)
				{
					Paper.DrawLine(Look.Side, Pages.Down(), Look.Right, Pages.Down(), 1.2, Look.Primary);
				}
			}

			void NextPage()
			{
				Pages.StartPage();
				DrawHead();
			}

			// The name of a group, which the first line of it follows on the same page, or a line of sums.
			void DrawBand(const FBand& Band)
			{
				const bool bSums = !Band.Cells.empty();
				const FTextStyle Style = StyleOfBand(Band);
				const double Deep = DeepOfBand(Band);
				const double Needed = Deep + (bSums ? 0 : RoomOfRow(LinesOfRow(Band.Before)));
				const bool bFirst = Pages.Down() <= Pages.Top() + HeadDeep();
				if (!bFirst && Pages.Down() + Needed > Pages.Bottom()) // untested (> as >=): to the point, either way
				{
					NextPage();
				}
				const double Top = Pages.Down();
				if (!bSums)
				{
					WriteUnder(LinesOfName(Band), Look.Side + 7, Top + 4, Style, false);
				}
				double FromLeft = Look.Side;
				for (size_t Column = 0; Column < Band.Cells.size(); ++Column)
				{
					const bool bRight = Part.Columns.at(Column).bRight;
					const double Wide = Widths.at(Column);
					WriteUnder(LinesOfSum(Band, Column), bRight ? FromLeft + Wide - 7 : FromLeft + 7, Top + 4, Style, bRight);
					FromLeft += Wide;
				}
				Paper.DrawLine(Look.Side, Top + Deep, Look.Right, Top + Deep, 0.8, Look.Primary);
				Pages.MoveDown(Deep);
			}

			[[nodiscard]] FTextStyle StyleOfBand(const FBand& Band) const noexcept
			{
				return Band.Cells.empty() ? Look.InPrimary(Look.Bold.Size) : Look.Bold;
			}

			// Of the name of a group, and of a sum with its words, no more than two lines are written.
			static constexpr size_t MostLines = 2;
			[[nodiscard]] std::vector<std::string> LinesOfName(const FBand& Band) const
			{
				return Paper.LinesOf(Band.Heading, StyleOfBand(Band), Look.Inside - 14, MostLines);
			}
			// Where words leave the number behind them no room, marks stand for it all; words without a number are left out there.
			[[nodiscard]] std::vector<std::string> LinesOfSum(const FBand& Band, size_t Column) const
			{
				const FTextStyle Style = StyleOfBand(Band);
				const std::string& Said = Band.Cells.at(Column);
				std::vector<std::string> Lines = LinesWithin(Said, Column, Style, MostLines + 1);
				if (Lines.size() > MostLines && Part.Columns.at(Column).bRight)
				{
					Lines.assign(1, HoldsNumber(Said) ? MarksWithin(Paper, Style, Widths.at(Column) - 12) : std::string());
				}
				Lines.resize(std::min(Lines.size(), MostLines));
				return Lines;
			}
			[[nodiscard]] double DeepOfBand(const FBand& Band) const
			{
				size_t Lines = Band.Cells.empty() ? LinesOfName(Band).size() : 1;
				for (size_t Column = 0; Column < Band.Cells.size(); ++Column)
				{
					Lines = std::max(Lines, LinesOfSum(Band, Column).size());
				}
				return (static_cast<double>(Lines) * Step(Look.Bold)) + 8;
			}

			void WriteUnder(const std::vector<std::string>& Lines, double FromLeft, double Top, const FTextStyle& Style, bool bToRight)
			{
				for (const std::string& Line : Lines)
				{
					Pages.WriteAt(Line, FromLeft, Top, Style, bToRight);
					Top += Step(Style);
				}
			}

			// The lines of each cell of a row, and how many the deepest has.
			struct FRowLines
			{
				std::vector<std::vector<std::string>> Cells{};
				size_t Most = 1;
			};
			[[nodiscard]] FRowLines LinesOfRow(size_t Row) const
			{
				FRowLines Out;
				for (size_t Column = 0; Column < Widths.size(); ++Column)
				{
					std::vector<std::string>& Lines = Out.Cells.emplace_back(LinesWithin(Part.Rows.at(Row).at(Column), Column, Look.Plain, SIZE_MAX));
					if (HasBars(Row, Column))
					{
						Lines.insert(Lines.begin(), LinesOfBars, std::string());
					}
					Out.Most = std::max(Out.Most, Lines.size());
				}
				return Out;
			}
			// The room a row begins in: all of a short one.
			[[nodiscard]] double RoomOfRow(const FRowLines& Lines) const noexcept
			{
				return (static_cast<double>(std::min<size_t>(Lines.Most, 8)) * Step(Look.Plain)) + 8;
			}

			// One line of the table. What does not fit on the page goes on over the next ones, under the same headings.
			void DrawRow(size_t Row)
			{
				const FRowLines Lines = LinesOfRow(Row);
				size_t Done = 0;
				const bool bFirst = Pages.Down() <= Pages.Top() + HeadDeep();    // under the headings of a new page: there is no better place for it
				if (!bFirst && Pages.Down() + RoomOfRow(Lines) > Pages.Bottom()) // untested (> as >=): to the point, either way
				{
					NextPage();
				}
				while (Done < Lines.Most)
				{
					const size_t Fits = std::max<size_t>(1, static_cast<size_t>(std::max(0.0, (Pages.Bottom() - Pages.Down() - 8) / Step(Look.Plain))));
					const size_t Until = std::min(Lines.Most, Done + Fits);
					DrawCells(Lines.Cells, Row, Done, Until);
					Done = Until;
					if (Done < Lines.Most)
					{
						NextPage();
					}
				}
			}

			// A cell whose text stands below its bars, which take the room of so many lines of writing.
			static constexpr size_t LinesOfBars = 2;
			[[nodiscard]] bool HasBars(size_t Row, size_t Column) const
			{
				const std::optional<FBarcode> Barcode = BarsOf(Row, Column);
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

		// What is behind the cells of a row of the layout's own table, as deep as it goes on a page, and the line below it.
		struct FRowPlace
		{
			double Top = 0, Deep = 0;
		};
		void DrawCellGrounds(IPaper& Paper, const FLookOnPaper& Look, const std::vector<FCell>& Row, const std::vector<double>& Widths, const FRowPlace& Place)
		{
			double FromLeft = Look.Side;
			for (size_t At = 0; At < Row.size(); ++At)
			{
				const FCell& Cell = Row.at(At);
				const std::optional<FColor> Ground = Cell.bHeading && Look.Shape.bFilled && !Cell.Words.Ground ? std::optional(Look.Primary) : Cell.Words.Ground;
				if (Ground)
				{
					Paper.FillBox(FromLeft, Place.Top, Widths.at(At), Place.Deep, *Ground);
				}
				FromLeft += Widths.at(At);
			}
			Paper.DrawLine(Look.Side, Place.Top + Place.Deep, Look.Right, Place.Top + Place.Deep, 0.4, Look.Secondary.Lighter(0.7F));
		}

		// How the words of a cell look: a heading on a ground of its own as can be read there, not on the company's colour.
		FTextStyle StyleOfCell(const FLookOnPaper& Look, const FCell& Cell) noexcept
		{
			FTextStyle Style = Cell.bHeading ? Look.Heading() : Look.Plain;
			if (Cell.bHeading && Cell.Words.Ground)
			{
				Style.Color = Cell.Words.Ground->IsDark() ? White : Look.Primary;
			}
			Style.Size = Cell.Words.Size > 0 ? Cell.Words.Size : Style.Size;
			Style.Color = Cell.Words.Color.value_or(Style.Color);
			return Style;
		}

		std::vector<double> WidthsOfGrid(const FLookOnPaper& Look, const FGrid& Grid)
		{
			return WidthsFrom(Grid.Shares, std::vector<double>(Grid.Shares.size(), 1), Look.Inside);
		}

		// The cells of a row of the layout's own table in strips, with white around their words.
		std::vector<FStripColumn> ColumnsOfCells(IPaper& Paper, const FPages& Pages, const std::vector<FCell>& Row, const std::vector<double>& Widths)
		{
			constexpr double Beside = 6, Above = 4;
			const FLookOnPaper& Look = Pages.LookOf();
			std::vector<FStripColumn> Out;
			double FromLeft = Look.Side;
			for (size_t At = 0; At < Row.size(); ++At)
			{
				const FCell& Cell = Row.at(At);
				FStripColumn& Column = Out.emplace_back(FStripColumn{.FromLeft = FromLeft + Beside, .Width = std::max(Widths.at(At) - (2 * Beside), 1.0), .Strips = {}});
				FStrip& First = Column.Strips.emplace_back();
				First.Deep = Above;
				First.bStays = true;
				AddSentence(Paper, Cell.Words, StyleOfCell(Look, Cell), {.FromLeft = 0, .Width = Column.Width}, Column.Strips);
				FStrip& Last = Column.Strips.emplace_back();
				Last.bGap = !Cell.Words.Runs.empty();
				Last.Deep = Last.bGap ? Above : Above + Step(Look.Plain); // an empty cell is as deep as a line
				KeepTogether(Column.Strips, Pages.Bottom() - Pages.Top(), 0);
				FromLeft += Widths.at(At);
			}
			return Out;
		}

	} // namespace

	double HeadOfTable(IPaper& Paper, FPages& Pages, const FPart& Part)
	{
		return FTableDrawing(Paper, Pages, Part).RoomToBegin();
	}

	double HeadOfGrid(IPaper& Paper, const FPages& Pages, const FGrid& Grid)
	{
		return HeadOfColumns(ColumnsOfCells(Paper, Pages, Grid.Rows.front(), WidthsOfGrid(Pages.LookOf(), Grid)));
	}

	void DrawTable(IPaper& Paper, FPages& Pages, const FPart& Part)
	{
		if (!Part.Rows.empty() && !Part.Columns.empty())
		{
			FTableDrawing(Paper, Pages, Part).DrawAll();
		}
	}

	void DrawGrid(IPaper& Paper, FPages& Pages, const FGrid& Grid)
	{
		const FLookOnPaper& Look = Pages.LookOf();
		const double Together = (8 * Step(Look.Plain)) + 8; // eight lines, as in a table of records
		const std::vector<double> Widths = WidthsOfGrid(Look, Grid);
		for (const std::vector<FCell>& Row : Grid.Rows)
		{
			DrawStrips(Paper, Pages, ColumnsOfCells(Paper, Pages, Row, Widths), Together, [&](double Top, double Deep)
			{ DrawCellGrounds(Paper, Look, Row, Widths, {.Top = Top, .Deep = Deep}); });
		}
		Pages.MoveDown(12);
	}

} // namespace Strata::Documents

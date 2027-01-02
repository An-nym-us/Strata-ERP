// Cutting writing into strips and putting them on the pages (BlockDrawing.h).
#include "documents/BlockDrawing.h"
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/Pages.h"
#include "documents/Paper.h"
#include "documents/SquareCode.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		// Puts the words of a sentence on lines, whatever looks they have: a word may change its look within itself, and is broken only
		// where it is wider than a line.
		class FSentenceBreaking
		{
		public:
			FSentenceBreaking(IPaper& InPaper, const FSentence& InSentence, const FTextStyle& InPlain, const FLineRoom& InRoom, FStrips& InOut) noexcept
				: Paper(InPaper), Sentence(InSentence), Plain(InPlain), Room(InRoom), Out(InOut)
			{
			}
			FSentenceBreaking(const FSentenceBreaking&) = delete;
			FSentenceBreaking& operator=(const FSentenceBreaking&) = delete;
			FSentenceBreaking(FSentenceBreaking&&) = delete;
			FSentenceBreaking& operator=(FSentenceBreaking&&) = delete;
			~FSentenceBreaking() = default;

			void Break()
			{
				for (const FRun& Run : Sentence.Runs)
				{
					AddRun(Run);
				}
				EndWord();
				if (!Line.empty())
				{
					EndLine();
				}
			}

		private:
			IPaper& Paper;
			const FSentence& Sentence;
			const FTextStyle& Plain;
			const FLineRoom& Room;
			FStrips& Out;
			std::vector<FPiece> Word{}, Line{}, Blanks{}; // the last: those before the word, each as its own run looks
			double WordWide = 0, Used = 0, Gap = 0;       // the last: how wide those blanks are
			double Tallest = 0;                           // of the letters on the line

			[[nodiscard]] FPiece PieceOf(const FRun& Run) const
			{
				FPiece Piece;
				Piece.Style = Plain;
				Piece.Style.Size = Run.Size > 0 ? Run.Size : Plain.Size;
				Piece.Style.bBold = Plain.bBold || Run.bBold;
				Piece.Style.bItalic = Run.bItalic;
				Piece.Style.Color = Run.Color.value_or(Plain.Color);
				Piece.bUnderlined = Run.bUnderlined;
				Piece.Ground = Run.Ground;
				return Piece;
			}

			void AddRun(const FRun& Run)
			{
				const FPiece Look = PieceOf(Run);
				if (Run.bNumber)
				{
					AddNumber(Run.Text, Look);
					return;
				}
				const double Blank = Paper.WidthOf(" ", Look.Style);
				std::string_view Text = Run.Text;
				while (!Text.empty())
				{
					const size_t End = std::min(Text.find_first_of(" \r\n"), Text.size());
					AddLetters(Text.substr(0, End), Look);
					Text.remove_prefix(End);
					if (Text.empty())
					{
						break;
					}
					EndWord();
					if (Text.front() == ' ')
					{
						AddBlank(Look, Blank);
						Text.remove_prefix(1);
						continue;
					}
					Tallest = std::max(Tallest, Look.Style.Size);
					EndLine();
					Text.remove_prefix(SizeOfLineEnd(Text));
				}
			}

			// A number goes on with the word before it where there is room for all of it, and else begins a line.
			void AddNumber(const std::string& Number, const FPiece& Look)
			{
				const bool bRoom = Paper.BeginningOf(Number, Look.Style, Room.Width).Size == Number.size();
				const std::string Said = bRoom ? Number : MarksWithin(Paper, Look.Style, Room.Width);
				if (WordWide + Paper.WidthOf(Said, Look.Style) > Room.Width + Hair)
				{
					EndWord();
				}
				AddLetters(Said, Look);
			}

			void AddBlank(const FPiece& Look, double Wide)
			{
				if (Blanks.empty() || !IsAlike(Blanks.back(), Look))
				{
					Blanks.push_back(Look);
				}
				Blanks.back().Text += ' ';
				Blanks.back().Width += Wide;
				Gap += Wide;
			}

			// Letters without a blank, which go on with the word before them. One wider than a line fills lines of its own.
			void AddLetters(std::string_view Letters, const FPiece& Look)
			{
				while (!Letters.empty())
				{
					const IPaper::FBeginning Fits = Paper.BeginningOf(Letters, Look.Style, Room.Width - WordWide);
					const bool bFits = WordWide + Fits.Width <= Room.Width + Hair;
					if (bFits || Word.empty())
					{
						Core::FWorkMeasure::CountAnswer(sizeof(FPiece) + Fits.Size);
						Word.push_back(Look);
						Word.back().Text = Letters.substr(0, Fits.Size);
						Word.back().Width = Fits.Width;
						WordWide += Fits.Width;
						Letters.remove_prefix(Fits.Size);
					}
					if (!bFits || !Letters.empty())
					{
						EndWord();
						EndLine();
					}
				}
			}
			static constexpr double Hair = 0.001; // widths added up one by one may come out a hair wider than all at once

			static bool IsAlike(const FPiece& Left, const FPiece& Right) noexcept
			{
				const auto Same = [](const FColor& One, const FColor& Other) noexcept
				{ return Detail::IsExactly(One.Red, Other.Red) && Detail::IsExactly(One.Green, Other.Green) && Detail::IsExactly(One.Blue, Other.Blue); };
				return Detail::IsExactly(Left.Style.Size, Right.Style.Size) && Left.Style.bBold == Right.Style.bBold && Left.Style.bItalic == Right.Style.bItalic && Left.bUnderlined == Right.bUnderlined &&
				       Same(Left.Style.Color, Right.Style.Color) && Left.Ground.has_value() == Right.Ground.has_value() && Same(Left.Ground.value_or(FColor{}), Right.Ground.value_or(FColor{}));
			}

			// The word goes on the line, or begins the next one. Blanks begin none.
			void EndWord()
			{
				if (Word.empty())
				{
					return;
				}
				if (!Line.empty() && Used + Gap + WordWide > Room.Width + Hair)
				{
					EndLine();
				}
				if (!Line.empty())
				{
					std::ranges::for_each(Blanks, [this](FPiece& Piece)
					{ PutOnLine(Piece); });
				}
				for (FPiece& Piece : Word)
				{
					Tallest = std::max(Tallest, Piece.Style.Size);
					PutOnLine(Piece);
				}
				Word.clear();
				Blanks.clear();
				WordWide = Gap = 0;
			}

			// What looks as what is before it is written at one go with that.
			void PutOnLine(FPiece& Piece)
			{
				const double Wide = Piece.Width;
				if (!Line.empty() && IsAlike(Line.back(), Piece))
				{
					Line.back().Text += Piece.Text;
					Line.back().Width += Wide;
				}
				else
				{
					Piece.FromLeft = Used;
					Line.push_back(std::move(Piece));
				}
				Used += Wide;
			}

			void EndLine()
			{
				const double Size = Tallest > 0 ? Tallest : Plain.Size;
				const double Free = std::max(Room.Width - Used, 0.0);
				const double Shift = Sentence.Align == EAlign::Left ? 0 : Free / (Sentence.Align == EAlign::Middle ? 2 : 1);
				for (FPiece& Piece : Line)
				{
					Piece.FromLeft += Room.FromLeft + Shift;
				}
				Core::FWorkMeasure::CountAnswer(sizeof(FStrip)); // a line of nothing takes a place in the list, too
				FStrip& Strip = Out.emplace_back();
				Strip.Deep = Size * 1.4;
				Strip.Pieces = std::exchange(Line, {});
				Used = Gap = Tallest = 0;
				Blanks.clear();
			}
		};

		constexpr double SignatureDeep = 40; // room to sign in
		constexpr double DeepOfList = 22;    // how far a list stands in from what it is in
		constexpr double BesideNote = 12;    // between the edge of a note and its words
		constexpr double BetweenColumns = 16;
		constexpr double Below = 10;    // white below a paragraph
		constexpr double AboveNote = 6; // and in a note above and below its words

		// How far what stands in a note is from its edges, less where the column is narrow.
		double BesideIn(const FBlock& Block, double Width) noexcept
		{
			return Block.Note ? std::min(BesideNote, Width / 8) : 0;
		}

		FStrip Gap(double Deep) noexcept
		{
			FStrip Out;
			Out.Deep = Deep;
			Out.bGap = true;
			return Out;
		}

		// The strips of a column of blocks.
		class FStripping
		{
		public:
			FStripping(IPaper& InPaper, const FPages& Pages, double InWidth) noexcept
				: Paper(InPaper), Look(Pages.LookOf()), Width(InWidth), Highest(std::max(Pages.Bottom() - Pages.Top(), 20.0))
			{
			}
			FStripping(const FStripping&) = delete;
			FStripping& operator=(const FStripping&) = delete;
			FStripping(FStripping&&) = delete;
			FStripping& operator=(FStripping&&) = delete;
			~FStripping() = default;

			FStrips StripsOf(const FBlocks& Blocks, double After)
			{
				for (size_t At = 0; At < Blocks.size(); ++At)
				{
					const FBlock& Block = Blocks.at(At);
					const FBlock* const Next = At + 1 < Blocks.size() ? &Blocks.at(At + 1) : nullptr;
					const size_t First = Out.size();
					if (Block.Note && (At == 0 || Blocks.at(At - 1).Note != Block.Note))
					{
						Out.push_back(Gap(AboveNote));
						Out.back().bGap = false; // it is of the note, also where that begins a page, and never without a line of it
						Out.back().bStays = true;
					}
					AddBlock(Block);
					const bool bListGoesOn = Next != nullptr && Block.Deep > 0 && Next->Deep > 0;
					const bool bNoteEnds = Block.Note && (Next == nullptr || Next->Note != Block.Note);
					Out.push_back(Gap(bNoteEnds ? AboveNote : (bListGoesOn ? 2 : Below)));
					for (size_t Strip = First; Strip < Out.size(); ++Strip)
					{
						Out.at(Strip).Note = Block.Note;
					}
					if (bNoteEnds)
					{
						Out.push_back(Gap(Below));
					}
				}
				KeepTogether(Out, Highest, After);
				return std::move(Out);
			}

		private:
			IPaper& Paper;
			const FLookOnPaper& Look;
			const double Width, Highest;
			FStrips Out{};

			[[nodiscard]] FTextStyle StyleOf(const FBlock& Block) const noexcept
			{
				static constexpr std::array<double, 4> Sizes{{0, 18, 14, 11}};
				FTextStyle Style = Block.Heading > 0 ? Look.InPrimary(Sizes.at(Block.Heading)) : Look.Plain;
				Style.Size = Block.Words.Size > 0 ? Block.Words.Size : Style.Size;
				Style.Color = Block.Words.Color.value_or(Style.Color);
				return Style;
			}

			void AddBlock(const FBlock& Block)
			{
				const double Edge = BesideIn(Block, Width);
				const double In = std::min(Edge + (DeepOfList * Block.Deep), Width / 2); // half of a narrow column is left for words
				const FLineRoom Room{.FromLeft = In, .Width = std::max(Width - In - Edge, 1.0)};
				const double Tallest = Highest - (Block.Note ? AboveNote + 1 : 0);
				if (Block.Kind == FBlock::EKind::Words)
				{
					AddWords(Block, Room);
					return;
				}
				FStrip& Strip = Out.emplace_back();
				Strip.Drawn = &Block;
				if (Block.Kind == FBlock::EKind::Rule)
				{
					Strip.Deep = 2;
				}
				else if (Block.Kind == FBlock::EKind::Picture)
				{
					Strip.Placed = PlacedIn(Block, Room.Width, Tallest);
					Strip.Deep = Strip.Placed.Height;
				}
				else if (Block.Kind == FBlock::EKind::Signature)
				{
					Strip.Deep = std::min(SignatureDeep, Tallest);
					Strip.bStays = !Block.Words.Runs.empty();
					Strip.Placed.Width = std::min(Room.Width, 180.0);
					const FLineRoom Under{.FromLeft = Room.FromLeft + PlaceOf(Block.Words.Align, Room.Width - Strip.Placed.Width), .Width = Strip.Placed.Width};
					AddSentence(Paper, Block.Words, Look.Small, Under, Out); // `Strip` may have moved: it is not used from here on
				}
				else
				{
					AddSquare(Block, Room, Tallest);
				}
			}

			void AddWords(const FBlock& Block, const FLineRoom& Room)
			{
				const FTextStyle Style = StyleOf(Block);
				const size_t First = Out.size();
				AddSentence(Paper, Block.Words, Style, Room, Out);
				for (size_t Strip = First; Strip < Out.size(); ++Strip)
				{
					Out.at(Strip).Ground = Block.Words.Ground;
					Out.at(Strip).bStays = Block.Heading > 0;
				}
				if (!Block.Mark.empty() && Out.size() > First)
				{
					FPiece Mark;
					Mark.Text = Block.Mark;
					Mark.Style = Style;
					Mark.Width = Paper.WidthOf(Mark.Text, Style);
					Mark.FromLeft = std::max(Room.FromLeft - std::max(Mark.Width + 4, DeepOfList - 8), 0.0); // a long number stands further out
					Out.at(First).Pieces.push_back(std::move(Mark));
				}
			}

			// The code, or its text where no scanner could read it.
			void AddSquare(const FBlock& Block, const FLineRoom& Room, double Tallest)
			{
				const double Side = std::min({Block.Width, Room.Width, Tallest});
				if (CanDrawSquareCode(Block.Words.Runs.front().Text, Side))
				{
					Out.back().Placed = {.Width = Side, .Height = Side};
					Out.back().Deep = Side;
					return;
				}
				Out.pop_back();
				AddWords(Block, Room);
			}

		public:
			// How far from the left something stands that leaves so much free.
			static constexpr double PlaceOf(EAlign Align, double Free) noexcept
			{
				return Align == EAlign::Left ? 0 : Free / (Align == EAlign::Middle ? 2 : 1);
			}
		};

		// Puts columns of strips on the pages.
		class FStripDrawing
		{
		public:
			FStripDrawing(IPaper& InPaper, FPages& InPages, const std::vector<FStripColumn>& InColumns)
				: Paper(InPaper), Pages(InPages), Columns(InColumns), Done(InColumns.size(), 0)
			{
			}
			FStripDrawing(const FStripDrawing&) = delete;
			FStripDrawing& operator=(const FStripDrawing&) = delete;
			FStripDrawing(FStripDrawing&&) = delete;
			FStripDrawing& operator=(FStripDrawing&&) = delete;
			~FStripDrawing() = default;

			void DrawAll(double Together, const std::function<void(double, double)>& Behind)
			{
				if (const double Whole = Deepest(); Whole <= std::min(Together, Pages.Bottom() - Pages.Top()))
				{
					Pages.MakeRoom(Whole);
				}
				while (!IsDone())
				{
					const double Top = Pages.Down();
					const std::vector<size_t> From = Done;
					double Deep = 0;
					for (size_t Column = 0; Column < Columns.size(); ++Column)
					{
						Deep = std::max(Deep, GoOn(Column, Top));
					}
					if (Behind && Deep > 0)
					{
						Behind(Top, Deep);
					}
					for (size_t Column = 0; Column < Columns.size(); ++Column)
					{
						DrawColumn(Columns.at(Column), From.at(Column), Done.at(Column), Top);
					}
					Pages.MoveDown(Deep);
					if (!IsDone())
					{
						Pages.StartPage();
					}
				}
			}

		private:
			IPaper& Paper;
			FPages& Pages;
			const std::vector<FStripColumn>& Columns;
			std::vector<size_t> Done; // how many strips of each are on the pages

			[[nodiscard]] double Deepest() const noexcept
			{
				double Out = 0;
				for (const FStripColumn& Column : Columns)
				{
					double Deep = 0;
					for (const FStrip& Strip : Column.Strips)
					{
						Deep += Strip.Deep;
					}
					Out = std::max(Out, Deep);
				}
				return Out;
			}
			[[nodiscard]] bool IsDone() const
			{
				for (size_t Column = 0; Column < Columns.size(); ++Column)
				{
					if (Done.at(Column) < Columns.at(Column).Strips.size())
					{
						return false;
					}
				}
				return true;
			}

			// How deep the strips of a column are that still fit on the page, which are then done. At the head of a page one goes on it
			// however deep it is, so that this comes to an end; white that does not fit, or would begin a page, is left out.
			double GoOn(size_t Column, double Top)
			{
				const FStrips& Strips = Columns.at(Column).Strips;
				size_t& Next = Done.at(Column);
				const bool bHead = Top <= Pages.Top();
				double Deep = 0;
				bool bAny = false;
				for (; Next < Strips.size(); ++Next)
				{
					const FStrip& Strip = Strips.at(Next);
					const bool bFits = Top + Deep + Strip.Deep + Strip.Needs <= Pages.Bottom();
					if (Strip.bGap)
					{
						Deep += bFits && (bAny || !bHead) ? Strip.Deep : 0;
						continue;
					}
					if (!bFits && (bAny || !bHead))
					{
						break;
					}
					bAny = true;
					Deep += Strip.Deep;
				}
				return Deep;
			}

			void DrawColumn(const FStripColumn& Column, size_t From, size_t Until, double Top)
			{
				const bool bHead = Top <= Pages.Top();
				bool bAny = false;
				const FNote* Shown = nullptr;
				for (size_t At = From; At < Until; ++At)
				{
					const FStrip& Strip = Column.Strips.at(At);
					const bool bLeftOut = Strip.bGap && ((bHead && !bAny) || Top + Strip.Deep > Pages.Bottom());
					if (bLeftOut)
					{
						continue;
					}
					bAny = true;
					if (Strip.Note && Strip.Note.get() != Shown)
					{
						DrawNote(Column, At, Until, Top);
					}
					Shown = Strip.Note.get();
					DrawStrip(Column, Strip, Top);
					Top += Strip.Deep;
				}
			}

			// What is behind a note and its edge, as deep as it goes on this page: drawn at one go, or fine lines show between the strips.
			void DrawNote(const FStripColumn& Column, size_t From, size_t Until, double Top)
			{
				const FNote* const Note = Column.Strips.at(From).Note.get();
				double Deep = 0;
				for (size_t At = From; At < Until && Column.Strips.at(At).Note.get() == Note; ++At)
				{
					const FStrip& Strip = Column.Strips.at(At);
					Deep += Strip.bGap && Top + Deep + Strip.Deep > Pages.Bottom() ? 0 : Strip.Deep;
				}
				Paper.FillBox(Column.FromLeft, Top, Column.Width, Deep, Note->Ground);
				Paper.FillBox(Column.FromLeft, Top, EdgeOfNote, Deep, Note->Edge);
			}
			static constexpr double EdgeOfNote = 3;

			void DrawStrip(const FStripColumn& Column, const FStrip& Strip, double Top)
			{
				if (Strip.Ground)
				{
					const double Edge = Strip.Note ? EdgeOfNote : 0; // which is seen beside the ground of a paragraph
					Paper.FillBox(Column.FromLeft + Edge, Top, Column.Width - Edge, Strip.Deep, *Strip.Ground);
				}
				if (Strip.Drawn != nullptr)
				{
					DrawBlock(Column, Strip, Top);
				}
				const double Size = Strip.Deep / 1.4; // of the tallest letters: all stand on one line
				for (const FPiece& Piece : Strip.Pieces)
				{
					const double FromLeft = Column.FromLeft + Piece.FromLeft;
					if (Piece.Ground)
					{
						Paper.FillBox(FromLeft, Top, Piece.Width, Strip.Deep, *Piece.Ground);
					}
					Pages.WriteAt(Piece.Text, FromLeft, Top + ((Size - Piece.Style.Size) * 1.05), Piece.Style);
					if (Piece.bUnderlined)
					{
						const double Under = Top + (Size * 1.05) + (Piece.Style.Size * 0.12);
						Paper.DrawLine(FromLeft, Under, FromLeft + Piece.Width, Under, Piece.Style.Size * 0.05, Piece.Style.Color);
					}
				}
			}

			void DrawBlock(const FStripColumn& Column, const FStrip& Strip, double Top)
			{
				const FBlock& Block = *Strip.Drawn;
				const FLookOnPaper& Look = Pages.LookOf();
				const double In = BesideIn(Block, Column.Width);
				const double Wide = Column.Width - (2 * In);
				const double FromLeft = Column.FromLeft + In + FStripping::PlaceOf(Block.Words.Align, Wide - Strip.Placed.Width);
				if (Block.Kind == FBlock::EKind::Rule)
				{
					Paper.DrawLine(Column.FromLeft + In, Top + 1, Column.FromLeft + In + Wide, Top + 1, 0.8, Block.Color.value_or(Look.Secondary.Lighter(0.4F)));
				}
				else if (Block.Kind == FBlock::EKind::Signature)
				{
					Paper.DrawLine(FromLeft, Top + Strip.Deep - 2, FromLeft + Strip.Placed.Width, Top + Strip.Deep - 2, 0.6, Ink);
				}
				else if (Block.Kind == FBlock::EKind::Picture)
				{
					Paper.DrawPicture(*Block.Picture, FromLeft, Top, Strip.Placed.Width, Strip.Placed.Height);
				}
				else
				{
					DrawSquareCode(Paper, Block.Words.Runs.front().Text, FromLeft, Top, Strip.Placed.Width);
				}
			}
		};

	} // namespace

	FPlaced PlacedIn(const FBlock& Block, double Width, double Height) noexcept
	{
		constexpr double PointsOfOne = 0.48; // a point of a picture nobody gave a size, 150 to the inch
		const FPicture& Picture = *Block.Picture;
		const double Wide = Block.Width > 0 ? std::min(Block.Width, Width) : Width;
		const double Tall = Block.Height > 0 ? std::min(Block.Height, Height) : Height;
		const double Fits = std::min(Wide / Picture.Width, Tall / Picture.Height);
		const double Scale = Block.Width > 0 || Block.Height > 0 ? Fits : std::min(Fits, PointsOfOne);
		return {.Width = Picture.Width * Scale, .Height = Picture.Height * Scale};
	}

	void AddSentence(IPaper& Paper, const FSentence& Sentence, const FTextStyle& Plain, const FLineRoom& Room, FStrips& Out)
	{
		FSentenceBreaking(Paper, Sentence, Plain, Room, Out).Break();
	}

	std::string MarksWithin(IPaper& Paper, const FTextStyle& Style, double Width)
	{
		constexpr std::string_view Marks = "###";
		return std::string(Marks.substr(0, Paper.BeginningOf(Marks, Style, Width).Size));
	}

	void DrawStrips(IPaper& Paper, FPages& Pages, const std::vector<FStripColumn>& Columns, double Together, const std::function<void(double, double)>& Behind)
	{
		FStripDrawing(Paper, Pages, Columns).DrawAll(Together, Behind);
	}

	void KeepTogether(FStrips& Strips, double Highest, double After)
	{
		double Next = After; // how deep what follows is, with what that needs itself
		for (FStrip& Strip : std::views::reverse(Strips))
		{
			if (Strip.bGap)
			{
				Next += Next > 0 ? Strip.Deep : 0;
				continue;
			}
			Strip.Needs = Strip.bStays && Strip.Deep + Next <= Highest ? Next : 0;
			Next = Strip.Deep + Strip.Needs;
		}
	}

	double HeadOfColumns(const std::vector<FStripColumn>& Columns) noexcept
	{
		double Out = 0;
		for (const FStripColumn& Column : Columns)
		{
			Out = std::max(Out, Column.Strips.empty() ? 0 : Column.Strips.front().Deep + Column.Strips.front().Needs);
		}
		return Out;
	}

	bool EndsInHeading(const FPart& Part) noexcept
	{
		return std::ranges::any_of(Part.Beside, [](const FBlocks& Blocks) noexcept
		{ return !Blocks.empty() && Blocks.back().Heading > 0; });
	}

	std::vector<FStripColumn> ColumnsOfBlocks(IPaper& Paper, const FPages& Pages, const FPart& Part, double After)
	{
		const FLookOnPaper& Look = Pages.LookOf();
		const auto Beside = static_cast<double>(Part.Beside.size());
		const double Between = std::min(BetweenColumns, Look.Inside * 0.05);
		const double Width = (Look.Inside - (Between * (Beside - 1))) / Beside;
		std::vector<FStripColumn> Columns;
		for (const FBlocks& Blocks : Part.Beside)
		{
			const double FromLeft = Look.Side + (static_cast<double>(Columns.size()) * (Width + Between));
			Columns.push_back({.FromLeft = FromLeft, .Width = Width, .Strips = FStripping(Paper, Pages, Width).StripsOf(Blocks, After)});
		}
		return Columns;
	}

} // namespace Strata::Documents

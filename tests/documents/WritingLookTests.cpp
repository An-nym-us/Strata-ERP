// How the writing of printed documents is drawn (src/documents/BlockDrawing.h, TableDrawing.h, Pages.h): words of several looks on a
// line, page breaks, notes and columns over pages, pictures and tables that never leave the page, margins and bare sheets; and the
// square codes, which are read back here as a scanner does.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "documents/BlockDrawing.h"
#include "documents/Document.h"
#include "documents/Labels.h"
#include "documents/Paper.h"
#include "documents/SquareCode.h"
#include "worlds/NotedPaper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata::Documents;
using Strata::HasPart;
using Strata::NumberAs;
using Strata::NumberCutTo;

namespace
{
	FRun Plain(const std::string& Text)
	{
		FRun Out;
		Out.Text = Text;
		return Out;
	}
	FRun Bold(const std::string& Text)
	{
		FRun Out = Plain(Text);
		Out.bBold = true;
		return Out;
	}

	FBlock Words(const std::vector<FRun>& Runs)
	{
		FBlock Out;
		Out.Words.Runs = Runs;
		return Out;
	}
	FBlock Pictured(uint32_t Across, uint32_t Down, double Wide = 0, double Deep = 0)
	{
		FBlock Out;
		Out.Kind = FBlock::EKind::Picture;
		Out.Picture = std::make_shared<const FPicture>(FPicture{.Width = Across, .Height = Down});
		Out.Width = Wide;
		Out.Height = Deep;
		return Out;
	}
	FPart Beside(const std::vector<FBlocks>& Columns)
	{
		FPart Out;
		Out.Kind = FPart::EKind::Blocks;
		Out.Beside = Columns;
		return Out;
	}
	FPart Break() noexcept
	{
		FPart Out;
		Out.Kind = FPart::EKind::Break;
		return Out;
	}
	FPart Table(size_t Rows)
	{
		FPart Out;
		Out.Kind = FPart::EKind::Table;
		Out.Columns = {{.Label = "What"}, {.Label = "Price", .bRight = true}};
		for (size_t Row = 0; Row < Rows; ++Row)
		{
			Out.Rows.push_back({"row " + std::to_string(Row), std::to_string(Row)});
		}
		return Out;
	}

	// What is drawn of these parts on a bare sheet, margins of 0, 400 by 420 points; the title takes 30 points at its top.
	void DrawBare(FNotedPaper& Paper, const std::vector<FPart>& Parts, const FLook& Look = {})
	{
		FDocument Document;
		Document.Parts = Parts;
		Document.Sheet.bBare = true;
		Document.Sheet.Margins = std::pair(0.0, 0.0);
		Draw(Paper, Document, {}, Look, "Page {0} / {1}");
	}
	std::string Bare(const std::vector<FPart>& Parts, double Width = 400, double Height = 420)
	{
		FNotedPaper Paper(Width, Height);
		DrawBare(Paper, Parts);
		return Paper.Notes;
	}
	// How many pages they take, those with nothing on them too.
	size_t PagesOf(const std::vector<FPart>& Parts)
	{
		FNotedPaper Paper(400, 420);
		DrawBare(Paper, Parts);
		return Paper.Count;
	}
	std::string Column(const FBlocks& Blocks)
	{
		return Bare({Beside({Blocks})});
	}
	// So many lines of one letter.
	FPart Lines(size_t Count)
	{
		std::string Out = "x";
		for (size_t Line = 1; Line < Count; ++Line)
		{
			Out += "\nx";
		}
		return Beside({{Words({Plain(Out)})}});
	}

	// The notes that lie outside of the paper, a line each: of a text its place, of a box and a picture all of it.
	std::string Outside(const std::string& Notes, double Width, double Height)
	{
		std::string Out;
		std::istringstream Lines(Notes);
		for (std::string Page, Nth, What, Rest; Lines >> Page >> Nth >> What && std::getline(Lines, Rest);)
		{
			double Left = 0;
			double Top = 0;
			double Wide = 0; // of a line: where it ends
			double Deep = 0;
			std::istringstream(Rest) >> Left >> Top >> Wide >> Deep;
			const bool bBox = What != "write";
			const bool bLine = What == "line";
			const double Right = bBox ? (bLine ? Wide : Left + Wide) : Left;
			const double Bottom = bBox ? (bLine ? Deep : Top + Deep) : Top;
			Out += Left < -0.1 || Top < -0.1 || Right > Width + 0.1 || Bottom > Height + 0.1 ? What + Rest + "\n" : "";
		}
		return Out;
	}

	size_t PagesIn(const std::string& Notes)
	{
		size_t Out = 0;
		while (HasPart(Notes, "page " + std::to_string(Out + 1) + " "))
		{
			++Out;
		}
		return Out;
	}

	void LineTests()
	{
		Run("documents: words of several looks stand on one line, and break between words alone", []
		{
			// Letters of 9.5 are 4.75 wide. "ab" and its "c" are one word; the blank before "d" is of its own look.
			const std::string Notes = Column({Words({Plain("ab"), Bold("c d"), Plain(" e")})});
			CHECK_EQ(Notes, std::string("page 1 write 0.0 40.0 9.5 #21262e \"ab\"\npage 1 write 9.5 40.0 9.5 #21262e bold \"c d\"\npage 1 write 23.8 40.0 9.5 #21262e \" e\"\n"));
			// 400 points hold 84 letters: the word that goes over them goes to the next line with both of its looks.
			const std::string Over = Column({Words({Plain(std::string(80, 'x') + " yy"), Bold("zzz")})});
			CHECK(HasPart(Over, "page 1 write 0.0 40.0") && HasPart(Over, "page 1 write 0.0 53.3 9.5 #21262e \"yy\"") && HasPart(Over, "page 1 write 9.5 53.3 9.5 #21262e bold \"zzz\""));
			// One wider than a line is broken within, and what follows goes on behind it.
			const std::string Wide = Column({Words({Plain(std::string(200, 'x')), Plain(" y")})});
			CHECK(CountOf(Wide, std::string(84, 'x')) == 2 && HasPart(Wide, "\"" + std::string(32, 'x') + " y\""));
			// Lines of the sentence's own end where it says; one of nothing has its place.
			const std::string Ends = Column({Words({Plain("a\n\nb")})});
			CHECK(HasPart(Ends, "40.0 9.5 #21262e \"a\"") && HasPart(Ends, "66.6 9.5 #21262e \"b\""));
			// However a line ends in what somebody typed, it ends once.
			for (const char* End : {"\n", "\r\n", "\r"})
			{
				const std::string Typed = Column({Words({Plain(std::string("a") + End + "b" + End)})});
				CHECK(CountOf(Typed, "write") == 2 && HasPart(Typed, "40.0 9.5 #21262e \"a\"") && HasPart(Typed, "53.3 9.5 #21262e \"b\""));
			}
		});
		Run("documents: words stand in the middle and at the right, lean, are underlined, and have a colour and a ground", []
		{
			FBlock Middle = Words({Plain("abcd")});
			Middle.Words.Align = EAlign::Middle;
			FBlock Right = Words({Plain("abcd")});
			Right.Words.Align = EAlign::Right;
			CHECK(HasPart(Column({Middle}), "write 190.5 40.0") && HasPart(Column({Right}), "write 381.0 40.0"));
			FRun Run = Plain("ab");
			Run.bItalic = Run.bUnderlined = true;
			Run.Color = FColor{.Red = 1};
			Run.Ground = FColor{.Green = 1};
			Run.Size = 10;
			FBlock Block = Words({Run, Plain("c")});
			Block.Words.Ground = FColor{.Blue = 1};
			CHECK_EQ(Column({Block}), std::string("page 1 fill 0.0 30.0 400.0 14.0 #0000ff \npage 1 fill 0.0 30.0 10.0 14.0 #00ff00 \npage 1 write 0.0 40.5 10.0 #ff0000 italic \"ab\"\npage 1 line 0.0 41.7 10.0 41.7 0.5 #ff0000 \npage 1 write 10.0 40.5 9.5 #21262e \"c\"\n"));
			// The line below words goes on under the blank before the next ones, though these look otherwise.
			FRun Under = Plain("a");
			Under.bUnderlined = true;
			FRun Next = Bold(" b");
			Next.bUnderlined = true;
			const std::string Lined = Column({Words({Under, Next})});
			CHECK(HasPart(Lined, "line 0.0 41.1 4.8 41.1") && HasPart(Lined, "line 4.8 41.1 14.2 41.1"));
			FBlock Heading = Words({Plain("a")});
			Heading.Heading = 1;
			FBlock Smaller = Heading;
			Smaller.Heading = 3;
			CHECK(HasPart(Column({Heading}), "18.0 #1f4f78 bold \"a\"") && HasPart(Column({Smaller}), "11.0 #1f4f78 bold \"a\""));
			Heading.Words.Size = 12;
			Heading.Words.Color = FColor{.Red = 1};
			CHECK(HasPart(Column({Heading}), "12.0 #ff0000 bold \"a\""));
		});
		Run("documents: a point of a list stands in, its mark before it, and a line and a place to sign are drawn", []
		{
			FBlock Point = Words({Plain("a")});
			Point.Deep = 2;
			Point.Mark = "1.";
			CHECK_EQ(Column({Point}), std::string("page 1 write 44.0 40.0 9.5 #21262e \"a\"\npage 1 write 30.0 40.0 9.5 #21262e \"1.\"\n"));
			FBlock Rule;
			Rule.Kind = FBlock::EKind::Rule;
			Rule.Color = FColor{.Red = 1};
			CHECK_EQ(Column({Rule}), std::string("page 1 line 0.0 31.0 400.0 31.0 0.8 #ff0000 \n"));
			FBlock Sign = Words({Plain("us")});
			Sign.Kind = FBlock::EKind::Signature;
			Sign.Words.Align = EAlign::Right;
			CHECK_EQ(Column({Sign}), std::string("page 1 line 220.0 68.0 400.0 68.0 0.6 #21262e \npage 1 write 392.0 78.4 8.0 #6b7380 \"us\"\n"));
		});
	}

	void PageTests()
	{
		Run("documents: writing goes on over the pages, and none begins with white", []
		{
			FBlocks Many;
			for (int Count = 0; Count < 100; ++Count)
			{
				Many.push_back(Words({Plain("p" + std::to_string(Count))}));
			}
			const std::string Notes = Column(Many);
			// 23.3 points each: 16 below the title, then 18 a page.
			CHECK(HasPart(Notes, "page 1 write 0.0 389.5 9.5 #21262e \"p15\"") && HasPart(Notes, "page 1 write 0.0 412.8 9.5 #21262e \"p16\"") && HasPart(Notes, "page 2 write 0.0 10.0 9.5 #21262e \"p17\""));
			CHECK_EQ(Outside(Notes, 400, 420), std::string());
			for (int Count = 0; Count < 100; ++Count)
			{
				CHECK_EQ(CountOf(Notes, "\"p" + std::to_string(Count) + "\""), size_t{1});
			}
		});
		Run("documents: a heading is on the page of what follows it, and a break is where it is asked for, once", []
		{
			FBlock Heading = Words({Bold("head")});
			Heading.Heading = 3;
			const FPart Head = Beside({{Heading}});
			CHECK(HasPart(Bare({Lines(24), Head, Lines(2)}), "page 1 write 0.0 370.8 11.0")); // ends at 374.6, and 23.3 are to follow
			FPart Wordy;
			Wordy.Text = "words";
			FPart Facts;
			Facts.Kind = FPart::EKind::Facts;
			Facts.Facts = {{.Label = "a", .Value = "x\nx\nx"}};
			FPart Totals = Facts;
			Totals.Kind = FPart::EKind::Totals;
			FPart Code = Wordy;
			Code.Kind = FPart::EKind::Barcode;
			FPart Grid;
			Grid.Kind = FPart::EKind::Grid;
			Grid.Grid.Shares = {0};
			Grid.Grid.Rows.emplace_back().emplace_back().Words.Runs = {Plain("cell")};
			// Each with the most lines above it that leave no room for it: as deep as it is, it takes the heading along.
			for (const auto& [Above, Next] : {std::pair(size_t{26}, Lines(2)), std::pair(size_t{23}, Table(3)), std::pair(size_t{20}, Beside({{Pictured(100, 100, 100, 100)}})), std::pair(size_t{26}, Wordy), std::pair(size_t{23}, Facts), std::pair(size_t{25}, Totals), std::pair(size_t{24}, Code), std::pair(size_t{26}, Grid), std::pair(size_t{25}, Head)})
			{
				const std::string Notes = Bare({Lines(Above), Head, Next, Table(1)});
				CHECK(HasPart(Notes, "page 2 write 0.0 11.6 11.0"));
				CHECK_EQ(CountOf(Notes, "page 1 write"), Above);
			}
			// A row that goes on over the page does not begin where there is room for its white alone.
			Grid.Grid.Rows.front().front().Words = Lines(12).Beside.front().front().Words;
			CHECK(!HasPart(Bare({Lines(28), Grid}), "page 1 line") && HasPart(Bare({Lines(26), Grid}), "page 1 line"));
			// Not with what no page has room for beside it.
			CHECK(HasPart(Bare({Head, Beside({{Pictured(1, 60000, 3400, 3400)}})}), "page 1 write"));
			CHECK_EQ(PagesOf({Lines(1), Break(), Break(), Lines(1), Break()}), size_t{2}); // nothing follows the last one
			CHECK(HasPart(Bare({Lines(1), Break(), Break(), Lines(1), Break()}), "page 2 write 0.0 10.0"));
			CHECK_EQ(PagesOf({Break(), Break(), Lines(1)}), size_t{1}); // nor does the first part of all end a page
			CHECK_EQ(PagesOf({Break(), Lines(1), Break(), Lines(1)}), size_t{2});
		});
		Run("documents: a note has its ground and edge on every page it is on", []
		{
			const auto Note = std::make_shared<const FNote>(FNote{.Edge = {.Red = 1}, .Ground = {.Green = 1}});
			FBlocks Blocks;
			for (int Count = 0; Count < 20; ++Count)
			{
				Blocks.push_back(Words({Plain("n" + std::to_string(Count))}));
				Blocks.back().Note = Note;
			}
			const std::string Notes = Column(Blocks);
			CHECK(CountOf(Notes, "fill 0.0") == 4 && CountOf(Notes, "page 1 fill 0.0 30.0 400.0") == 1 && CountOf(Notes, "page 1 fill 0.0 30.0 3.0") == 1 && CountOf(Notes, "page 2 fill 0.0 0.0 400.0") == 1);
			CHECK(HasPart(Notes, "page 1 write 12.0 46.0") && Outside(Notes, 400, 420).empty());
			Blocks.resize(1);
			const std::string One = Bare({Beside({Blocks}), Beside({{Words({Plain("after")})}})});
			CHECK(HasPart(One, "page 1 fill 0.0 30.0 400.0 25.3 #00ff00") && HasPart(One, "write 0.0 75.3 9.5 #21262e \"after\""));
			Blocks.front().Words.Ground = FColor{.Blue = 1};
			CHECK(HasPart(Column(Blocks), "page 1 fill 3.0 36.0 397.0 13.3 #0000ff")); // beside its edge
			// What begins a note is never left behind by the first thing in it.
			Blocks = {Pictured(100, 100, 100, 100)};
			Blocks.front().Note = Note;
			const std::string Moved = Bare({Lines(22), Beside({Blocks})});
			CHECK(!HasPart(Moved, "page 1 fill") && HasPart(Moved, "page 2 picture 12.0 6.0 100.0 100.0"));
			Blocks = {Pictured(1, 60000, 3400, 3400)};
			Blocks.front().Note = Note;
			CHECK_EQ(PagesOf({Beside({Blocks})}), size_t{2}); // under the title there is too little room
		});
		Run("documents: columns stand beside each other, each going on under itself, and what follows is below the deepest", []
		{
			std::string Long = "x";
			for (int Line = 0; Line < 39; ++Line)
			{
				Long += "\nx";
			}
			const std::string Notes = Bare({Beside({{Words({Plain("a")})}, {Words({Plain(Long)})}, {}}), Beside({{Words({Plain("after")})}})});
			CHECK(HasPart(Notes, "page 1 write 0.0 40.0 9.5 #21262e \"a\"") && HasPart(Notes, "page 1 write 138.7 40.0") && CountOf(Notes, "page 1 write 138.7") == 29 && CountOf(Notes, "page 2 write 138.7") == 11);
			CHECK(HasPart(Notes, "page 2 write 0.0 166.3 9.5 #21262e \"after\"") && !HasPart(Notes, "page 2 write 0.0 10.0"));
		});
		Run("documents: a sheet has the margins it asks for, and no head or foot where it is bare", []
		{
			const FSender Company{.Name = "Northwind", .Lines = {"12 Harbour Road"}, .Footer = "Bank"};
			const auto On = [&](const FSheet& Sheet, double Width = 400)
			{
				FNotedPaper Paper(Width, 420);
				FDocument Document;
				Document.Title = "T";
				Document.Parts = {Table(40)};
				Document.Sheet = Sheet;
				Draw(Paper, Document, Company, {}, "Page {0} / {1}");
				return Paper.Notes;
			};
			const std::string Usual = On({});
			CHECK(HasPart(Usual, "Northwind") && HasPart(Usual, "Bank") && HasPart(Usual, "\"Page 1 / 4\""));
			const std::string Empty = On({.bBare = true});
			CHECK(!HasPart(Empty, "Northwind") && !HasPart(Empty, "Bank") && !HasPart(Empty, "\"Page ") && HasPart(Empty, "page 1 write 32.0 64.5 18.0") && PagesIn(Empty) == 3);
			const std::string Wide = On({.Margins = std::pair(20.0, 20.0)});
			CHECK(HasPart(Wide, "page 1 write 56.7 73.5 16.0 #1f4f78 bold \"Northwind\"") && HasPart(Wide, "line 56.7") && !HasPart(Wide, "write 32.0"));
			for (const bool bBare : {false, true})
			{ // whatever is asked for, a third of the width and half of the height stay
				const std::string Notes = On({.Margins = std::pair(100.0, 100.0), .bBare = bBare}, 142);
				CHECK_EQ(Outside(Notes, 142, 420), std::string());
				CHECK(CountOf(Notes, "9.5 #21262e \"r") >= 40 && !HasPart(Notes, "\"row")); // every row, broken in its word: there is no room for three letters
				CHECK(!bBare || HasPart(Notes, "page 2 write 54.3 118.9"));
				CHECK(Outside(On({.Margins = std::pair(0.0, 0.0), .bBare = bBare}), 400, 420).empty());
			}
			// Nor do they take what the company's head and foot leave of a small sheet.
			FNotedPaper Small(283, 142);
			FDocument Few;
			Few.Parts = {Lines(9)};
			Few.Sheet.Margins = std::pair(10.0, 15.0);
			Draw(Small, Few, Company, {}, "Page {0} / {1}");
			CHECK(Small.Count <= 4 && CountOf(Small.Notes, "\"x\"") == 9);
		});
		Run("documents: a low and wide sheet has room for a few lines on every page, in every look", []
		{
			const FSender Company{.Name = "Northwind", .Tagline = "Boats", .Lines = {"12 Harbour Road", "Portland", "Telephone 1"}, .Footer = "Bank\nAccount"};
			for (const char* Name : {"light", "boxed", "bold", "striped"})
			{
				for (const double Width : {142.0, 567.0, 1701.0})
				{
					FDocument Low;
					Low.Title = "T";
					Low.Addressee = {"Bob", "8 Long Street", "Paris"};
					Low.Parts = {Lines(30)};
					FNotedPaper Paper(Width, 142);
					Draw(Paper, Low, Company, {.Name = Name}, "Page {0} / {1}");
					CHECK_EQ(CountOf(Paper.Notes, "\"x\""), size_t{30});
					CHECK(Paper.Count <= 14); // three lines on each but the first two
					CHECK_EQ(Outside(Paper.Notes, Width, 142), std::string());
					// The tails of the last line in the foot are on the paper, too.
					const size_t Last = Paper.Notes.find("\"Account\"");
					double X = 0;
					double Y = 0;
					std::istringstream(Paper.Notes.substr(Last == std::string::npos ? Paper.Notes.size() : Paper.Notes.rfind("write", Last) + 6)) >> X >> Y;
					CHECK(Width < 500 ? Y < 142 : Y > 100 && Y < 139);
				}
				for (const char* Code : {"", "123"})
				{ // with nobody to write to, the title is on the first page
					FDocument Low;
					Low.Title = "T";
					Low.Barcode = Code;
					Low.Parts = {Lines(1)};
					FNotedPaper Paper(567, 142);
					Draw(Paper, Low, Company, {.Name = Name}, "Page {0} / {1}");
					const size_t Title = Paper.Notes.find("\"T\"");
					CHECK(Title != std::string::npos && Paper.Notes.substr(Paper.Notes.rfind("page ", Title)).starts_with("page 1 "));
					CHECK_EQ(Outside(Paper.Notes, 567, 142), std::string());
				}
			}
		});
	}

	void PictureTests()
	{
		Run("documents: a picture keeps its shape within what was asked for, the column and the page", []
		{
			const auto Sizes = [](const FBlock& Block, double Width, double Height)
			{
				const FPlaced At = PlacedIn(Block, Width, Height);
				return std::format("{:.1f}x{:.1f}", At.Width, At.Height);
			};
			CHECK_EQ(Sizes(Pictured(100, 50), 400, 400), std::string("48.0x24.0")); // 150 points to the inch
			CHECK_EQ(Sizes(Pictured(100, 50, 200), 400, 400), std::string("200.0x100.0"));
			CHECK_EQ(Sizes(Pictured(100, 50, 0, 200), 400, 400), std::string("400.0x200.0"));
			CHECK_EQ(Sizes(Pictured(100, 50, 200, 10), 400, 400), std::string("20.0x10.0"));
			CHECK_EQ(Sizes(Pictured(100, 50, 3400, 3400), 400, 100), std::string("200.0x100.0"));
			CHECK_EQ(Sizes(Pictured(10000, 50), 400, 400), std::string("400.0x2.0"));
			FBlock Right = Pictured(100, 50);
			Right.Words.Align = EAlign::Right;
			CHECK_EQ(Column({Right}), std::string("page 1 picture 352.0 30.0 48.0 24.0 #000000 \n"));
			// One as deep as the page goes to the next one, and never over its end.
			const std::string Deep = Column({Words({Plain("a")}), Pictured(1, 60000, 3400, 3400), Words({Plain("b")})});
			CHECK(HasPart(Deep, "page 2 picture 0.0 0.0 0.0 420.0") && HasPart(Deep, "page 3 write") && Outside(Deep, 400, 420).empty());
			CHECK(Outside(Bare({Beside({{Pictured(60000, 1, 3400)}, {Pictured(60000, 60000, 3400, 3400)}, {Pictured(3, 3)}, {}})}), 400, 420).empty());
		});
		Run("documents: a square code is drawn as large as asked for, and its text where it would be too small", []
		{
			FBlock Code = Words({Plain("HELLO")});
			Code.Kind = FBlock::EKind::Square;
			Code.Width = 58;
			const std::string Notes = Column({Code});
			// 21 points and 4 of white on each side: 2 on the paper each
			CHECK(Notes.starts_with("page 1 fill 0.0 30.0 58.0 58.0 #ffffff \npage 1 fill 8.0 38.0 14.0 2.0 #000000") && !HasPart(Notes, "write"));
			Code.Words.Runs = {Plain(std::string(600, 'x'))};
			CHECK(!HasPart(Column({Code}), "fill") && HasPart(Column({Code}), "write 0.0 40.0"));
			Code.Width = 283;
			CHECK(!HasPart(Column({Code}), "write"));
			Code.Words.Runs = {Plain(std::string(601, 'x'))};
			CHECK(HasPart(Column({Code}), "write"));
		});
		Run("documents: a label has room for writing, pictures and square codes, and for no table of its own", []
		{
			const auto On = [](const std::vector<FPart>& Parts, double Height)
			{
				FNotedPaper Paper(160, Height);
				FDocument Label;
				Label.Parts = Parts;
				DrawLabels(Paper, {Label}, {.Across = 1, .Down = 1, .Paper = std::pair(57.0, 32.0)});
				return Paper.Notes;
			};
			FBlock Code = Words({Plain("HELLO")});
			Code.Kind = FBlock::EKind::Square;
			Code.Width = 58;
			const std::vector<FPart> Parts{Beside({{Words({Plain("a"), Bold("b")})}, {Pictured(100, 50)}}), Beside({{Code}})};
			const std::string Notes = On(Parts, 180);
			CHECK(HasPart(Notes, "\"ab\"") && HasPart(Notes, "picture 56.0") && HasPart(Notes, "fill 51.0"));
			for (const double Height : {5.0, 20.0, 30.0, 60.0, 90.0})
			{
				CHECK_EQ(Outside(On(Parts, Height), 160, Height), std::string());
			}
			// A number too wide for the label is not cut into another one.
			FRun Long = Plain(std::string(60, '1'));
			Long.bNumber = true;
			const std::string Marked = On({Beside({{Words({Plain("a "), Long})}})}, 180);
			CHECK(HasPart(Marked, "\"a ###\"") && !HasPart(Marked, "11"));
			Long.Text = "11";
			CHECK(HasPart(On({Beside({{Words({Plain("a "), Long})}})}, 180), "\"a 11\""));
			// A line and a place to sign, as far as there is room; what follows stands below them.
			FBlock Rule;
			Rule.Kind = FBlock::EKind::Rule;
			Rule.Color = FColor{.Red = 1};
			FBlock Sign = Words({Plain("us")});
			Sign.Kind = FBlock::EKind::Signature;
			const std::vector<FPart> Lined{Beside({{Words({Plain("a")}), Rule, Sign, Words({Plain("b")})}})};
			const std::string Drawn = On(Lined, 180);
			CHECK(CountOf(Drawn, " line 5.0") == 2 && HasPart(Drawn, "#ff0000") && Drawn.find("\"a\"") < Drawn.find("line") && Drawn.find("\"us\"") > Drawn.rfind("line") && Drawn.find("\"b\"") > Drawn.find("\"us\""));
			const auto PlaceOfLine = [&](size_t From)
			{
				double X = 0;
				double Y = 0;
				std::istringstream(Drawn.substr(Drawn.find(" line ", From) + 6)) >> X >> Y;
				return Y;
			};
			CHECK(PlaceOfLine(Drawn.find("#ff0000")) - PlaceOfLine(0) > 20);              // room to sign in
			CHECK(!HasPart(On(Lined, 5), "line") && CountOf(On(Lined, 28), "line") == 1); // a place to sign needs more room than a line
			for (const double Height : {5.0, 20.0, 28.0, 30.0, 60.0, 90.0})
			{
				CHECK_EQ(Outside(On(Lined, Height), 160, Height), std::string());
			}
			FPart Grid;
			Grid.Kind = FPart::EKind::Grid;
			CHECK_ERROR("a label has no room for a table", On({Grid}, 90));
			// Ten beside each other on 30 mm are narrower than their own white.
			FNotedPaper Narrow(85, 283);
			FDocument Label;
			Label.Parts = {Beside({{Pictured(10, 1000)}})};
			DrawLabels(Narrow, {Label}, {.Across = 10, .Down = 1, .Paper = std::pair(30.0, 100.0)});
			CHECK_EQ(Narrow.Notes, std::string());
		});
	}

	void TableTests()
	{
		Run("documents: columns are as wide as they say, the others share the rest, and none leaves the page", []
		{
			const auto With = [](const std::vector<double>& Shares)
			{
				FPart Out;
				Out.Kind = FPart::EKind::Table;
				for (const double Share : Shares)
				{
					Out.Columns.push_back({.Label = "c" + std::to_string(Out.Columns.size()), .Share = Share});
				}
				Out.Rows.push_back(std::vector<std::string>(Shares.size(), "x"));
				return Bare({Out});
			};
			const std::string Two = With({25, 0});
			CHECK(HasPart(Two, "write 7.0") && HasPart(Two, "write 107.0"));
			CHECK(HasPart(With({25, 0, 0}), "write 257.0")); // 150 each for two that want as much
			CHECK(HasPart(With({100, 100}), "write 207.0")); // more than there is is made to fit
			CHECK(HasPart(With({100, 0}), "write 387.0"));   // and something is left for the one that says nothing
			CHECK(HasPart(With({10, 30}), "write 107.0"));   // less is spread out
			for (const std::vector<double>& Shares : {std::vector<double>{1, 100, 100}, std::vector<double>(40, 100), std::vector<double>(60, 1)})
			{
				CHECK_EQ(Outside(With(Shares), 400, 420), std::string());
			}
		});
		Run("documents: groups and sums stand between the lines of a table, a group's name with the first of it", []
		{
			FPart Grouped = Table(3);
			Grouped.Bands = {{.Before = 0, .Heading = "Group a"}, {.Before = 2, .Cells = {"Sum", "1.00"}}, {.Before = 2, .Heading = "Group b"}, {.Before = 3, .Cells = {"All", "123456.00"}}};
			const std::string Notes = Bare({Grouped});
			std::vector<size_t> Places;
			for (const char* Said : {"bold \"Group a\"", "\"row 0\"", "\"row 1\"", "bold \"Sum\"", "bold \"1.00\"", "bold \"Group b\"", "\"row 2\"", "bold \"All\"", "bold \"123456.00\""})
			{
				Places.push_back(Notes.find(Said));
			}
			CHECK(std::ranges::is_sorted(Places) && Places.back() != std::string::npos);
			CHECK(Outside(Notes, 400, 420).empty() && CountOf(Notes, "bold \"123456.00\"") == 1); // in one line: its column is as wide
			// Whatever row it stands before, the name of a group is on the page of that row, under the headings.
			const auto PageOf = [](const std::string& Drawn, const std::string& Said)
			{
				const size_t Start = Drawn.rfind("page ", Drawn.find(Said));
				return Drawn.substr(Start, 7);
			};
			for (size_t Before = 0; Before < 40; ++Before)
			{
				FPart Long = Table(40);
				Long.Bands = {{.Before = Before, .Heading = "Group"}};
				Long.Rows.at(Before).at(0) += "\nx\nx";
				const std::string On = Bare({Long});
				CHECK_EQ(PageOf(On, "\"Group\""), PageOf(On, "\"row " + std::to_string(Before) + "\""));
				Long.Bands.front().Before = 0;
				Long.Rows.at(0).at(0) = "row 0\nx\nx";
				const std::string Below = Bare({Lines((Before % 25) + 1), Long});
				CHECK(PageOf(Below, "\"What\"") == PageOf(Below, "\"Group\"") && PageOf(Below, "\"What\"") == PageOf(Below, "\"row 0\""));
			}
			FPart Wordy = Table(1);
			Wordy.Bands = {{.Before = 0, .Heading = std::string(5000, 'w')}, {.Before = 1, .Cells = {std::string(5000, 'v'), std::string(5000, '1')}}};
			const std::string Cut = Bare({Wordy});
			CHECK(PagesIn(Cut) == 1 && Outside(Cut, 400, 420).empty());
			// The beginning of a number is another one: a sum that does not fit is not said, its words are.
			FPart Narrow = Table(1);
			Narrow.Columns.at(1).Share = 4;
			Narrow.Bands = {{.Before = 1, .Cells = {"Sum", "123456.00"}}};
			const std::string Without = Bare({Narrow});
			CHECK(HasPart(Without, "bold \"Sum\"") && !HasPart(Without, "bold \"1"));
		});
		Run("documents: a number is written whole or not at all, in a line of the table as in a sum", []
		{
			// Letters are 4.75 wide, and 12 of a column are white: 60 points hold ten letters, 48 seven and 30 three.
			const auto With = [](double Share, const std::string& Said, const std::string& Sum)
			{
				FPart Out = Table(1);
				Out.Columns.at(1).Label = "P";
				Out.Columns.at(1).Share = Share;
				Out.Rows.at(0).at(1) = Said;
				Out.Bands = {{.Before = 1, .Cells = {"", Sum}}};
				return Bare({Out});
			};
			const std::string Fits = With(15, "1,234.50", "7,890.50");
			CHECK(HasPart(Fits, "\"1,234.50\"") && HasPart(Fits, "bold \"7,890.50\"") && !HasPart(Fits, "#\""));
			const std::string Cut = With(12, "1,234.50", "7,890.50");
			CHECK(CountOf(Cut, "\"###\"") == 2 && !HasPart(Cut, "1,2") && !HasPart(Cut, ".50") && !HasPart(Cut, "7,8"));
			CHECK_EQ(Outside(Cut, 400, 420), std::string());
			// The words of a sum stand above it, and what stands for nothing is no number.
			const std::string Named = With(15, "none at all", "Total 7,890.50");
			CHECK(HasPart(Named, "bold \"Total\"") && HasPart(Named, "bold \"7,890.50\"") && HasPart(Named, "\"none at\"") && HasPart(Named, "\"all\""));
			// With more words than two lines hold there is no room for the number either.
			const std::string Wordy = With(15, "1", "The total of all 7,890.50");
			CHECK(CountOf(Wordy, "bold \"###\"") == 1 && !HasPart(Wordy, "7,8") && !HasPart(Wordy, "bold \"The"));
			CHECK(HasPart(With(1, "12", "34"), "\"#\"")); // where one mark alone has room
			// Words alone below a narrow column of numbers are no number without room.
			FPart Counted = Table(1);
			Counted.Columns.at(0) = {.Label = "N", .bRight = true, .Share = 5};
			Counted.Rows = {{"1", "12"}};
			Counted.Bands = {{.Before = 1, .Cells = {"Total", "34"}}};
			const std::string Below = Bare({Counted});
			CHECK(!HasPart(Below, "#\"") && HasPart(Below, "bold \"34\"") && !HasPart(Below, "bold \"T"));
		});
		Run("documents: the heading of a narrow column goes on in more lines, all in its own", []
		{
			const auto With = [](const std::string& Label, size_t Rows, double Width = 400, double Height = 420)
			{
				FPart Out = Table(Rows);
				Out.Columns.at(0) = {.Label = Label, .Share = 15};
				return Bare({Out}, Width, Height);
			};
			const std::string One = With("What", 1);
			CHECK(HasPart(One, "write 7.0 43.9 8.5 #1f4f78 bold \"What\"") && HasPart(One, "line 0.0 51.9"));
			// 48 points hold eleven letters of 8.5.
			const std::string Three = With("Quantity in stock", 1);
			CHECK(HasPart(Three, "43.9 8.5 #1f4f78 bold \"Quantity in\"") && HasPart(Three, "55.8 8.5 #1f4f78 bold \"stock\"") && HasPart(Three, "line 0.0 63.8"));
			const std::string Long = With(std::string(5000, 'w'), 40);
			CHECK(HasPart(Long, "bold \"" + std::string(11, 'w') + "\"") && !HasPart(Long, std::string(12, 'w')) && Outside(Long, 400, 420).empty());
			// Never so many that a page has no room for a line of the table.
			const std::string Low = With(std::string(5000, 'w'), 9, 400, 60);
			CHECK_EQ(Outside(Low, 400, 60), std::string());
			CHECK_EQ(CountOf(Low, "\"row"), size_t{9});
			// Nor does it leave a page that has just begun with nothing on it, where it wants more room than any has.
			FPart Deep = Table(1);
			Deep.Columns.at(0) = {.Label = std::string(5000, 'w'), .Share = 15};
			FNotedPaper Paper(400, 70);
			DrawBare(Paper, {Lines(1), Break(), Deep});
			CHECK(Paper.Count == 2 && HasPart(Paper.Notes, "page 2 write 7.0"));
			for (size_t Above = 15; Above < 28; ++Above)
			{ // the headings, however deep, are on the page of the first line
				FPart Next = Table(1);
				Next.Columns.at(0) = {.Label = std::string(5000, 'w'), .Share = 15};
				const std::string Notes = Bare({Lines(Above), Next});
				CHECK(HasPart(Notes, "page 1 line") == HasPart(Notes, "page 1 write 7.0") && Outside(Notes, 400, 420).empty() && PagesIn(Notes) <= 2);
				CHECK_EQ(CountOf(Notes, "bold \"0\"") + CountOf(Notes, std::string(11, 'w')), size_t{3});
			}
		});
		Run("documents: a table of the layout's own is as wide as the page, and cut only between lines", []
		{
			const auto Grid = [](const std::vector<double>& Shares, const std::vector<std::vector<std::string>>& Rows)
			{
				FPart Out;
				Out.Kind = FPart::EKind::Grid;
				Out.Grid.Shares = Shares;
				for (const std::vector<std::string>& Row : Rows)
				{
					std::vector<FCell>& Cells = Out.Grid.Rows.emplace_back();
					for (const std::string& Said : Row)
					{
						Cells.emplace_back().Words.Runs = {Plain(Said)};
					}
				}
				return Out;
			};
			FPart Small = Grid({25, 0, 0}, {{"a", "b", "c"}, {"", "", "d"}});
			Small.Grid.Rows.at(0).at(0).bHeading = true;
			Small.Grid.Rows.at(0).at(1).Words.Ground = FColor{.Red = 1};
			CHECK_EQ(Bare({Small}), std::string("page 1 fill 100.0 30.0 150.0 21.3 #ff0000 \npage 1 line 0.0 51.3 400.0 51.3 0.4 #d3d6dd \npage 1 write 6.0 42.9 8.5 #1f4f78 bold \"a\"\npage 1 write 106.0 44.0 9.5 #21262e \"b\"\npage 1 write 256.0 44.0 9.5 #21262e \"c\"\npage 1 line 0.0 72.6 400.0 72.6 0.4 #d3d6dd \npage 1 write 256.0 65.3 9.5 #21262e \"d\"\n"));
			// A heading can be read on what is behind it, whatever that is.
			FPart Colours = Grid({0, 0, 0}, {{"a", "b", "c"}});
			for (FCell& Cell : Colours.Grid.Rows.at(0))
			{
				Cell.bHeading = true;
			}
			Colours.Grid.Rows.at(0).at(1).Words.Ground = FColor{.Red = 1, .Green = 1, .Blue = 1};
			Colours.Grid.Rows.at(0).at(2).Words.Ground = FColor{};
			FNotedPaper Paper(400, 420);
			DrawBare(Paper, {Colours}, {.Name = "boxed"});
			CHECK(HasPart(Paper.Notes, "#ffffff bold \"a\"") && HasPart(Paper.Notes, "#1f4f78 bold \"b\"") && HasPart(Paper.Notes, "#ffffff bold \"c\""));
			// A row of a few lines goes to the next page whole; one of many begins where it is.
			const std::string Six = "x\nx\nx\nx\nx\nx";
			const std::string Whole = Bare({Grid({0}, {{Six}, {Six}, {Six}, {Six}, {Six}})});
			CHECK(CountOf(Whole, "page 1 write") == 24 && CountOf(Whole, "page 2 write") == 6);
			std::string Long;
			for (int Line = 0; Line < 100; ++Line)
			{
				Long += "\nl" + std::to_string(Line) + ".";
			}
			const std::string Over = Bare({Grid({0, 0}, {{Long, "y"}, {"after", ""}})});
			CHECK(PagesIn(Over) == 4 && Outside(Over, 400, 420).empty() && CountOf(Over, "\"y\"") == 1 && HasPart(Over, "page 4 write 6.0"));
			CHECK(CountOf(Over, ".\"\n") == 100);
			const std::vector<std::string> Crowd(12, std::string(300, 'w'));
			CHECK_EQ(Outside(Bare({Grid(std::vector<double>(12, 100), {Crowd, Crowd})}, 142, 142), 142, 142), std::string());
		});
		Run("documents: whatever stands in them, small and crowded pages come to an end and hold it all", []
		{
			const auto Note = std::make_shared<const FNote>(FNote{});
			FBlock Deep = Words({Plain(std::string(3000, 'w'))});
			Deep.Deep = 4;
			Deep.Mark = "1000.";
			Deep.Note = Note;
			FBlock Large = Words({Plain("large")});
			Large.Words.Size = 22;
			FBlock Sign = Words({Plain(std::string(300, 's'))});
			Sign.Kind = FBlock::EKind::Signature;
			FBlock Heading = Words({Plain(std::string(300, 'h'))});
			Heading.Heading = 1;
			const FBlocks All{Heading, Deep, Large, Sign, Pictured(5, 5, 3400, 3400), Heading};
			for (const auto& [Width, Height] : {std::pair(142.0, 142.0), std::pair(28.0, 28.0), std::pair(142.0, 20.0), std::pair(3400.0, 142.0)})
			{
				for (const std::vector<FBlocks>& Columns : {std::vector<FBlocks>{All}, std::vector<FBlocks>{All, {}, All, All}})
				{
					const std::string Notes = Bare({Beside(Columns), Break(), Beside(Columns)}, Width, Height);
					const size_t Times = 2 * NumberAs<size_t>(std::ranges::count_if(Columns, [](const FBlocks& One) noexcept
					{ return !One.empty(); }));
					CHECK_EQ(NumberAs<size_t>(std::ranges::count(Notes, 'w')) - CountOf(Notes, "write"), 3000 * Times);
					CHECK_EQ(CountOf(Notes, "picture"), Times);
					CHECK_EQ(Height < 25 ? "" : Outside(Notes, Width, Height), std::string()); // the largest letters are deeper than that
				}
			}
			const std::string Empty(5000, '\n');
			CHECK(PagesOf({Beside({{Words({Plain(Empty)})}})}) > 150);
		});
	}

	// ---- reading a square code back, by the standard's own tables ----

	struct FKnownSize
	{
		uint32_t Bytes, Blocks, Mending;
		std::array<uint32_t, 4> Marks; // where they stand, 0 for none
	};
	constexpr size_t SizesThereAre = 19;
	FKnownSize KnownSize(uint32_t Size)
	{
		static constexpr std::array<FKnownSize, SizesThereAre> All{{{26, 1, 10, {}}, {44, 1, 16, {6, 18}}, {70, 1, 26, {6, 22}}, {100, 2, 18, {6, 26}}, {134, 2, 24, {6, 30}}, {172, 4, 16, {6, 34}}, {196, 4, 18, {6, 22, 38}}, {242, 4, 22, {6, 24, 42}}, {292, 5, 22, {6, 26, 46}}, {346, 5, 26, {6, 28, 50}}, {404, 5, 30, {6, 30, 54}}, {466, 8, 22, {6, 32, 58}}, {532, 9, 22, {6, 34, 62}}, {581, 9, 24, {6, 26, 46, 66}}, {655, 10, 24, {6, 26, 48, 70}}, {733, 10, 28, {6, 26, 50, 74}}, {815, 11, 28, {6, 30, 54, 78}}, {901, 13, 26, {6, 30, 56, 82}}, {991, 14, 26, {6, 30, 58, 86}}}};
		return All.at(Size - 1);
	}

	uint32_t Product(uint32_t Left, uint32_t Right) noexcept
	{
		uint32_t Out = 0;
		for (; Right != 0; Right >>= 1U)
		{
			Out ^= (Right & 1U) != 0 ? Left : 0;
			Left = (Left << 1U) ^ (Left >= 128 ? 0x11DU : 0U);
		}
		return Out;
	}

	constexpr bool IsMasked(uint32_t Way, uint32_t X, uint32_t Y)
	{
		const std::array<uint32_t, 8> Left{{(X + Y) % 2, Y % 2, X % 3, (X + Y) % 3, ((X / 3) + (Y / 2)) % 2, ((X * Y) % 2) + ((X * Y) % 3), (((X * Y) % 2) + ((X * Y) % 3)) % 2, (((X + Y) % 2) + ((X * Y) % 3)) % 2}};
		return Left.at(Way & 7U) == 0;
	}

	// Whether a point is the same in every code of its size: its corners, marks, lines, and what it says of itself.
	bool IsFixed(uint32_t X, uint32_t Y, uint32_t Size)
	{
		const uint32_t Side = (4 * Size) + 17;
		if ((X < 9 && Y < 9) || (X < 9 && Y + 8 >= Side) || (X + 8 >= Side && Y < 9) || X == 6 || Y == 6)
		{
			return true;
		}
		if (Size >= 7 && ((X < 6 && Y + 11 >= Side) || (Y < 6 && X + 11 >= Side)))
		{
			return true;
		}
		const std::array<uint32_t, 4> Marks = KnownSize(Size).Marks;
		const uint32_t Last = std::ranges::max(Marks);
		for (const uint32_t Across : Marks)
		{
			for (const uint32_t Down : Marks)
			{
				const bool bCorner = (Across == 6 && Down == 6) || (Across == 6 && Down == Last) || (Across == Last && Down == 6);
				if (Across > 0 && Down > 0 && !bCorner && X + 2 >= Across && X <= Across + 2 && Y + 2 >= Down && Y <= Down + 2)
				{
					return true;
				}
			}
		}
		return false;
	}

	// The bytes of a code in the order they are on it, its pattern taken off.
	std::vector<uint32_t> BytesOn(const FSquareCode& Code, uint32_t Way)
	{
		const uint32_t Size = (Code.Side - 17) / 4;
		std::vector<uint32_t> Out;
		uint32_t Bits = 0;
		uint32_t Byte = 0;
		bool bUp = true;
		for (uint32_t Right = Code.Side - 1; Right < Code.Side; Right -= Right == 8 ? 3 : 2, bUp = !bUp) // over the line at 6
		{
			for (uint32_t Step = 0; Step < Code.Side; ++Step)
			{
				const uint32_t Y = bUp ? Code.Side - 1 - Step : Step;
				for (const uint32_t X : {Right, Right - 1})
				{
					if (IsFixed(X, Y, Size))
					{
						continue;
					}
					Byte = (Byte << 1U) | (Code.IsDark(X, Y) != IsMasked(Way, X, Y) ? 1U : 0U);
					if (++Bits % 8 == 0)
					{
						Out.push_back(std::exchange(Byte, 0U));
					}
				}
			}
			if (Right == 1)
			{
				break;
			}
		}
		return Out;
	}

	// Which of the eight patterns lies over the points of a code; none where what it says of itself is wrong.
	std::optional<uint32_t> WayOf(const FSquareCode& Code)
	{
		static constexpr std::array<uint32_t, 8> Formats{{0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0}}; // of level M
		uint32_t Format = 0;
		uint32_t Again = 0;
		for (uint32_t Bit = 0; Bit < 15; ++Bit)
		{
			const uint32_t Along = Bit < 6 ? Bit : (Bit < 8 ? Bit + 1 : (Bit == 8 ? 7 : 14 - Bit));
			Format |= (Bit < 8 ? Code.IsDark(8, Along) : Code.IsDark(Along, 8)) ? 1U << Bit : 0U;
			Again |= (Bit < 8 ? Code.IsDark(Code.Side - 1 - Bit, 8) : Code.IsDark(8, Code.Side - 15 + Bit)) ? 1U << Bit : 0U;
		}
		const auto Found = std::ranges::find(Formats, Format);
		const bool bWrong = Found == Formats.end() || Format != Again || !Code.IsDark(8, Code.Side - 8);
		return bWrong ? std::nullopt : std::optional(NumberAs<uint32_t>(Found - Formats.begin()));
	}

	// The text a code holds, or what is wrong with it.
	std::string ReadBack(const FSquareCode& Code)
	{
		const std::optional<uint32_t> Way = WayOf(Code);
		if (!Way)
		{
			return "no format";
		}
		const uint32_t Size = (Code.Side - 17) / 4;
		const FKnownSize Known = KnownSize(Size);
		const std::vector<uint32_t> Bytes = BytesOn(Code, *Way);
		if (Bytes.size() != Known.Bytes)
		{
			return "of another size";
		}
		// Taken apart into its blocks: the shorter ones first, a byte of each in turn.
		const uint32_t Short = (Known.Bytes / Known.Blocks) - Known.Mending;
		const uint32_t Longer = Known.Bytes % Known.Blocks;
		std::vector<std::vector<uint32_t>> Blocks(Known.Blocks);
		size_t At = 0;
		for (uint32_t Place = 0; Place < Short + 1 + Known.Mending; ++Place)
		{
			for (uint32_t Block = 0; Block < Known.Blocks; ++Block)
			{
				if (Place != Short || Block >= Known.Blocks - Longer)
				{
					Blocks.at(Block).push_back(Bytes.at(At++));
				}
			}
		}
		std::string Held;
		for (const std::vector<uint32_t>& Block : Blocks)
		{
			uint32_t Root = 1;
			for (uint32_t Check = 0; Check < Known.Mending; ++Check, Root = Product(Root, 2))
			{
				uint32_t Sum = 0;
				for (const uint32_t Byte : Block)
				{
					Sum = Product(Sum, Root) ^ Byte;
				}
				if (Sum != 0)
				{
					return "does not check";
				}
			}
			for (size_t Byte = 0; Byte < Block.size() - Known.Mending; ++Byte)
			{
				Held += NumberCutTo<char>(Block.at(Byte));
			}
		}
		// Four bits say that bytes follow, eight or sixteen how many; each byte lies across two.
		const auto Nibble = [&](size_t Place)
		{ return NumberAs<uint32_t>(NumberCutTo<unsigned char>(Held.at(Place / 2))) >> (Place % 2 == 0 ? 4U : 0U) & 15U; };
		const size_t Wide = Size >= 10 ? 4 : 2;
		size_t Length = 0;
		for (size_t Place = 1; Place <= Wide; ++Place)
		{
			Length = (Length * 16) + Nibble(Place);
		}
		std::string Out;
		for (size_t Byte = 0; Byte < Length; ++Byte)
		{
			Out += NumberCutTo<char>((Nibble(1 + Wide + (2 * Byte)) * 16) + Nibble(2 + Wide + (2 * Byte)));
		}
		return Nibble(0) == 4 ? Out : "no bytes";
	}

	void SquareTests()
	{
		Run("documents: a square code says what it was made of, in every size there is", []
		{
			std::vector<bool> Seen(SizesThereAre + 1, false);
			for (size_t Length = 1; Length <= 600; Length += Length < 30 ? 1 : 7)
			{
				std::string Text;
				for (size_t Letter = 0; Letter < Length; ++Letter)
				{
					Text += NumberCutTo<char>((Letter * 37) + Length);
				}
				const FSquareCode Code = MustBeThere(SquareCodeOf(Text));
				CHECK_EQ(ReadBack(Code), Text);
				Seen.at((Code.Side - 17) / 4) = true;
			}
			CHECK_EQ(NumberAs<size_t>(std::ranges::count(Seen, true)), SizesThereAre);
			// The most each size holds, and one more.
			CHECK(MustBeThere(SquareCodeOf(std::string(14, 'x'))).Side == 21 && MustBeThere(SquareCodeOf(std::string(15, 'x'))).Side == 25);
			CHECK(MustBeThere(SquareCodeOf(std::string(180, 'x'))).Side == 53 && MustBeThere(SquareCodeOf(std::string(181, 'x'))).Side == 57 && MustBeThere(SquareCodeOf(std::string(213, 'x'))).Side == 57 && MustBeThere(SquareCodeOf(std::string(214, 'x'))).Side == 61);
			CHECK(!SquareCodeOf("") && !SquareCodeOf(std::string(601, 'x')) && SquareCodeOf(std::string(600, 'x')));
		});
		Run("documents: a square code can be read under each of the eight patterns", []
		{
			std::array<size_t, 8> Seen{};
			for (uint32_t Number = 0; Number < 600; ++Number)
			{
				const std::string Text = std::to_string(Number * 7919);
				const FSquareCode Code = MustBeThere(SquareCodeOf(Text));
				CHECK_EQ(ReadBack(Code), Text);
				++Seen.at(MustBeThere(WayOf(Code)));
			}
			CHECK_EQ(std::ranges::count(Seen, size_t{0}), std::ptrdiff_t{0});
		});
		Run("documents: a square code has its corners, its marks and the number of its size where the standard has them", []
		{
			const FSquareCode Code = MustBeThere(SquareCodeOf(std::string(110, 'x'))); // size 7
			CHECK_EQ(Code.Side, 45U);
			const auto Rows = [&](uint32_t X, uint32_t Y, uint32_t Side)
			{
				std::string Out;
				for (uint32_t Row = 0; Row < Side; ++Row)
				{
					for (uint32_t Across = 0; Across < Side; ++Across)
					{
						Out += Code.IsDark(X + Across, Y + Row) ? '#' : '.';
					}
				}
				return Out;
			};
			const std::string Corner = "########.....##.###.##.###.##.###.##.....########";
			CHECK_EQ(Rows(0, 0, 7), Corner);
			CHECK_EQ(Rows(38, 0, 7), Corner);
			CHECK_EQ(Rows(0, 38, 7), Corner);
			for (const auto& [X, Y] : {std::pair(20U, 4U), std::pair(4U, 20U), std::pair(20U, 20U), std::pair(36U, 20U), std::pair(20U, 36U), std::pair(36U, 36U)})
			{
				CHECK_EQ(Rows(X, Y, 5), std::string("######...##.#.##...######"));
			}
			for (uint32_t At = 0; At < 45; ++At)
			{
				CHECK(At < 8 || At > 36 || (Code.IsDark(At, 6) == (At % 2 == 0) && Code.IsDark(6, At) == (At % 2 == 0)));
				CHECK(At > 7 || (!Code.IsDark(At, 7) && !Code.IsDark(7, At) && !Code.IsDark(37, At) && !Code.IsDark(At, 37)));
			}
			for (uint32_t Bit = 0; Bit < 18; ++Bit)
			{
				const bool bDark = (0x07C94U >> Bit & 1U) != 0;
				CHECK(Code.IsDark(34 + (Bit % 3), Bit / 3) == bDark && Code.IsDark(Bit / 3, 34 + (Bit % 3)) == bDark);
			}
		});
	}

	void WritingLookTestsEach()
	{
		LineTests();
		PageTests();
		PictureTests();
		TableTests();
		SquareTests();
	}
} // namespace

extern const FArea DocumentsWritingLookTests;
constinit const FArea DocumentsWritingLookTests("writing", {}, WritingLookTestsEach);

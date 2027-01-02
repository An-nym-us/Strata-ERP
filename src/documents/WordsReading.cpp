// Reading the writing of a printed layout (WordsReading.h). Whether an element is printed at all is asked of each one here, for what
// stands in another; of the outermost ones where the layout is gone through (Filling.cpp).
#include "documents/WordsReading.h"
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/FieldPaths.h"
#include "documents/LayoutValues.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		constexpr uint32_t DeepestWords = 8, DeepestList = 4;
		constexpr size_t MostBlocks = 2000; // in one document
		constexpr FColor NoteEdge{.Red = 0.55F, .Green = 0.60F, .Blue = 0.67F}, NoteGround{.Red = 0.95F, .Green = 0.96F, .Blue = 0.97F};

		constexpr auto Headings = FixedMap<std::string_view, uint32_t>({{"h1", 1U}, {"h2", 2U}, {"h3", 3U}});

		uint32_t HeadingOf(std::string_view Tag) noexcept
		{
			const auto Found = Headings.find(Tag);
			return Found == Headings.end() ? 0 : Found->second;
		}

		constexpr bool IsWhite(char Letter) noexcept
		{
			return Letter == ' ' || Letter == '\n' || Letter == '\r' || Letter == '\t';
		}

		// Takes the white around a sentence off, where the layout goes on in a new line.
		void TrimWords(std::vector<FRun>& Runs)
		{
			// All at once: there may be a hundred thousand.
			Runs.erase(Runs.begin(), std::ranges::find_if_not(Runs, [](const FRun& Run) noexcept
			{ return std::ranges::all_of(Run.Text, IsWhite); }));
			if (!Runs.empty())
			{
				std::string& Text = Runs.front().Text;
				Text.erase(Text.begin(), std::ranges::find_if_not(Text, IsWhite));
			}
			while (!Runs.empty())
			{
				std::string& Text = Runs.back().Text;
				while (!Text.empty() && IsWhite(Text.back()))
				{
					Text.pop_back();
				}
				if (!Text.empty())
				{
					break;
				}
				Runs.pop_back();
			}
		}

	} // namespace

	bool IsWriting(const pugi::xml_node& Node)
	{
		static constexpr auto Tags = FixedSet<std::string_view>({"p", "h1", "h2", "h3", "ul", "ol", "hr", "sign", "picture"});
		const std::string_view Widget = WidgetOf(Node);
		return Tags.contains(Node.name()) || (std::string_view(Node.name()) == "field" && (Widget == "picture" || Widget == "qrcode"));
	}

	void FWordsReading::AddRuns(const pugi::xml_node& Node, const FRun& Look, uint32_t Deep, FSentence& Out) const
	{
		if (Deep > DeepestWords)
		{
			throw FError("the words of a document stand in at most " + std::to_string(DeepestWords) + " others, and <" + Node.name() + "> is deeper");
		}
		for (const pugi::xml_node& Child : Node.children())
		{
			FRun Run = Look;
			const std::string_view Tag = Child.name();
			if (Tag.empty()) // words, or a comment, which has none
			{
				Run.Text = Child.type() == pugi::node_comment ? "" : Child.value();
			}
			else if (!Meets(Record, Child))
			{
				continue;
			}
			else if (Tag == "field")
			{
				FSaid Said = Values.SaidOf(Child, Record);
				Run.Text = std::move(Said.Words);
				const Core::FField* const Field = Run.Text.empty() ? nullptr : EndOf(Core::ClassOf(Record), Child.attribute("name").value()).Field;
				Run.bNumber = !Said.bStandsIn && Field != nullptr && IsNumber(*Field);
			}
			else if (Tag == "br")
			{
				Run.Text = "\n";
			}
			else if (Tag == "b" || Tag == "i" || Tag == "u" || Tag == "span")
			{
				const bool bOwn = Tag == "span";
				Run.bBold = Run.bBold || Tag == "b";
				Run.bItalic = Run.bItalic || Tag == "i";
				Run.bUnderlined = Run.bUnderlined || Tag == "u";
				Run.Size = bOwn && Child.attribute("size") ? SizeSaid(Child) : Run.Size;
				Run.Color = bOwn && Child.attribute("color") ? ColorSaid(Child, "color") : Run.Color;
				Run.Ground = bOwn && Child.attribute("ground") ? ColorSaid(Child, "ground") : Run.Ground;
				AddRuns(Child, Run, Deep + 1, Out);
				continue;
			}
			if (!Run.Text.empty())
			{
				Core::FWorkMeasure::CountAnswer(sizeof(FRun) + Run.Text.size());
				Out.Runs.push_back(std::move(Run));
			}
		}
	}

	FSentence FWordsReading::SentenceOf(const pugi::xml_node& Node) const
	{
		FSentence Out;
		Out.Align = AlignSaid(Node);
		Out.Size = SizeSaid(Node);
		Out.Color = ColorSaid(Node, "color");
		Out.Ground = ColorSaid(Node, "ground");
		AddRuns(Node, {}, 0, Out);
		TrimWords(Out.Runs);
		return Out;
	}

	void FWordsReading::AddBlock(FBlock&& Block, FBlocks& Out)
	{
		++Blocks;
		if (Blocks > MostBlocks)
		{
			throw FError("a document has at most " + std::to_string(MostBlocks) + " parts");
		}
		Core::FWorkMeasure::CountAnswer(sizeof(FBlock));
		Out.push_back(std::move(Block));
	}

	void FWordsReading::AddWords(const pugi::xml_node& Node, uint32_t Heading, FBlocks& Out)
	{
		FBlock Block;
		Block.Words = SentenceOf(Node);
		Block.Heading = Heading;
		if (!Block.Words.Runs.empty())
		{
			AddBlock(std::move(Block), Out);
		}
	}

	void FWordsReading::AddList(const pugi::xml_node& Node, uint32_t Deep, FBlocks& Out)
	{
		if (Deep > DeepestList)
		{
			throw FError("the lists of a document stand at most " + std::to_string(DeepestList) + " deep in each other");
		}
		const bool bNumbers = std::string_view(Node.name()) == "ol";
		size_t Number = 0;
		for (const pugi::xml_node& Point : Node.children("li"))
		{
			if (!Meets(Record, Point))
			{
				continue;
			}
			FBlock Block;
			Block.Words = SentenceOf(Point);
			Block.Deep = Deep;
			if (!Block.Words.Runs.empty())
			{
				++Number;
				Block.Mark = bNumbers ? std::to_string(Number) + "." : "\xE2\x80\xA2"; // a dot
				AddBlock(std::move(Block), Out);
			}
			for (const pugi::xml_node& Inner : Point.children())
			{
				const std::string_view Tag = Inner.name();
				if ((Tag == "ul" || Tag == "ol") && Meets(Record, Inner))
				{
					AddList(Inner, Deep + 1, Out);
				}
			}
		}
	}

	void FWordsReading::AddNote(const pugi::xml_node& Node, FBlocks& Out)
	{
		const auto Note = std::make_shared<const FNote>(FNote{.Edge = ColorSaid(Node, "color").value_or(NoteEdge), .Ground = ColorSaid(Node, "ground").value_or(NoteGround)});
		const size_t First = Out.size();
		if (std::ranges::any_of(Node.children(), IsWriting))
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				if (IsWriting(Child) && Meets(Record, Child))
				{
					AddWriting(Child, Out);
				}
			}
		}
		else
		{
			FBlock Block;
			AddRuns(Node, {}, 0, Block.Words);
			TrimWords(Block.Words.Runs);
			if (!Block.Words.Runs.empty())
			{
				AddBlock(std::move(Block), Out);
			}
		}
		for (size_t At = First; At < Out.size(); ++At)
		{
			Out.at(At).Note = Note;
		}
	}

	void FWordsReading::AddPicture(const pugi::xml_node& Node, const FRecordset& File, FBlocks& Out)
	{
		constexpr int64_t MostSide = 1200; // millimetres, as the largest paper
		FBlock Block;
		Block.Kind = FBlock::EKind::Picture;
		Block.Words.Align = AlignSaid(Node);
		Block.Width = static_cast<double>(NumberWithin(Node, "width", 1, MostSide).value_or(0)) * PointsPerMillimetre;
		Block.Height = static_cast<double>(NumberWithin(Node, "height", 1, MostSide).value_or(0)) * PointsPerMillimetre;
		Block.Picture = File.IsEmpty() ? nullptr : Shelf.PictureOf(File);
		if (Block.Picture)
		{
			AddBlock(std::move(Block), Out);
		}
	}

	// A field that is a picture, or a text as a square code; or the words that stand for either where there is none.
	void FWordsReading::AddField(const pugi::xml_node& Node, FBlocks& Out)
	{
		constexpr int64_t LeastSide = 10, UsualSide = 25, MostSide = 100; // millimetres
		FSaid Said = Values.SaidOf(Node, Record);
		double Side = 0;
		if (WidgetOf(Node) == "picture")
		{
			const FPlace At = Values.PlaceOf(Record, Node.attribute("name").value());
			const bool bPicture = At.Field != nullptr && !At.Record.IsEmpty() && At.Field->Type == ST_F_MANY2ONE && At.Field->LinkedModel->bFiles;
			AddPicture(Node, bPicture ? At.Record.Related(Core::NameToText(At.Field->Name)) : Record.Browse({}), Out);
			if (!Said.bStandsIn)
			{
				return;
			}
		}
		else
		{
			Side = static_cast<double>(NumberWithin(Node, "width", LeastSide, MostSide).value_or(UsualSide)) * PointsPerMillimetre;
		}
		FBlock Block;
		Block.Kind = Said.bStandsIn ? FBlock::EKind::Words : FBlock::EKind::Square;
		Block.Words.Align = AlignSaid(Node);
		Block.Width = Said.bStandsIn ? 0 : Side;
		FRun Run;
		Run.Text = std::move(Said.Words);
		if (!Run.Text.empty())
		{
			Block.Words.Runs.push_back(std::move(Run));
			AddBlock(std::move(Block), Out);
		}
	}

	void FWordsReading::AddWriting(const pugi::xml_node& Node, FBlocks& Out)
	{
		const std::string_view Tag = Node.name();
		if (Tag == "ul" || Tag == "ol")
		{
			AddList(Node, 1, Out);
		}
		else if (Tag == "note")
		{
			AddNote(Node, Out);
		}
		else if (Tag == "field")
		{
			AddField(Node, Out);
		}
		else if (Tag == "picture")
		{
			const std::optional<int64_t> File = NumberWithin(Node, "file", 1, INT64_MAX);
			AddPicture(Node, Record.Env()["ir.attachment"].Browse({File.value_or(0)}), Out);
		}
		else if (Tag == "hr" || Tag == "sign")
		{
			FBlock Block;
			Block.Kind = Tag == "hr" ? FBlock::EKind::Rule : FBlock::EKind::Signature;
			Block.Color = Tag == "hr" ? ColorSaid(Node, "color") : std::nullopt;
			Block.Words = Tag == "hr" ? FSentence() : SentenceOf(Node);
			AddBlock(std::move(Block), Out);
		}
		else
		{
			AddWords(Node, HeadingOf(Tag), Out);
		}
	}

	FPart FWordsReading::ColumnsOf(const pugi::xml_node& Node)
	{
		constexpr std::ptrdiff_t MostBeside = 4;
		// One alone is no mistake: the view is cleaned of the columns that are for roles whoever prints does not hold.
		if (std::ranges::distance(Node.children("column")) > MostBeside)
		{
			throw FError("<columns> of a document holds at most " + std::to_string(MostBeside) + " <column>");
		}
		FPart Out;
		Out.Kind = FPart::EKind::Blocks;
		for (const pugi::xml_node& Column : Node.children("column"))
		{
			if (!Meets(Record, Column))
			{
				continue;
			}
			FBlocks& Written = Out.Beside.emplace_back();
			for (const pugi::xml_node& Child : Column.children())
			{
				if ((IsWriting(Child) || std::string_view(Child.name()) == "note") && Meets(Record, Child))
				{
					AddWriting(Child, Written);
				}
			}
		}
		if (std::ranges::all_of(Out.Beside, [](const FBlocks& Written) noexcept
		{ return Written.empty(); }))
		{
			Out.Beside.clear();
		}
		return Out;
	}

} // namespace Strata::Documents

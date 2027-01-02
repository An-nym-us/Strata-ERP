// Reading how a sheet of labels is divided, and drawing what stands on each (Labels.h).
#include "documents/Labels.h"
#include "Strata/Sdk.h"
#include "documents/Barcode.h"
#include "documents/BlockDrawing.h"
#include "documents/Document.h"
#include "documents/LayoutValues.h"
#include "documents/Pages.h"
#include "documents/Paper.h"
#include "documents/SquareCode.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		constexpr uint32_t MostAcross = 10, MostDown = 40;
		constexpr uint32_t LeastPaper = 10, MostPaper = 1200; // millimetres
		// What office printers leave white of a sheet, and sheets of stickers with it.
		constexpr double SheetTop = 14 * PointsPerMillimetre, SheetSide = 3 * PointsPerMillimetre;

		// One label: everything in the middle, from the top down, as far as there is room.
		class FLabelDrawing
		{
		public:
			FLabelDrawing(IPaper& InPaper, double InFromLeft, double InTop, double InWidth, double InHeight) noexcept
				: Paper(InPaper), FromLeft(InFromLeft + Beside), Width(std::max(InWidth - (2 * Beside), 0.0)), Height(InHeight), Down(InTop + 3), Bottom(InTop + InHeight - 2)
			{
			}

			void DrawAll(const FDocument& Document)
			{
				Write(Document.Title, {.Size = Letters() + 1, .bBold = true, .Color = Ink}, Height < 75 ? 1 : 2);
				for (const FPart& Part : Document.Parts)
				{
					if (Part.Kind == FPart::EKind::Barcode)
					{
						DrawCode(Part.Text);
					}
					else if (Part.Kind == FPart::EKind::Table || Part.Kind == FPart::EKind::Grid)
					{
						throw FError("a label has no room for a table: its layout holds one");
					}
					else if (Part.Kind == FPart::EKind::Blocks)
					{
						for (const FBlocks& Column : Part.Beside)
						{
							std::ranges::for_each(Column, [this](const FBlock& Block)
							{ DrawBlock(Block); });
						}
					}
					else
					{
						for (const FFact& Fact : Part.Facts)
						{
							Write(Fact.Label + ": " + Fact.Value, {.Size = Letters(), .bBold = false, .Color = Ink}, 1);
						}
						Write(Part.Text, {.Size = Letters() + (Part.bLarge ? 2.5 : 0), .bBold = Part.bLarge, .Color = Ink}, Height < 130 ? 1 : 4);
					}
				}
			}

		private:
			static constexpr double Beside = 5;
			std::reference_wrapper<IPaper> Paper;
			double FromLeft, Width, Height;
			double Down, Bottom;

			// Larger labels are read from further away.
			[[nodiscard]] double Letters() const noexcept
			{
				return std::clamp(Height * 0.075, 6.0, 10.0);
			}

			void Write(std::string_view Text, const FTextStyle& Style, size_t MostLines)
			{
				for (const std::string& Line : Paper.get().LinesOf(Text, Style, Width, MostLines))
				{
					if (Down + Step(Style) > Bottom)
					{
						return;
					}
					Paper.get().Write(Line, FromLeft + ((Width - Paper.get().WidthOf(Line, Style)) / 2), Down + (Style.Size * 1.05), Style);
					Down += Style.Size * 1.25;
				}
			}

			void DrawCode(std::string_view Text)
			{
				const double Tall = std::clamp(Height * 0.28, 14.0, 50.0);
				Down += Height * 0.025; // the tails of the letters above do not touch the bars
				if (Down + Tall <= Bottom && DrawBarcode(Paper, Text, {.FromLeft = FromLeft, .Width = Width, .Place = 0.5}, Down, Tall) > 0)
				{
					Down += Tall + 1;
				}
				Write(Text, {.Size = Letters(), .bBold = false, .Color = Ink}, 1);
			}

			// A line from side to side, or one to sign on with room above it; none where that is too much.
			void DrawRule(const FBlock& Block)
			{
				const bool bSign = Block.Kind == FBlock::EKind::Signature;
				const double Above = bSign ? std::clamp(Height * 0.15, 12.0, 34.0) : 2;
				if (Down + Above + 2 <= Bottom) // untested (<= as <): to the point, either way
				{
					Paper.get().DrawLine(FromLeft, Down + Above, FromLeft + Width, Down + Above, bSign ? 0.6 : 0.8, Block.Color.value_or(bSign ? Ink : Quiet));
					Down += Above + 2;
				}
			}

			// A picture or a square code as large as it is to be and there is room for, or the words of anything else, all of one look.
			void DrawBlock(const FBlock& Block)
			{
				if (Block.Kind == FBlock::EKind::Rule || Block.Kind == FBlock::EKind::Signature)
				{
					DrawRule(Block);
				}
				const double Room = std::max(Bottom - Down, 0.0);
				if (Block.Picture)
				{
					const FPlaced Placed = PlacedIn(Block, Width, Room);
					if (Placed.Width * Placed.Height <= 0) // no room is left for it
					{
						return;
					}
					Paper.get().DrawPicture(*Block.Picture, FromLeft + ((Width - Placed.Width) / 2), Down, Placed.Width, Placed.Height);
					Down += Placed.Height + 1;
					return;
				}
				const FTextStyle Style{.Size = Letters(), .bBold = Block.Heading > 0, .Color = Ink};
				std::string Text;
				for (const FRun& Run : Block.Words.Runs)
				{
					const bool bRoom = !Run.bNumber || Paper.get().BeginningOf(Run.Text, Style, Width).Size == Run.Text.size();
					Text += bRoom ? Run.Text : MarksWithin(Paper, Style, Width);
				}
				const double Side = Block.Kind == FBlock::EKind::Square ? std::min({Block.Width, Width, Room}) : 0;
				if (DrawSquareCode(Paper, Text, FromLeft + ((Width - Side) / 2), Down, Side))
				{
					Down += Side;
					return;
				}
				Write(Block.Mark + Text, Style, Height < 130 ? 1 : 4);
			}
		};

	} // namespace

	std::optional<FLabelSheet> LabelSheetOf(const pugi::xml_node& Root)
	{
		const pugi::xml_attribute Labels = Root.attribute("labels");
		if (!Labels)
		{
			return std::nullopt;
		}
		const auto Beside = PairIn(Labels.value(), 1, MostAcross, MostDown);
		if (!Beside)
		{
			throw FError(std::string("labels=\"") + Labels.value() + "\" is not how many labels stand beside and below each other, like 4x12, at most " + std::to_string(MostAcross) + "x" + std::to_string(MostDown));
		}
		FLabelSheet Out{.Across = Beside->first, .Down = Beside->second};
		if (const pugi::xml_attribute Named = Root.attribute("paper"))
		{
			const auto Size = PairIn(Named.value(), LeastPaper, MostPaper, MostPaper);
			if (!Size)
			{
				throw FError(std::string("paper=\"") + Named.value() + "\" is no width and height in millimetres, like 57x32");
			}
			Out.Paper = std::pair<double, double>(Size->first, Size->second);
		}
		return Out;
	}

	void DrawLabels(IPaper& Paper, const std::vector<FDocument>& Documents, const FLabelSheet& Sheet)
	{
		const double Top = Sheet.Paper ? 0 : SheetTop;
		const double Side = Sheet.Paper ? 0 : SheetSide;
		const double Width = (Paper.Width - (2 * Side)) / Sheet.Across;
		const double Height = (Paper.Height - (2 * Top)) / Sheet.Down;
		uint32_t Place = 0;
		for (const FDocument& Document : Documents)
		{
			for (uint32_t Copy = 0; Copy < Document.Copies; ++Copy)
			{
				if (Place == 0)
				{
					Paper.AddPage();
				}
				const uint32_t Row = Place / Sheet.Across;
				FLabelDrawing(Paper, Side + (Width * (Place % Sheet.Across)), Top + (Height * Row), Width, Height).DrawAll(Document);
				Place = (Place + 1) % (Sheet.Across * Sheet.Down);
			}
		}
	}

} // namespace Strata::Documents

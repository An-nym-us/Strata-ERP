// Filling the tables of a printed layout (TableFilling.h): which records are in one and in which order, their cells, and the sums.
#include "documents/TableFilling.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/FieldPaths.h"
#include "documents/LayoutValues.h"
#include "documents/ValueWords.h"
#include "documents/WordsReading.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		constexpr uint32_t MostRows = 10000; // some 250 pages: what is read for a table is held until it is drawn (O9)
		constexpr size_t MostOrders = 3;

		// Whether a column is left out where nothing stands in it.
		bool MayBeLeftOut(const pugi::xml_node& Node)
		{
			return Node.attribute("hide_empty").as_bool();
		}

		// Whether a cell with something in it stays blank: a 0 in a column that may be left out.
		bool IsBlank(const pugi::xml_node& Node, const Core::FField& Field, const FRecordset& Of, const FValueWords& Values)
		{
			return MayBeLeftOut(Node) && IsNumber(Field) && Detail::IsNothing(Values.PlaceOf(Of, Node.attribute("name").value()).Value().AsFloat());
		}

		// The order a list asks for, without what whoever prints may not see, or what is not there any more.
		std::string OrderSaid(const pugi::xml_node& List, const FRecordset& Rows)
		{
			std::string Out;
			const std::vector<std::string> Said = Core::Split(List.attribute("default_order").value(), ',');
			if (Said.size() > MostOrders)
			{
				RefuseValue(List, "default_order", "at most " + std::to_string(MostOrders) + " fields");
			}
			for (const std::string& One : Said)
			{
				const std::string Name = One.substr(0, One.find(' '));
				const FPathEnd End = HasPart(std::string_view(Name), '.') ? FPathEnd{} : EndOf(Core::ClassOf(Rows), Name);
				if (End.Field != nullptr && SeesPath(Rows, Name))
				{
					Out += (Out.empty() ? "" : ", ") + One;
				}
			}
			return Out;
		}

		// The records of a table that its list lets in, in the order it says.
		FRecordset ChosenRows(const pugi::xml_node& List, const FRecordset& Rows)
		{
			const std::string Order = OrderSaid(List, Rows);
			const pugi::xml_attribute Written = List.attribute("domain");
			if (Rows.IsEmpty() || (!Written && Order.empty()))
			{
				return Rows;
			}
			const std::optional<FDomain> Condition = Written ? ConditionOf(Rows, Written.value()) : FDomain();
			return Condition ? Base::Search(Rows.Browse({}), (FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Rows)}} && *Condition).WithArchived().OrderBy(Order)) : Rows.Browse({});
		}

		// Fills one table of records.
		class FListing
		{
		public:
			FListing(const pugi::xml_node& InList, const FRecordset& InRows, const FValueWords& InValues)
				: List(InList), Values(InValues), Rows(ChosenRows(InList, InRows)), GroupName(InList.attribute("default_group_by").value())
			{
			}
			FListing(const FListing&) = delete;
			FListing& operator=(const FListing&) = delete;
			FListing(FListing&&) = delete;
			FListing& operator=(FListing&&) = delete;
			~FListing() = default;

			FPart Fill()
			{
				Out.Kind = FPart::EKind::Table;
				ReadColumns();
				bSums = std::ranges::any_of(Columns, [](const FSummed& Column) noexcept
				{ return Column.bSummed; });
				const std::vector<FGroup> Groups = GroupsOf();
				for (const FGroup& Group : Groups)
				{
					if (!Group.Heading.empty())
					{
						Out.Bands.push_back({.Before = Out.Rows.size(), .Heading = Group.Heading, .Cells = {}});
					}
					for (const FRecordset&& Row : Rows.Browse(Group.Records))
					{
						AddRow(Row);
					}
					AddSums(false, !Group.Heading.empty());
				}
				AddSums(true, !Out.Rows.empty());
				LeaveOutEmpty();
				NameSums();
				return std::move(Out);
			}

		private:
			// A sum as it grows: of one group, or of all.
			struct FAmount
			{
				FExactSum Sum{};
				st_id Currency = 0, Own = 0;       // it is said in, and kept in
				bool bAny = false, bBlank = false; // blank: it cannot be said, in several currencies or too large
			};
			struct FSummed
			{
				pugi::xml_node Node{};
				const Core::FField* Field = nullptr;
				bool bSummed = false, bHeld = false; // held: something stands in it
				FAmount OfGroup{}, OfAll{};
			};
			struct FGroup
			{
				std::string Heading{};
				std::vector<st_id> Records{};
			};

			const pugi::xml_node List;
			const FValueWords& Values;
			const FRecordset Rows;
			const std::string GroupName;
			std::vector<FSummed> Columns{};
			bool bSums = false;
			FPart Out{};

			void ReadColumns()
			{
				constexpr size_t MostFields = 100;
				const Core::FModelClass* const Model = Core::ClassOf(Rows);
				for (const pugi::xml_node& Field : List.children("field"))
				{
					if (Columns.size() == MostFields)
					{
						throw FError("a table of a document has at most " + std::to_string(MostFields) + " columns");
					}
					const std::string Name = Field.attribute("name").value();
					const Core::FField* const Column = EndOf(Model, Name).Field; // one whose app is gone is left out
					// The view is cleaned of the fields whoever prints may not see; not of those a link leads to, nor of secrets for the system.
					if (Column == nullptr || HasFlag(Column->Flags, ST_FF_SECRET) || (HasPart(std::string_view(Name), '.') && !SeesPath(Rows, Name)))
					{
						continue;
					}
					Columns.push_back({.Node = Field, .Field = Column, .bSummed = Field.attribute("sum") && IsNumber(*Column) && SeesPath(Rows, Name)});
					Out.Columns.push_back({.Label = LabelOf(Field, Model), .bRight = IsNumber(*Column), .bBarcode = IsBarcode(Field), .Share = static_cast<double>(NumberWithin(Field, "width", 1, 100).value_or(0)), .StandIns = {}});
				}
			}

			// The records under each value of the field they are grouped by, in the order those come first; all of them where there is none.
			// Two that are called the same are two groups.
			[[nodiscard]] std::vector<FGroup> GroupsOf() const
			{
				const Core::FField* const By = GroupName.empty() ? nullptr : EndOf(Core::ClassOf(Rows), GroupName).Field;
				if (By == nullptr || !SeesPath(Rows, GroupName))
				{
					return {{.Heading = {}, .Records = Rows.Ids()}};
				}
				pugi::xml_document Made;
				pugi::xml_node Asked = Made.append_child("field");
				Asked.append_attribute("name") = GroupName.c_str();
				const std::string Label = LabelOf(Asked, Core::ClassOf(Rows));
				std::vector<FGroup> Groups;
				std::map<std::pair<std::string, st_id>, size_t> Places;
				for (const FRecordset&& Row : Rows)
				{
					const std::string Words = Values.ValueOf(Asked, Row);
					const st_id Linked = By->Type == ST_F_MANY2ONE && !Words.empty() ? Values.PlaceOf(Row, GroupName).Value().AsInt() : 0;
					const auto [Place, bNew] = Places.emplace(std::pair(Words, Linked), Groups.size());
					if (bNew)
					{
						Groups.push_back({.Heading = Label + ": " + (Words.empty() ? "\xE2\x80\x93" : Words), .Records = {}}); // a dash
					}
					Groups.at(Place->second).Records.push_back(Row.Id());
				}
				return Groups;
			}

			void AddRow(const FRecordset& Row)
			{
				std::vector<std::string> Cells;
				for (FSummed& Column : Columns)
				{
					FSaid Said = Values.SaidOf(Column.Node, Row); // nothing where the user may not see it
					const bool bHeld = !Said.Words.empty() && !Said.bStandsIn;
					const bool bBlank = bHeld && IsBlank(Column.Node, *Column.Field, Row, Values);
					Column.bHeld = Column.bHeld || (bHeld && !bBlank);
					if (Said.bStandsIn)
					{
						Core::FWorkMeasure::CountAnswer(64); // its place in the list
						Out.Columns.at(Cells.size()).StandIns.insert(Out.Rows.size());
					}
					Cells.push_back(bBlank ? std::string() : std::move(Said.Words));
					if (Column.bSummed)
					{
						Count(Column, Row);
					}
				}
				Out.Rows.push_back(std::move(Cells));
			}

			void Count(FSummed& Column, const FRecordset& Row) const
			{
				const FPlace At = Values.PlaceOf(Row, Column.Node.attribute("name").value());
				const FValue Value = At.Value();
				if (Value.IsNull())
				{
					return;
				}
				const st_id Currency = Values.CurrencyFor(Column.Node, At).Id();
				const st_id Own = FValueWords::OwnCurrencyOf(At);
				for (FAmount* const Into : {&Column.OfGroup, &Column.OfAll})
				{
					Into->bBlank = !Into->Sum.Add(Value.AsFloat()) || Into->bBlank || (Into->bAny && (Into->Currency != Currency || Into->Own != Own));
					Into->Currency = Currency;
					Into->Own = Own;
					Into->bAny = true;
				}
			}

			// The sums below a group, or below them all.
			void AddSums(bool bAll, bool bWanted)
			{
				std::vector<std::string> Cells(Columns.size());
				for (size_t At = 0; At < Columns.size(); ++At)
				{
					FSummed& Column = Columns.at(At);
					if (!Column.bSummed)
					{
						continue;
					}
					const FAmount Amount = bAll ? Column.OfAll : std::exchange(Column.OfGroup, {});
					const FRecordset Currency = Rows.Env().Sudo()["res.currency"].Browse(Amount.Currency == 0 ? std::vector<st_id>() : std::vector<st_id>{Amount.Currency});
					Cells.at(At) = Amount.bBlank || !Amount.bAny ? std::string() : Values.NumberSaid(Column.Node, *Column.Field, Amount.Sum.Total(), Currency);
				}
				if (bSums && bWanted)
				{
					Out.Bands.push_back({.Before = Out.Rows.size(), .Heading = {}, .Cells = std::move(Cells)});
				}
			}

			// Leaves out the columns that say so and have nothing in any row, and the sums where that was all they were of.
			void LeaveOutEmpty()
			{
				std::vector<size_t> Kept;
				for (size_t At = 0; At < Columns.size(); ++At)
				{
					if (Columns.at(At).bHeld || !MayBeLeftOut(Columns.at(At).Node))
					{
						Kept.push_back(At);
					}
				}
				Columns = OnlyThese(Kept, Columns);
				Out.Columns = OnlyThese(Kept, Out.Columns);
				for (std::vector<std::string>& Cells : Out.Rows)
				{
					Cells = OnlyThese(Kept, Cells);
				}
				const bool bLeft = std::ranges::any_of(Columns, [](const FSummed& Column) noexcept
				{ return Column.bSummed; });
				std::erase_if(Out.Bands, [bLeft](const FBand& Band) noexcept
				{ return !Band.Cells.empty() && !bLeft; });
				for (FBand& Band : Out.Bands)
				{
					Band.Cells = Band.Cells.empty() ? Band.Cells : OnlyThese(Kept, Band.Cells); // the name of a group has none
				}
			}

			template <typename TOne>
			static std::vector<TOne> OnlyThese(const std::vector<size_t>& Kept, std::vector<TOne>& All)
			{
				std::vector<TOne> Left;
				for (const size_t At : Kept)
				{
					Left.push_back(std::move(All.at(At)));
				}
				return Left;
			}

			// Writes the words of each sum, now that it is known which columns there are: in the first one where that adds up nothing itself
			// and has no other words yet, or else before the sum.
			void NameSums()
			{
				for (FBand& Band : Out.Bands)
				{
					for (size_t At = 0; At < Band.Cells.size(); ++At)
					{
						const FSummed& Column = Columns.at(At);
						const std::string Label = Column.bSummed ? Column.Node.attribute("sum").value() : "";
						std::string& First = Band.Cells.front();
						if (!Label.empty() && !Columns.front().bSummed && (First.empty() || First == Label))
						{
							First = Label;
						}
						else if (!Label.empty())
						{
							std::string& Said = Band.Cells.at(At);
							Said = Label + (Said.empty() ? "" : " ") + Said;
						}
					}
				}
			}
		};

		// The cells of one <tr>.
		std::vector<FCell> CellsOf(const pugi::xml_node& Row, const FRecordset& Record, const FWordsReading& Reading)
		{
			constexpr size_t MostColumns = 12;
			std::vector<FCell> Out;
			for (const pugi::xml_node& Cell : Row.children())
			{
				const std::string_view Tag = Cell.name();
				if (Tag != "td" && Tag != "th")
				{
					continue;
				}
				if (Out.size() == MostColumns)
				{
					throw FError("a <table> of a document has at most " + std::to_string(MostColumns) + " columns");
				}
				Core::FWorkMeasure::CountAnswer(sizeof(FCell));
				Out.push_back({.Words = Meets(Record, Cell) ? Reading.SentenceOf(Cell) : FSentence(), .bHeading = Tag == "th"}); // one that is not printed keeps its place
			}
			return Out;
		}

	} // namespace

	std::string LabelOf(const pugi::xml_node& Node, const Core::FModelClass* Model)
	{
		const pugi::xml_attribute Own = Node.attribute("string");
		const std::string Name = Node.attribute("name").value();
		if (Own != nullptr)
		{
			return Own.value();
		}
		const FPathEnd End = EndOf(Model, Name);
		return (End.Field != nullptr) ? Core::DeclaredText(End.Model, "field." + Core::NameToText(End.Field->Name), End.Field->Label) : Name;
	}

	FPart ListedTable(const pugi::xml_node& Node, const FRecordset& Record, const FValueWords& Values)
	{
		const Core::FField* const Link = FieldOf(Core::ClassOf(Record), Node.attribute("name").value());
		if ((Link == nullptr) || !Core::IsMany(Link->Type) || !Core::FieldShownThrough(Record.Env().Raw(), Core::ClassOf(Record), *Link))
		{
			return {}; // its app is gone, or the user may not see it
		}
		const FRecordset Rows = Record.Related(Core::NameToText(Link->Name)).Seen();
		if (Rows.Num() > MostRows)
		{
			throw FError("a table of more than " + std::to_string(MostRows) + " lines is not printed, and '" + Core::NameToText(Link->Name) + "' has " + std::to_string(Rows.Num()));
		}
		Values.KnowSeen(Rows); // untested: only spares asking again
		return FListing(Node.child("list"), Rows, Values).Fill();
	}

	FPart OwnTable(const pugi::xml_node& Node, const FRecordset& Record, const FWordsReading& Reading)
	{
		constexpr size_t MostOwnRows = 500;
		FPart Out;
		Out.Kind = FPart::EKind::Grid;
		size_t Widest = 0;
		for (const pugi::xml_node& Row : Node.children("tr"))
		{
			if (Out.Grid.Rows.size() == MostOwnRows)
			{
				throw FError("a <table> of a document has at most " + std::to_string(MostOwnRows) + " rows");
			}
			std::vector<FCell> Cells = Meets(Record, Row) ? CellsOf(Row, Record, Reading) : std::vector<FCell>();
			if (!Cells.empty()) // none are left where all are for roles whoever prints does not hold
			{
				Widest = std::max(Widest, Cells.size());
				Out.Grid.Rows.push_back(std::move(Cells));
			}
		}
		for (std::vector<FCell>& Cells : Out.Grid.Rows)
		{
			Cells.resize(Widest);
		}
		for (const pugi::xml_node& Column : Node.children("col"))
		{
			if (Out.Grid.Shares.size() < Widest)
			{
				Out.Grid.Shares.push_back(static_cast<double>(NumberWithin(Column, "width", 1, 100).value_or(0)));
			}
		}
		Out.Grid.Shares.resize(Widest);
		return Out;
	}

} // namespace Strata::Documents

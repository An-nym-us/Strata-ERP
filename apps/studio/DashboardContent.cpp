// Reading what a dashboard is made of, and working out what of it is for whom (DashboardContent.h).
#include "Apps.h"
#include "Checks.h"
#include "Conditions.h"
#include "Dashboard.h"
#include "DashboardContent.h"
#include "Entries.h"
#include "FlowValues.h"
#include "Members.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <tuple>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;
using Studio::FDocument;

namespace
{
	using enum Studio::EMember;
	using Studio::FMember;
	using Studio::MemberAt;
	using Studio::TextIn;

	// ---- the kinds of tile ----

	constexpr int64_t MostTitle = 100, MostWords = 2000; // characters
	constexpr int64_t FewestRecords = 3, MostRecords = 20;
	constexpr int64_t MostValues = 3;                   // of a table, in each of its columns
	constexpr size_t MostDigits = 12, MostDecimals = 2; // of a number that is typed
	constexpr int64_t LongestNumber = MostDigits + 1 + MostDecimals;

	constexpr std::string_view Periods[] = {"", "today", "week", "month", "quarter", "year", "last_month", "last_30", "last_365", "next_7", "late"};
	constexpr std::string_view Totals[] = {"sum", "avg", "min", "max"};
	constexpr std::string_view Tones[] = {"", "success", "warning", "danger", "info"};
	constexpr std::string_view Drawings[] = {"bar", "line", "pie"};
	constexpr std::string_view DateParts[] = {"", "hour", "day", "week", "month", "quarter", "year"};
	constexpr std::string_view Orders[] = {"", "asc", "desc"}, TableOrders[] = {"", "asc", "name"};
	constexpr std::string_view HowMany = "__count"; // among the values of a table: how many records there are
	constexpr std::string_view Against[] = {"", "before", "year"};
	constexpr std::string_view SumsHow[] = {"plus", "minus", "times", "divided", "percent"}; // the client works it out: sums.js

	// What every tile can say, and what every one that counts or lists records can.
	constexpr FMember OfAll[] = {{"title", Label, 0, MostTitle}, {"roles", Names, 0, Studio::MostRoles}};
	constexpr std::array<FMember, 6> OfSource{{{"model", Name}, {"rules", Rules, 0, Studio::MostRules}, {"date", Name}, {"period", Choice, 0, 0, Periods}, {"follows", Lines, 0, Studio::MostFilters}, {"from", Reference}}};
	constexpr FMember OfFollowing[] = {{"filter", Code}, {"field", Name}};

	template <size_t NumOwn>
	constexpr std::array<FMember, OfSource.size() + NumOwn> WithSource(const std::array<FMember, NumOwn>& Own)
	{
		std::array<FMember, OfSource.size() + NumOwn> Out{{}};
		std::ranges::copy(Own, std::ranges::copy(OfSource, Out.begin()).out);
		return Out;
	}
	constexpr auto OfNumber = WithSource(std::array<FMember, 6>{{{"measure", Name}, {"how", Choice, 0, 0, Totals}, {"tone", Choice, 0, 0, Tones}, {"against", Choice, 0, 0, Against}, {"goal", Label, 0, LongestNumber}, {"less", Flag}}});
	constexpr auto OfChart = WithSource(std::array<FMember, 7>{{{"measure", Name}, {"how", Choice, 0, 0, Totals}, {"drawn", Choice, 0, 0, Drawings}, {"by", Name}, {"part", Choice, 0, 0, DateParts}, {"then_by", Name}, {"order", Choice, 0, 0, Orders}}});
	constexpr auto OfRecords = WithSource(std::array<FMember, 4>{{{"fields", Names, 1, Studio::MostColumns}, {"sort", Name}, {"down", Flag}, {"most", Number, FewestRecords, MostRecords}}});
	constexpr auto OfTable = WithSource(std::array<FMember, 7>{{{"by", Name}, {"part", Choice, 0, 0, DateParts}, {"across", Name}, {"across_part", Choice, 0, 0, DateParts}, {"values", Names, 1, MostValues}, {"how", Choice, 0, 0, Totals}, {"order", Choice, 0, 0, TableOrders}}});
	constexpr FMember OfWords[] = {{"text", Long, 0, MostWords}};
	constexpr FMember OfSum[] = {{"first", Code}, {"how", Choice, 0, 0, SumsHow}, {"second", Code}, {"number", Label, 0, LongestNumber}, {"tone", Choice, 0, 0, Tones}, {"goal", Label, 0, LongestNumber}, {"less", Flag}};

	constexpr std::string_view NumberNeeds[] = {"model"}, SumNeeds[] = {"first", "how"}, ChartNeeds[] = {"model", "by"}, RecordsNeed[] = {"model", "fields"}, TableNeeds[] = {"model", "by", "values"};

	struct FTileKind
	{
		std::string_view Type;
		TListView<const FMember> Members;
		Studio::FChoices Needed; // of them, which have to say something
	};
	constexpr FTileKind TileKinds[] = {{"number", OfNumber, NumberNeeds}, {"chart", OfChart, ChartNeeds}, {"records", OfRecords, RecordsNeed}, {"table", OfTable, TableNeeds}, {"sum", OfSum, SumNeeds}, {"words", OfWords, {}}};

	// What of a tile names nothing it shows that could be gone: how it looks, where it stands, and what it follows, which is asked by itself.
	constexpr std::string_view OnlyLooks[] = {"id", "col", "span", "row", "rows", "title", "tone", "drawn", "most", "roles", "against", "goal", "less", "follows", "from"};

	// ---- what readers can choose ----

	constexpr int64_t MostFilterLabel = 60, MostStart = 100; // characters
	constexpr size_t ShortestFilter = 4;                     // letters of its id, which stands in the address: the names the client has there are shorter
	constexpr std::string_view FilterKinds[] = {"date", "link", "choice", "text"};
	constexpr FMember OfFilter[] = {{"kind", Choice, 0, 0, FilterKinds}, {"model", Name}, {"label", Label, 0, MostFilterLabel}, {"start", Label, 0, MostStart}};

	// Whether a filter can begin with this. The keys a choice has are the field's: one that is gone is passed over where it is read.
	bool CanBeginWith(std::string_view Kind, std::string_view Model, std::string_view Start)
	{
		if (Kind == "date")
		{
			return Studio::IsAmong(Periods, Start);
		}
		return Start.empty() || Kind == "choice" || (Kind == "link" && Model == "res.users" && Start == "me");
	}

	// The filter a line of a tile's "follows" names. It is there: DashboardIn refuses a dashboard without it.
	const FDocument& FilterOf(const FDocument& Content, const FDocument& Line)
	{
		return *std::ranges::find_if(MemberAt(Content, "filters"), [&](const FDocument& One)
		{ return MemberAt(One, "id") == MemberAt(Line, "filter"); });
	}

	// Whether a tile can be about a time that has one before it: its own, or one a reader chooses.
	bool HasTimeBefore(const FDocument& Content, const FDocument& Tile)
	{
		const std::string_view Period = TextIn(MemberAt(Tile, "period"));
		return (!Period.empty() && Period != "late") || std::ranges::any_of(MemberAt(Tile, "follows"), [&](const FDocument& Line)
		{ return MemberAt(FilterOf(Content, Line), "kind") == "date"; });
	}

	// A number as it is kept that somebody typed: up to twelve digits, and one or two more after a point.
	bool IsTypedNumber(std::string_view Text)
	{
		const auto AreDigits = [](std::string_view Part, size_t Most)
		{ return !Part.empty() && Part.size() <= Most && std::ranges::all_of(Part, Ascii::IsDigit); };
		const size_t Point = std::min(Text.find('.'), Text.size());
		return AreDigits(Text.substr(0, Point), MostDigits) && (Point == Text.size() || AreDigits(Text.substr(Point + 1), MostDecimals));
	}

	// Whether nothing but zeros was typed.
	bool IsZero(std::string_view Text)
	{
		return Text.find_first_of("123456789") == std::string_view::npos;
	}

	// ---- numbers that are worked out of others ----

	std::string Said(const FDocument& Tile, std::string_view Key)
	{
		return std::string(TextIn(MemberAt(Tile, Key)));
	}

	// The ids of the tiles a sum is made of; none of any other tile.
	std::vector<std::string> PartsOf(const FDocument& Tile)
	{
		std::vector<std::string> Out;
		for (const std::string_view Key : {"first", "second"})
		{
			if (std::string Part = Said(Tile, Key); !Part.empty())
			{
				Out.push_back(std::move(Part));
			}
		}
		return Out;
	}

	// The tile of this id, or null.
	const FDocument* TileCalled(const FDocument& Tiles, std::string_view Id)
	{
		const auto Found = std::ranges::find_if(Tiles, [&](const FDocument& One)
		{ return TextIn(MemberAt(One, "id")) == Id; });
		return Found == Tiles.end() ? nullptr : &*Found;
	}

	// Whether a sum is made of itself, however long the way round is. Each tile is gone to once, so it ends after as many steps as there are.
	bool IsMadeOfItself(const FDocument& Tiles, const FDocument& Sum)
	{
		std::set<std::string> Met;
		std::vector<std::string> Waiting = PartsOf(Sum);
		while (!Waiting.empty())
		{
			const std::string Id = std::move(Waiting.back());
			Waiting.pop_back();
			if (const FDocument* const Tile = TileCalled(Tiles, Id); Tile != nullptr && Met.insert(Id).second)
			{
				std::ranges::copy(PartsOf(*Tile), std::back_inserter(Waiting));
			}
		}
		return Met.contains(Said(Sum, "id"));
	}

	// The ids of the tiles that are not there for somebody: those `IsThere` says no to, and with them every number that is worked out of one
	// of them, also through another one.
	std::set<std::string> TilesGone(const FDocument& Tiles, const std::function<bool(const FDocument&)>& IsThere)
	{
		std::set<std::string> Out;
		for (const FDocument& Tile : Tiles)
		{
			if (!IsThere(Tile))
			{
				Out.insert(Said(Tile, "id"));
			}
		}
		for (size_t Before = Tiles.size() + 1; Before != Out.size();)
		{
			Before = Out.size();
			for (const FDocument& Tile : Tiles)
			{
				const std::vector<std::string> Parts = PartsOf(Tile);
				const bool bGoes = std::ranges::any_of(Parts, [&](const std::string& Part)
				{ return Out.contains(Part); });
				if (bGoes)
				{
					Out.insert(Said(Tile, "id"));
				}
			}
		}
		return Out;
	}

	// Goes through a dashboard with the walk that is shared with everything Studio arranges.
	class FDashboardCheck : public Studio::TMemberCheck<FDashboardCheck>
	{
	public:
		void CheckDashboard(const FDocument& Content)
		{
			static constexpr std::string_view Needed[] = {"name", "place", "roles", "items"};
			static constexpr FMember Members[] = {{"place", Reference}, {"roles", Names, 0, Studio::MostRoles}, {"first", Flag}};
			static constexpr FMember Later[] = {{"filters", Lines, 0, Studio::MostFilters}, {"under", Reference}, {"after", Reference}}; // looked at below
			Place = LOCTEXT("TheDashboard", "The dashboard").ToString();
			RequireKeys(Content, Needed, Members, Later);
			CheckMembers(Content, Members, {});
			CheckStanding(Content);
			if (!Studio::IsOneLine(TextAt(Content, "name"), Studio::LongestEntry))
			{
				throw FError(FLocText::Format(LOCTEXT("DashboardLong", "A dashboard has a name of at most {0} characters, on one line."), Studio::LongestEntry));
			}
			if (Content.contains("filters"))
			{
				const FDocument& Filters = ListAt(Content, "filters", Studio::MostFilters);
				for (size_t Nth = 0; Nth < Filters.size(); ++Nth)
				{
					CheckFilter(Filters[Nth], Nth);
				}
				Place = LOCTEXT("TheDashboard", "The dashboard").ToString();
			}
			const FDocument& Tiles = ListAt(Content, "items", Studio::MostTiles);
			for (size_t Nth = 0; Nth < Tiles.size(); ++Nth)
			{
				CheckTile(Content, Tiles[Nth], Studio::NameOfTile(Nth));
			}
			for (size_t Nth = 0; Nth < Tiles.size(); ++Nth) // once it is known that all are tiles
			{
				if (MemberAt(Tiles[Nth], "type") == "sum")
				{
					Place = Studio::NameOfTile(Nth);
					CheckSum(Tiles, Tiles[Nth]);
				}
			}
		}

		bool FitsOwn(std::string_view Text, Studio::EMember Kind) const
		{
			return Kind == Name && Studio::IsPlainName(Text);
		}

		void CheckOwn(const FDocument& Object, const FMember& Member) const
		{
			if (Member.Kind == Names)
			{
				CheckNames(Object, Member);
			}
			else if (Member.Kind == Rules)
			{
				const FDocument& Conditions = ListAt(Object, Member.Key, static_cast<size_t>(Member.Most));
				if (!Conditions.empty())
				{
					Studio::ConditionsText(Conditions); // refuses what are none
				}
			}
			else if (const FDocument& Record = MemberAt(Object, Member.Key); Record != "" && !Studio::IsReference(Record))
			{
				RefuseKind(Member.Key);
			}
		}

	private:
		std::set<std::string, std::less<>> IdsOfFilters{};

		// Where it stands in its app, or on the home screen, is said in one way.
		void CheckStanding(const FDocument& Content) const
		{
			const std::optional<Studio::FMenuPlace> Under = Studio::MenuPlaceIn(Content, "under"), After = Studio::MenuPlaceIn(Content, "after");
			if (Under && MemberAt(Content, "place") == "")
			{
				RefuseValue("under", "");
			}
			if (After && MemberAt(Content, "first") == true)
			{
				RefuseValue("first", "after");
			}
			if (After && !After->Entry.empty()) // its menu is another entry's after the next publishing
			{
				RefuseValue("after", After->Entry);
			}
		}

		void CheckFilter(const FDocument& Filter, size_t Nth)
		{
			static constexpr std::string_view Needed[] = {"id", "kind"};
			CheckObject(Filter, FLocText::Format(LOCTEXT("Filter", "Filter {0}"), Nth + 1), Needed, OfFilter, {});
			TakeId(Filter);
			const std::string_view Id = TextIn(MemberAt(Filter, "id")), Kind = TextIn(MemberAt(Filter, "kind")), Model = TextIn(MemberAt(Filter, "model"));
			if (!Id.starts_with('f') || Id.size() < ShortestFilter)
			{
				RefuseValue("id", Id);
			}
			if ((Kind == "link") == Model.empty())
			{
				RefuseValue("model", Model);
			}
			if (!CanBeginWith(Kind, Model, TextIn(MemberAt(Filter, "start"))))
			{
				throw FError(FLocText::Format(LOCTEXT("FilterStart", "{0}: it cannot begin with that."), Place));
			}
			IdsOfFilters.emplace(Id);
		}

		// What a tile follows is on the dashboard, once each, by a field of its own records or of records these are linked to.
		void CheckFollows(const FDocument& Tile) const
		{
			std::set<std::string_view> Met;
			for (const FDocument& Line : MemberAt(Tile, "follows"))
			{
				const std::string_view Filter = TextIn(MemberAt(Line, "filter")), Field = TextIn(MemberAt(Line, "field"));
				if (!IdsOfFilters.contains(Filter))
				{
					throw FError(FLocText::Format(LOCTEXT("FollowsNothing", "{0}: it follows something that is not on this dashboard."), Place));
				}
				if (Field.empty() || std::ranges::count(Field, '.') > 1 || !Met.insert(Filter).second)
				{
					RefuseValue("follows", Field);
				}
			}
		}

		// What a number is held against. Other tiles have none of it.
		void CheckComparison(const FDocument& Content, const FDocument& Tile) const
		{
			const std::string_view Goal = TextIn(MemberAt(Tile, "goal"));
			if (!Goal.empty() && (!IsTypedNumber(Goal) || IsZero(Goal)))
			{
				throw FError(FLocText::Format(LOCTEXT("NoGoal", "{0}: a goal is a number above 0, with at most {1} digits and {2} decimals."), Place, MostDigits, MostDecimals));
			}
			if (!TextIn(MemberAt(Tile, "against")).empty() && !HasTimeBefore(Content, Tile))
			{
				throw FError(FLocText::Format(LOCTEXT("NoTimeBefore", "{0}: choose a time that has one before it, to compare with."), Place));
			}
		}

		// A table counts each of its values once, and has not the same along both sides: of one date these can be two parts of it.
		void CheckTable(const FDocument& Tile) const
		{
			std::set<std::string_view> Met;
			for (const FDocument& Value : MemberAt(Tile, "values"))
			{
				if (!Met.insert(TextIn(Value)).second)
				{
					RefuseValue("values", TextIn(Value));
				}
			}
			const std::string_view Across = TextIn(MemberAt(Tile, "across")), Part = TextIn(MemberAt(Tile, "part")), AcrossPart = TextIn(MemberAt(Tile, "across_part"));
			if (Across == TextIn(MemberAt(Tile, "by")) && (Part.empty() || AcrossPart.empty() || Part == AcrossPart))
			{
				RefuseValue("across", Across);
			}
		}

		// A sum is made of one number of the same dashboard and of another one, or of one that was typed.
		void CheckSum(const FDocument& Tiles, const FDocument& Tile) const
		{
			const std::string_view Second = TextIn(MemberAt(Tile, "second")), Typed = TextIn(MemberAt(Tile, "number")), How = TextIn(MemberAt(Tile, "how"));
			if (Second.empty() == Typed.empty())
			{
				RefuseValue("second", Second);
			}
			for (const std::string& Part : PartsOf(Tile))
			{
				const FDocument* const Found = TileCalled(Tiles, Part);
				if (Found == nullptr || (MemberAt(*Found, "type") != "number" && MemberAt(*Found, "type") != "sum"))
				{
					throw FError(FLocText::Format(LOCTEXT("SumOfNothing", "{0}: a number it is worked out from is not on this dashboard."), Place));
				}
			}
			if (!Typed.empty() && (!IsTypedNumber(Typed) || (IsZero(Typed) && (How == "divided" || How == "percent"))))
			{
				throw FError(FLocText::Format(LOCTEXT("SumWithNoNumber", "{0}: type a number with at most {1} digits and {2} decimals."), Place, MostDigits, MostDecimals));
			}
			if (IsMadeOfItself(Tiles, Tile))
			{
				throw FError(FLocText::Format(LOCTEXT("SumOfItself", "{0} is worked out from itself. Choose another number."), Place));
			}
		}

		void CheckTile(const FDocument& Content, const FDocument& Tile, const std::string& Called)
		{
			Place = Called;
			const std::string_view Type = Tile.is_object() ? TextIn(MemberAt(Tile, "type")) : std::string_view();
			const auto* const Kind = std::ranges::find(TileKinds, Type, &FTileKind::Type);
			if (Kind == std::end(TileKinds))
			{
				RefuseKind("type");
			}
			RequireKeys(Tile, Studio::PlaceKeys, Kind->Members, OfAll);
			TakeId(Tile);
			CheckPlace(Tile);
			CheckMembers(Tile, OfAll, {});
			CheckMembers(Tile, Kind->Members, OfFollowing);
			RequireSaid(Tile, Kind->Needed);
			for (const std::string_view Key : Kind->Needed)
			{
				if (MemberAt(Tile, Key) == "")
				{
					RefuseValue(Key, "");
				}
			}
			if (!TextIn(MemberAt(Tile, "period")).empty() && TextIn(MemberAt(Tile, "date")).empty())
			{
				RefuseValue("date", "");
			}
			CheckFollows(Tile);
			CheckComparison(Content, Tile);
			if (Type == "table")
			{
				CheckTable(Tile);
			}
		}

		void CheckNames(const FDocument& Object, const FMember& Member) const
		{
			const FDocument& List = ListAt(Object, Member.Key, static_cast<size_t>(Member.Most));
			if (static_cast<int64_t>(List.size()) < Member.Least || !std::ranges::all_of(List, [](const FDocument& One)
			{ return Studio::IsPlainName(TextIn(One)); }))
			{
				RefuseKind(Member.Key);
			}
		}
	};

	// ---- asking for a tile as somebody ----

	// Asks for what a tile shows as whoever the records are read for, and for none of it: that no record has the number 0 is known
	// only to the database, and before it is asked, the engine has refused a model, a field and a rule that they may not use.
	FDomain NothingOf(const FDocument& Tile)
	{
		std::vector<std::string> Fields = Studio::FieldsIn(MemberAt(Tile, "rules"));
		for (const FDocument& Column : MemberAt(Tile, "fields"))
		{
			Fields.push_back(Column.get<std::string>());
		}
		if (const std::string Date = Said(Tile, "date"); !Date.empty())
		{
			Fields.push_back(Date);
		}
		FDomain Out{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(0)}};
		for (const std::string& Field : Fields)
		{
			Out.Where(Field, ST_NE, FValue());
		}
		return Out;
	}

	// Whether a field of these records is of one of these types; one that is not there is of none.
	bool IsOfType(const FRecordset& Records, const std::string& Field, std::initializer_list<uint32_t> Types)
	{
		const st_field_slot* const Slot = Studio::SlotOf(Records, Field);
		return Slot && std::ranges::find(Types, Slot->type) != Types.end();
	}

	// The numbers a tile adds up, by the names of their fields: one of a number or a chart, each of a table's. How many there are is no field.
	std::vector<std::string> MeasuredBy(const FDocument& Tile)
	{
		std::vector<std::string> Out;
		if (const FDocument& Values = MemberAt(Tile, "values"); Values.is_array())
		{
			Out = Values.get<std::vector<std::string>>();
		}
		else
		{
			const std::string Measure = Said(Tile, "measure");
			Out.push_back(Measure.empty() ? std::string(HowMany) : Measure);
		}
		return Out;
	}

	// What is grouped by, a date by a part of it: "date_order:month". Empty for nothing.
	std::string GroupedBy(const FDocument& Tile, std::string_view Key, std::string_view PartKey)
	{
		const std::string Part = Said(Tile, PartKey);
		return Said(Tile, Key) + (Part.empty() ? "" : ":" + Part);
	}

	// Adds up as a number, a chart or a table does, of no records at all: refused where whoever asks may not. Its groups: none, one, or one
	// within the other. A table's values are asked for one by one, so each by itself has to be there for them.
	void AddUpNothing(const FRecordset& Records, const FDocument& Tile)
	{
		const std::string How = Said(Tile, "how"), By = GroupedBy(Tile, "by", "part");
		const std::string Within = Said(Tile, "type") == "table" ? GroupedBy(Tile, "across", "across_part") : Said(Tile, "then_by");
		const FDomain Nothing = NothingOf(Tile);
		for (const std::string& Measure : MeasuredBy(Tile))
		{
			const std::string Total = Measure == HowMany ? Measure : Measure + ":" + (How.empty() ? "sum" : How);
			if (By.empty())
			{
				std::ignore = Records.ReadGroup(Nothing, {}, {Total});
			}
			else if (Within.empty())
			{
				std::ignore = Records.ReadGroup(Nothing, {By}, {Total});
			}
			else
			{
				std::ignore = Records.ReadGroup(Nothing, {By, Within}, {Total});
			}
		}
	}

	// Whether all a tile adds up are numbers: of a date there is a smallest one, but no tile draws it. How many there are goes by its own word
	// among the values of a table alone; as a "measure" that is no field, as any other word that names none.
	bool AreNumbers(const FRecordset& Records, const FDocument& Tile)
	{
		const bool bHasMeasure = !Said(Tile, "measure").empty();
		return std::ranges::all_of(MeasuredBy(Tile), [&](const std::string& Measure)
		{ return (Measure == HowMany && !bHasMeasure) || IsOfType(Records, Measure, {ST_F_INT, ST_F_FLOAT, ST_F_MONETARY}); });
	}

	// Whether whoever `Env` works for can be shown a tile: with their rights alone it would be filled. Why not is nobody's business.
	bool CanBeShown(const FEnv& Env, const FDocument& Tile)
	{
		if (const FDocument& Type = MemberAt(Tile, "type"); Type == "words" || Type == "sum") // a sum is there where all it is made of is (TilesGone)
		{
			return true;
		}
		const std::string Model = Said(Tile, "model"), Date = Said(Tile, "date");
		if (!Env.HasModel(Model))
		{
			return false;
		}
		try
		{
			const FRecordset Records = Env[Model];
			if (!AreNumbers(Records, Tile) || (!Date.empty() && !IsOfType(Records, Date, {ST_F_DATE, ST_F_DATETIME})))
			{
				return false;
			}
			if (MemberAt(Tile, "type") == "records")
			{
				const std::string Sort = Said(Tile, "sort");
				Base::Search(Records, Sort.empty() ? NothingOf(Tile) : NothingOf(Tile).OrderBy(Sort, MemberAt(Tile, "down") == true));
			}
			else
			{
				AddUpNothing(Records, Tile);
			}
			return true;
		}
		catch (const FFault&) // a mistake of ours or of the app's, not a refusal: it is not told as a tile that is not for them
		{
			throw;
		}
		catch (const FError&)
		{
			return false;
		}
	}

	// ---- the fields tiles follow filters by ----

	// Whether a field of these records is of the kind a filter chooses by.
	bool IsOfFilter(const FRecordset& Records, const FDocument& Filter, const std::string& Field)
	{
		const std::string Kind = Said(Filter, "kind");
		if (const size_t Point = Field.find('.'); Point != std::string::npos)
		{
			// Of several linked records one could be late enough and another early enough: a time is asked for by both, so it needs a single one.
			const std::string Link = Field.substr(0, Point);
			const bool bLeads = IsOfType(Records, Link, {ST_F_MANY2ONE}) || (Kind != "date" && IsOfType(Records, Link, {ST_F_ONE2MANY, ST_F_MANY2MANY}));
			return bLeads && IsOfFilter(Records.Related(Link), Filter, Field.substr(Point + 1));
		}
		if (Kind == "date")
		{
			return IsOfType(Records, Field, {ST_F_DATE, ST_F_DATETIME});
		}
		if (Kind == "choice")
		{
			return IsOfType(Records, Field, {ST_F_SELECTION, ST_F_BOOL});
		}
		if (Kind == "text")
		{
			return IsOfType(Records, Field, {ST_F_CHAR, ST_F_TEXT});
		}
		const std::string Model = Said(Filter, "model");
		return IsOfType(Records, Field, {ST_F_MANY2ONE, ST_F_MANY2MANY}) && Records.Related(Field).Model() == Model && Studio::MayRead(Records.Env(), Model);
	}

	// The lines of a tile's "follows" that whoever `Env` works for could choose by themselves, asking for the same records. Why not is
	// nobody's business.
	// review: that a field behind a link is refused to whom it is not there for, as one of the records themselves is
	FDocument FollowedBy(const FEnv& Env, const FDocument& Content, const FDocument& Tile)
	{
		FDocument Out = FDocument::array();
		const std::string Model = Said(Tile, "model");
		if (!Env.HasModel(Model))
		{
			return Out;
		}
		const FRecordset Records = Env[Model];
		for (const FDocument& Line : MemberAt(Tile, "follows"))
		{
			const std::string Field = Said(Line, "field");
			if (IsOfFilter(Records, FilterOf(Content, Line), Field) && Studio::CanBeAsked(Records, FDomain{{.Field = Field, .OperatorCode = ST_NE, .Value = FValue()}}))
			{
				Out.push_back(Line);
			}
		}
		return Out;
	}

	// ---- comparing with what stood there before ----

	// What a tile shows, without how it looks.
	FDocument ShownBy(FDocument Tile)
	{
		for (const std::string_view Key : OnlyLooks)
		{
			Tile.erase(Key);
		}
		return Tile;
	}

	// What a line of a tile's "follows" means, whatever the ids are.
	FDocument MeantBy(const FDocument& Content, const FDocument& Tile, const FDocument& Line)
	{
		const FDocument& Filter = FilterOf(Content, Line);
		return FDocument::array({MemberAt(Tile, "model"), MemberAt(Filter, "kind"), MemberAt(Filter, "model"), MemberAt(Line, "field")});
	}

	// The group a dashboard names, with the app it is looked for in.
	FDocument GroupNamed(const FDocument& Content)
	{
		return FDocument::array({MemberAt(Content, "place"), MemberAt(Content, "under")});
	}

	// Whether whoever `Env` works for can put a dashboard where this one says it stands in its app. One in the app itself can be.
	bool IsUnderFor(const FEnv& Env, const FDocument& Content)
	{
		const std::optional<Studio::FMenuPlace> Under = Studio::MenuPlaceIn(Content, "under");
		const FDocument& Place = MemberAt(Content, "place");
		// access: which menus there are, for the server alone; the app and the group have to be there for them (IsAppFor, IsGroupFor)
		return !Under || (Studio::IsAppFor(Env, Place) && Studio::IsGroupFor(Env, Studio::GroupIn(Studio::RecordCalled(Env.Sudo(), "ir.ui.menu", Place), *Under)));
	}

	// All that dashboards name which may be gone or never was: roles, places in the menu, what tiles show, and what they follow by.
	struct FNamed
	{
		std::set<std::string> Roles{};
		std::set<FDocument> Places{}, Groups{}, Shown{}, Followed{};

		void Take(const FDocument& Content)
		{
			Places.insert(MemberAt(Content, "place"));
			Groups.insert(GroupNamed(Content));
			Roles.merge(RolesIn(Content));
			for (const FDocument& Tile : MemberAt(Content, "items"))
			{
				Roles.merge(RolesIn(Tile));
				Shown.insert(ShownBy(Tile));
				for (const FDocument& Line : MemberAt(Tile, "follows"))
				{
					Followed.insert(MeantBy(Content, Tile, Line));
				}
			}
		}

	private:
		static std::set<std::string> RolesIn(const FDocument& Kept)
		{
			const std::vector<std::string> List = Studio::RolesOf(Kept);
			return std::set<std::string>(List.begin(), List.end());
		}
	};

	// Refuses a tile that shows nothing or follows by nothing that is there for whoever `Env` works for. `Known`: what stood there before.
	void RequireTile(const FEnv& Env, const FDocument& Content, size_t Nth, const std::function<const FNamed&()>& Known)
	{
		const FDocument& Tiles = MemberAt(Content, "items");
		const FDocument& Tile = Tiles[Nth];
		if (!CanBeShown(Env, Tile) && !Known().Shown.contains(ShownBy(Tile)))
		{
			throw FError(FLocText::Format(LOCTEXT("TileShowsNothing", "{0}: what it is to show is not there."), Studio::NameOfTile(Nth)));
		}
		const FDocument There = FollowedBy(Env, Content, Tile);
		for (const FDocument& Line : MemberAt(Tile, "follows"))
		{
			if (std::ranges::find(There, Line) == There.end() && !Known().Followed.contains(MeantBy(Content, Tile, Line)))
			{
				throw FError(FLocText::Format(LOCTEXT("FollowsByNothing", "{0}: a field it is to follow by is not there."), Studio::NameOfTile(Nth)));
			}
		}
	}

	// ---- what a reader is told ----

	// A tile without what is nobody's business, and with those lines of "follows" alone that are there for the reader. Where no time is
	// left that has one before it, nothing is said of a comparison either: it would tell that a line was left out.
	FDocument TileFor(const FEnv& Env, const FDocument& Content, const FDocument& Tile)
	{
		FDocument Out = Tile;
		for (const std::string_view Key : {"id", "roles", "follows", "from"})
		{
			Out.erase(Key);
		}
		if (const FDocument Follows = FollowedBy(Env, Content, Tile); !Follows.empty())
		{
			Out["follows"] = Follows;
		}
		if (!HasTimeBefore(Content, Out))
		{
			Out.erase("against");
			if (TextIn(MemberAt(Out, "goal")).empty())
			{
				Out.erase("less"); // it was said of the comparison
			}
		}
		return Out;
	}

	// The filters that one of these tiles follows, as TileFor gave them: a reader is not told of one that is about nothing of theirs.
	FDocument FiltersFor(const FDocument& Content, const FDocument& Items)
	{
		std::set<FDocument> Followed;
		for (const FDocument& Tile : Items)
		{
			for (const FDocument& Line : MemberAt(Tile, "follows"))
			{
				Followed.insert(MemberAt(Line, "filter"));
			}
		}
		FDocument Out = FDocument::array();
		for (const FDocument& Filter : MemberAt(Content, "filters"))
		{
			if (Followed.contains(MemberAt(Filter, "id")))
			{
				Out.push_back(Filter);
			}
		}
		return Out;
	}
} // namespace

std::string Studio::NameOfTile(size_t Nth)
{
	return FLocText::Format(LOCTEXT("Tile", "Tile {0}"), Nth + 1);
}

FDocument Studio::DashboardIn(std::string_view Content)
{
	FDocument Read = Parsed(Content);
	FDashboardCheck().CheckDashboard(Read);
	if (Read.dump().size() > LongestDashboard) // as it is written here: the database writes it with more spaces than it came with
	{
		throw FError(LOCTEXT("DashboardFull", "This dashboard holds too much. Take something off it first."));
	}
	return Read;
}

bool Studio::IsOrdered(const FDocument& Content)
{
	return Content.contains("after") || MemberAt(Content, "first") == true;
}

FRecordset Studio::GroupIn(const FRecordset& App, const FMenuPlace& Under)
{
	FRecordset Found = App.Browse({});
	if (Under.Entry.empty())
	{
		Found = RecordCalled(App.Env(), "ir.ui.menu", Under.Menu);
		Found = EntriesAt(Found).IsEmpty() ? Found : App.Browse({});
	}
	else
	{
		Found = Base::Search(App.Env()["studio.entry"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Under.Entry}, {.Field = "app_id.root_id", .OperatorCode = ST_IN, .Value = FValue::Ids(App)}}.Limit(1)).Related("menu_id");
	}
	const bool bInApp = !(Found.Related("parent_id") & App).IsEmpty();
	return bInApp && TextIn(Found, "action").empty() ? Found : App.Browse({});
}

bool Studio::IsGroupFor(const FEnv& Env, const FRecordset& Group)
{
	if (Group.IsEmpty() || !Group.Get("active").AsBool() || !IsMenuFor(Env, Group))
	{
		return false;
	}
	const FRecordset Inside = Base::Search(Group, FDomain{{.Field = "parent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Group.Id())}}.WithArchived());
	return !SentAmong(Env, Group).IsEmpty() || (Inside - DashboardsAt(Inside).Related("menu_id")).IsEmpty();
}

void Studio::RequireOnDashboard(const FEnv& Env, const FDocument& Content, const std::function<std::vector<FDocument>()>& Before)
{
	std::optional<FNamed> Had; // read at the first thing that is not there
	const auto Known = [&]() -> const FNamed&
	{
		if (!Had)
		{
			Had.emplace();
			for (const FDocument& One : Before())
			{
				Had->Take(One);
			}
		}
		return *Had;
	};
	FNamed Now;
	Now.Take(Content);
	for (const std::string& Role : Now.Roles)
	{
		try
		{
			RequireRoles(Env, {Role});
		}
		catch (const FError&)
		{
			if (!Known().Roles.contains(Role))
			{
				throw;
			}
		}
	}
	if (const FDocument& Place = MemberAt(Content, "place"); Place != "" && !IsAppFor(Env, Place) && !Known().Places.contains(Place))
	{
		throw FError(LOCTEXT("NoPlace", "The app this dashboard is to stand in is not there."));
	}
	if (!IsUnderFor(Env, Content) && !Known().Groups.contains(GroupNamed(Content)))
	{
		throw FError(LOCTEXT("NoGroup", "The part of the menu this dashboard is to stand in is not there."));
	}
	for (size_t Nth = 0; Nth < MemberAt(Content, "items").size(); ++Nth)
	{
		RequireTile(Env, Content, Nth, Known);
	}
}

std::vector<std::string> Studio::TilesLost(const FEnv& Env, const FDocument& Content)
{
	const FDocument& Tiles = MemberAt(Content, "items");
	const std::set<std::string> Gone = TilesGone(Tiles, [&](const FDocument& Tile)
	{ return CanBeShown(Env, Tile); });
	std::vector<std::string> Out;
	for (const FDocument& Tile : Tiles) // in their order
	{
		if (Gone.contains(Said(Tile, "id")))
		{
			Out.push_back(Said(Tile, "id"));
		}
	}
	return Out;
}

std::vector<std::string> Studio::RolesOf(const FDocument& Kept)
{
	const FDocument& Roles = MemberAt(Kept, "roles");
	return Roles.is_array() ? Roles.get<std::vector<std::string>>() : std::vector<std::string>();
}

bool Studio::IsForReader(const FEnv& Env, const FDocument& Kept)
{
	const std::vector<std::string> Roles = RolesOf(Kept);
	// not HasGroup, which asks for the role in every company worked in, and the menus in any
	return Roles.empty() || Base::IsRoleHeldAnywhere(Env["res.groups"].Browse(RolesThere(Env.Sudo(), Roles))); // access: which roles there are, for the server alone
}

// review: what is left out of a tile and of the filters: nothing a reader could not ask for may be named to them
FDocument Studio::DashboardFor(const FEnv& Env, const FDocument& Content)
{
	const FDocument& All = MemberAt(Content, "items");
	FDocument Items = FDocument::array();
	std::vector<FGridPlace> Places;
	std::map<std::vector<std::string>, bool> Asked; // for whom tiles are, each list of roles asked about once
	const std::set<std::string> Gone = TilesGone(All, [&](const FDocument& Tile)
	{
		const auto [Answer, bNew] = Asked.try_emplace(RolesOf(Tile), false);
		if (bNew) // untested (always so): it only spares asking again what was answered
		{
			Answer->second = IsForReader(Env, Tile);
		}
		return Answer->second && CanBeShown(Env, Tile);
	});
	std::set<std::string> Used; // what the sums they get are made of: only these need their ids
	for (const FDocument& Tile : All)
	{
		if (!Gone.contains(Said(Tile, "id")))
		{
			std::ranges::copy(PartsOf(Tile), std::inserter(Used, Used.end()));
		}
	}
	for (const FDocument& Tile : All)
	{
		if (const std::string Id = Said(Tile, "id"); !Gone.contains(Id))
		{
			const auto At = [&](std::string_view Key)
			{ return MemberAt(Tile, Key).get<int64_t>(); };
			Places.push_back({{{At("col"), At("row")}}, {{At("span"), At("rows")}}});
			Items.push_back(TileFor(Env, Content, Tile));
			if (Used.contains(Id))
			{
				Items.back()["id"] = Id;
			}
		}
	}
	if (Items.size() < All.size()) // else it is as somebody arranged it, with the room they left
	{
		CloseUp(Places);
	}
	for (size_t Nth = 0; Nth < Items.size(); ++Nth)
	{
		Items[Nth]["col"] = Places[Nth].From[0];
		Items[Nth]["row"] = Places[Nth].From[1];
	}
	FDocument Out{{"name", MemberAt(Content, "name")}, {"items", Items}};
	if (const FDocument Filters = FiltersFor(Content, Items); !Filters.empty())
	{
		Out["filters"] = Filters;
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE

// Totals over groups of records (read_group): what to group by and what to add up, from an app's words to what storage is asked.
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Whether records are grouped by the links of this field: a list of them, kept in a table.
		bool GroupsByLinks(const FField& Field) noexcept
		{
			return Field.Type == ST_F_MANY2MANY && !Field.Computed();
		}

		// Grouping by a list of links: by each record linked to. Those the user is not shown count
		// as no link, so that a group never tells of one.
		FStoreGroup ByLinks(FEnv* Env, const FModelClass* Model, const FField& Field, const std::vector<FStoreTerm>& Terms)
		{
			RequireShown(Env, Model, Field);
			FStoreGroup Group;
			const FForReader Reader = ForReader(Env);
			const FField& Kept = KeptField(Model, Field, Group.Through, Reader);
			Group.Ftype = ST_F_MANY2ONE;
			Group.RelationTable = FRelSpec{.Table = Kept.RelationTableName, .HolderColumn = Kept.RelationColumn1, .LinkedColumn = Kept.RelationColumn2};
			if (RulesMayHideRecords(Env, Field.LinkedModel)) // untested (always so): of a model without rules, and without archived records, everything is shown: asked for nothing
			{
				std::vector<st_id> Linked;
				for (const std::vector<FVal>& One : RequirePointed(Env).Store().Group(Model->Table, Terms, {Group}, {}, CountedPage(Env))) // access: Terms hold the record rules
				{
					if (!One.at(0).IsNull())
					{
						Linked.push_back(One.at(0).IntValue);
					}
				}
				Group.Only = ShownOf(Env, Field.LinkedModel, std::move(Linked));
			}
			return Group;
		}

		// The field a read_group names, for `Spec` ("amount:sum"): one the user is shown and the database has, with the model
		// or on the record it delegates to (the links there go to `Through`): of one they may not read it counts as empty (490).
		const FField& FieldToGroupOrTotal(FEnv* Env, const FModelClass* Model, std::string_view Name, const std::string& Spec, FStorePath& Through)
		{
			const int Index = RequirePointed(Model).Find(FindPermanentName(Name));
			if (Index < 0)
			{
				throw FError(NoSuchField(Model, Name));
			}
			const FField& Field = RequirePointed(Model).Fields.at(static_cast<size_t>(Index));
			RequireShown(Env, Model, Field);
			const FForReader Reader = ForReader(Env);
			const FField& Kept = KeptField(Model, Field, Through, Reader);
			if (!Kept.Stored())
			{
				throw FError("'" + Spec + "': totals and groups work on fields stored with the record itself");
			}
			return Kept;
		}

		// What a read_group groups by: "state", "date:month", "tag_ids".
		FStoreGroup GroupBySpec(FEnv* Env, const FModelClass* Model, const std::string& Spec, const std::vector<FStoreTerm>& Terms)
		{
			FStoreGroup Group;
			const size_t Colon = Spec.find(':');
			if (const int Links = RequirePointed(Model).Find(FindPermanentName(Spec)); Links >= 0 && GroupsByLinks(RequirePointed(Model).Fields.at(static_cast<size_t>(Links))))
			{
				Group = ByLinks(Env, Model, RequirePointed(Model).Fields.at(static_cast<size_t>(Links)), Terms);
				return Group;
			}
			const FField& Field = FieldToGroupOrTotal(Env, Model, std::string_view(Spec).substr(0, Colon), Spec, Group.Through);
			Group.Column = Field.Column;
			Group.Ftype = Field.Type;
			if (Group.Through.empty())
			{ // a link to a record on its way out is no link: its group would tell that the record is still there
				Group.NoneWhere = LinksToOneOnItsWayOut(Env, Field);
			}
			if (Colon != std::string::npos)
			{
				Group.Granularity = Spec.substr(Colon + 1);
				static constexpr auto Known = FixedSet<std::string_view>({"day", "week", "month", "quarter", "year"});
				const bool bHour = Field.Type == ST_F_DATETIME && Group.Granularity == "hour";
				if ((Field.Type != ST_F_DATE && Field.Type != ST_F_DATETIME) || (!Known.contains(Group.Granularity) && !bHour))
				{
					throw FError("'" + Spec + "': a date can be grouped by day, week, month, quarter or year, a moment by hour as well; other fields take nothing after their name");
				}
				Group.Zone = Field.Type == ST_F_DATETIME ? ZoneOf(Env) : std::string();
			}
			return Group;
		}

		// What a read_group adds up: "__count", "amount:sum".
		FStoreAggregate TotalBySpec(FEnv* Env, const FModelClass* Model, const std::string& Spec)
		{
			FStoreAggregate Total;
			if (Spec == "__count")
			{
				return Total;
			}
			const size_t Colon = Spec.find(':');
			static constexpr auto Known = FixedMap<std::string_view, EAggregate>({{"sum", EAggregate::Sum}, {"avg", EAggregate::Average}, {"min", EAggregate::Least}, {"max", EAggregate::Most}, {"count", EAggregate::Filled}, {"count_distinct", EAggregate::Different}});
			const auto Which = Known.find(Colon == std::string::npos ? std::string() : Spec.substr(Colon + 1));
			if (Which == Known.end())
			{
				throw FError("'" + Spec + "': a total is written field:sum, field:avg, field:min, field:max, field:count or field:count_distinct, or __count");
			}
			Total.TotalKind = Which->second;
			const FField& Field = FieldToGroupOrTotal(Env, Model, std::string_view(Spec).substr(0, Colon), Spec, Total.Through);
			const bool bNumber = Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT || Field.Type == ST_F_MONETARY;
			if ((Total.TotalKind == EAggregate::Sum || Total.TotalKind == EAggregate::Average) && !bNumber)
			{
				throw FError("'" + Spec + "': only numbers can be added up or averaged");
			}
			// The database has no least or greatest of a yes or no, a document or a list of values: asked, it answers with a
			// fault of the server, and memory would answer (508).
			// review: the owner is asked whether the least and greatest of a yes/no field are to be answered as "all" and "any"
			const bool bNoOrder = Field.Type == ST_F_BOOL || Field.Type == ST_F_BINARY || Field.Type == ST_F_JSON;
			if ((Total.TotalKind == EAggregate::Least || Total.TotalKind == EAggregate::Most) && bNoOrder)
			{
				throw FError("'" + Spec + "': the least and the greatest are of numbers, dates and texts");
			}
			Total.Column = Field.Column;
			Total.Ftype = Field.Type;
			return Total;
		}

		// One value of a group as apps get it; `bLink`: it is the number of a record they are grouped by.
		st_value GroupCell(FEnv* Env, const FVal& Value, bool bLink)
		{
			st_value Cell = WithTextKept(Env, Value.View());
			if (Cell.type == ST_INT && bLink)
			{
				Cell.type = ST_REF;
			}
			return Cell;
		}

		// The slice of the groups a read_group asks for, and their order: by what they are grouped by, or by a total.
		FStorePage GroupPage(const st_domain& Domain, TListView<const st_name> Keys, TListView<const st_name> Totals)
		{
			FStorePage Page;
			Page.Limit = Domain.limit;
			Page.Offset = Domain.offset;
			for (const st_order& Order : Detail::ListOf(Domain.order, Domain.norder))
			{
				const st_name Wanted = Order.field;
				const auto PlaceIn = [Wanted](TListView<const st_name> Names) // behind the last where it is not among them
				{ return NumberAs<size_t>(std::ranges::find(Names, Wanted) - Names.begin()); };
				const size_t Total = PlaceIn(Totals);
				const size_t Key = PlaceIn(Keys);
				if (Total == Totals.size() && Key == Keys.size())
				{
					throw FError("groups are ordered by what they are grouped by or by a total that is asked for, not by '" + NameToText(Wanted) + "'");
				}
				Page.ByResult.emplace_back(NumberAs<uint32_t>(Key == Keys.size() ? Keys.size() + Total : Key), Order.desc != 0);
			}
			return Page;
		}

		// A record stands once for each record a list links it to, and with several lists once for each of every other list's:
		// the same list again and again made a hundred million groups of one record's hundred links (483).
		// review: two lists still multiply the links of one record, and the statement's time is what bounds that
		void RequireFewLinkLists(const std::vector<FStoreGroup>& By, const std::vector<size_t>& Asked)
		{
			std::vector<const FRelSpec*> Lists;
			for (const size_t Place : Asked)
			{
				const FStoreGroup& One = By.at(Place);
				if (One.RelationTable.Table.empty())
				{
					continue;
				}
				if (std::ranges::any_of(Lists, [&](const FRelSpec* Other) noexcept
				{ return Other->Table == One.RelationTable.Table && Other->HolderColumn == One.RelationTable.HolderColumn; }))
				{
					throw FError("records are grouped by the same list of links twice: name it once");
				}
				Lists.push_back(&One.RelationTable);
			}
			if (Lists.size() > 2)
			{
				throw FError("records are grouped by at most two lists of links: they would count once for each pair, triple and so on of what they link to");
			}
		}

		// The names of a read_group, each once: storage is asked for a thing once however often it is named, or one long text
		// would be read and held as many times.
		struct FNamedOnce
		{
			std::vector<st_name> Names{};
			std::vector<size_t> Places{}; // of each name asked for, among them

			explicit FNamedOnce(TListView<const st_name> Asked)
			{
				for (const st_name Name : Asked)
				{
					Places.push_back(NumberAs<size_t>(std::ranges::find(Names, Name) - Names.begin()));
					if (Places.back() == Names.size())
					{
						Names.push_back(Name);
					}
				}
			}
			// The sets of a read_group, of bits for each name asked for, as bits for each of these.
			[[nodiscard]] std::vector<uint64_t> Sets(const std::vector<uint64_t>& Asked) const
			{
				std::vector<uint64_t> Out;
				for (const uint64_t Bits : Asked)
				{
					uint64_t& Set = Out.emplace_back(uint64_t{0});
					for (size_t Index = 0; Index < std::min<size_t>(Places.size(), 64); ++Index) // untested (without "std::min"): a request names 32 at the most
					{
						Set |= (Bits >> Index & 1U) << Places.at(Index);
					}
				}
				return Out;
			}
		};

		// The lines storage found as cells for apps, `Columns` saying which of a line's values each cell of a row is.
		const st_value* CellsOf(FEnv* Env, const std::vector<std::vector<FVal>>& Found, const std::vector<bool>& Links, const std::vector<size_t>& Columns)
		{
			const TListView<st_value> Out = RequirePointed(Env).Arena.RoomFor<st_value>(Found.size() * Columns.size());
			auto Cell = Out.begin();
			std::vector<st_value> Line(Links.size());
			for (const std::vector<FVal>& Values : Found)
			{
				for (size_t Column = 0; Column < Line.size(); ++Column)
				{
					Line.at(Column) = GroupCell(Env, Values.at(Column), Links.at(Column));
				}
				for (const size_t Column : Columns)
				{
					*Cell++ = Line.at(Column);
				}
			}
			return Out.data();
		}

		int STRATA_CALL ApiReadGroup(st_env* RawEnv, st_rs ModelRs, const st_domain* Domain, const st_name* GroupBy, uint32_t GroupCount, const st_name* Aggregates,
		                             uint32_t AggregateCount, const st_value** Cells, uint32_t* RowCount)
		{
			return ReadGroupingSets(RawEnv, ModelRs, Domain, GroupBy, GroupCount, Aggregates, AggregateCount, {}, Cells, RowCount);
		}

	} // namespace

	int ReadGroupingSets(st_env* RawEnv, st_rs ModelRs, const st_domain* InDomain, const st_name* GroupBy, uint32_t GroupCount, const st_name* Aggregates, uint32_t AggregateCount,
	                     const std::vector<uint64_t>& Sets, const st_value** Cells, uint32_t* RowCount)
	{
		const FEntry Env = Enter(RawEnv);
		try
		{
			const st_domain& Domain = RequirePointed(InDomain);
			FModelClass* Model = CacheOf(ModelRs.cache)->ModelClass;
			Flush(Env); // before the conditions, as for a search
			const std::vector<FStoreTerm> Terms = SearchTerms(Env, Model, Domain);
			std::vector<FStoreGroup> By;
			std::vector<FStoreAggregate> Totals;
			const FNamedOnce Keys(Detail::ListOf(GroupBy, GroupCount));
			const FNamedOnce Added(Detail::ListOf(Aggregates, AggregateCount));
			By.reserve(Keys.Names.size());
			for (const st_name Key : Keys.Names)
			{
				By.push_back(GroupBySpec(Env, Model, NameToText(Key), Terms));
			}
			RequireFewLinkLists(By, Keys.Places);
			Totals.reserve(Added.Names.size());
			for (const st_name Total : Added.Names)
			{
				Totals.push_back(TotalBySpec(Env, Model, NameToText(Total)));
			}
			FStorePage Page = GroupPage(Domain, Keys.Names, Added.Names);
			Page.Sets = Keys.Sets(Sets);
			Page.Held = [&](size_t Bytes) // as what a search finds (546): the lines, and the cells they are copied to below, which are less than a third of them
			{ Env->CheckMemory(Bytes + (Bytes / 3)); };
			// access: SearchTerms added the record rules
			const std::vector<std::vector<FVal>> Found = Env->Store().Group(Model->Table, Terms, By, Totals, Page);
			std::vector<bool> Links(Sets.empty() ? 0 : 1); // with sets, the set's place first
			std::vector<size_t> Columns(Links.size());
			std::ranges::transform(Keys.Places, std::back_inserter(Columns), [&](size_t Place) noexcept
			{ return Links.size() + Place; });
			std::ranges::transform(Added.Places, std::back_inserter(Columns), [&](size_t Place) noexcept
			{ return Links.size() + By.size() + Place; });
			std::ranges::transform(By, std::back_inserter(Links), [](const FStoreGroup& One) noexcept
			{ return One.Ftype == ST_F_MANY2ONE; });
			Links.resize(Links.size() + Totals.size());
			RequirePointed(Cells) = CellsOf(Env, Found, Links, Columns);
			RequirePointed(RowCount) = NumberAs<uint32_t>(Found.size());
			return 1;
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return 0;
	}

	void FillGroupApi(st_host_api& Api) noexcept
	{
		Api.read_group = &ApiReadGroup;
	}

} // namespace Strata::Core

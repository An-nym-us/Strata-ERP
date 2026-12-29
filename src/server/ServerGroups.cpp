// Totals of records by group (read_group), and the groups of a board, which shows its empty columns as well.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "server/LongAnswer.h"
#include "server/ServerActions.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// The ids of the linked records that groups are of.
		std::vector<st_id> LinkedIds(const FJson& Groups)
		{
			std::vector<st_id> Ids;
			for (const FJson& Group : Groups)
			{
				if (Group[0].is_array())
				{
					Ids.push_back(Group[0][0].get<st_id>());
				}
			}
			return Ids;
		}

		// The records that are a board's columns, in their model's order: those that groups are of, and unless there are more
		// groups than were asked for (`bMore`) those the field's group_expand method names besides.
		FRecordset ColumnsOf(const FRequest& ClientRequest, FModelClass* Model, const FField& Field, const FDomain& Domain, const FJson& Groups, bool bMore)
		{
			std::vector<st_id> Wanted = LinkedIds(Groups);
			if (Field.GroupExpandId != 0U && !bMore)
			{
				const st_domain Raw = Domain.Raw();
				const st_value More = ClientRequest.All(Model).CallDynamic(Field.GroupExpand, {FValue(Detail::PointerValue(&Raw))}).Raw;
				const std::vector<st_id> Given = Core::IdsIn(More);
				Wanted.insert(Wanted.end(), Given.begin(), Given.end());
			}
			return Base::Search(ClientRequest.All(Field.LinkedModel), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Wanted)}});
		}

		// Whether records of a model say that their column starts closed (Odoo's `fold`), as far as the person asking sees it.
		bool HasFold(const FModelClass* Model)
		{
			const Core::FField* const Fold = RequirePointed(Model).FieldNamed(FindPermanentName("fold"));
			return (Fold != nullptr) && Fold->Type == ST_F_BOOL && IsVisibleToUser(Model, *Fold);
		}

		// The groups whose key is as `Holds` says, in the order they have.
		template <class F>
		void AddWhere(FJson& Ordered, const FJson& Groups, const F& Holds)
		{
			for (const FJson& Group : Groups)
			{
				if (Holds(Group[0]))
				{
					Ordered.push_back(Group);
				}
			}
		}

		// A column without records: its key, the count of none, and no other totals.
		FJson EmptyGroup(FRequest& ClientRequest, FModelClass* Columns, st_id Id, size_t Totals)
		{
			FJson Empty = FJson::array({FJson::array({Id, ClientRequest.DisplayName(Columns, Id)}), 0});
			Empty.insert(Empty.end(), Totals - 1, FJson(nullptr));
			return Empty;
		}

		// Groups as a board's columns: the empty ones the field's group_expand method names join, all in
		// its order, after the one of records without a value. "folded" says which start closed (Odoo's `fold`).
		void AddEmptyGroups(FRequest& ClientRequest, FModelClass* Model, const std::string& Key, const FDomain& Domain, size_t Totals, bool bMore, FJson& Groups, FJson& Out)
		{
			const FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Key));
			Out["folded"] = FJson::array();
			if ((Field == nullptr) || Field->Type != ST_F_MANY2ONE)
			{
				return; // a choice's columns are known to the client; a date's are those that have records
			}
			const FRecordset Columns = ColumnsOf(ClientRequest, Model, *Field, Domain, Groups, bMore);
			FJson Ordered = FJson::array();
			AddWhere(Ordered, Groups, [](const FJson& At)
			{ return !At.is_array(); });
			const bool bFolds = HasFold(Field->LinkedModel);
			std::unordered_map<st_id, const FJson*> Waiting; // the group of each linked record, until its column is reached
			for (const FJson& Group : Groups)
			{
				if (Group[0].is_array())
				{
					Waiting.emplace(Group[0][0].get<st_id>(), &Group);
				}
			}
			for (uint32_t Index = 0; Index < Columns.Num(); ++Index)
			{
				const st_id Id = Columns.Id(Index);
				const auto Found = Waiting.find(Id);
				if (Found == Waiting.end())
				{
					Ordered.push_back(EmptyGroup(ClientRequest, Field->LinkedModel, Id, Totals));
					CountAnswer(Ordered.back()); // the others were counted when they were made
				}
				else
				{
					Ordered.push_back(*Found->second);
				}
				Waiting.erase(Id);
				if (bFolds && Columns[Index].Get("fold").AsBool())
				{
					Out["folded"].push_back(Id);
				}
			}
			AddWhere(Ordered, Groups, [&](const FJson& At)
			{ return At.is_array() && Waiting.contains(At[0].get<st_id>()); }); // records in a column the method did not name are not hidden
			Groups = std::move(Ordered);
		}

		// The most a read_group groups by and adds up. PostgreSQL reads each grouping against all before it, without a look at its
		// clock: a million of them kept it busy for half an hour (483). Groupings are bits of a number of 64 as well (SetsWanted).
		constexpr size_t MostGroupings = 32, MostTotals = 64;

		// The texts under "groupby" or "aggregates" of a request, `Most` of them at the most; none when it has no such key.
		std::vector<std::string> SpecTexts(const FJson& In, const char* Key, size_t Most)
		{
			std::vector<std::string> Texts;
			if (!In.contains(Key))
			{
				return Texts;
			}
			if (!In[Key].is_array())
			{
				RefuseRequest(400, std::string("\"") + Key + R"(" is a list of texts, like ["partner_id", "date_order:month"] or ["amount_total:sum", "__count"])");
			}
			if (In[Key].size() > Most)
			{
				RefuseRequest(400, std::string("\"") + Key + "\" is a list of at most " + std::to_string(Most) + " texts");
			}
			for (const FJson& Item : In[Key])
			{
				if (!Item.is_string())
				{
					RefuseRequest(400, std::string("\"") + Key + "\" is a list of texts");
				}
				Texts.push_back(Item.get<std::string>());
			}
			return Texts;
		}

		// Which records a read_group looks at, and which of the groups it gives, in which order: `Extra` more than "limit" says,
		// to know whether there are any.
		FDomain& GroupsWanted(FRequest& ClientRequest, const FModelClass* Model, const FJson& In, const std::vector<std::string>& KeyTexts, const std::vector<std::string>& TotalTexts, uint32_t Extra)
		{
			const auto Limit = NumberAs<uint32_t>(NumberUnder(In, "limit", 1000000000, "\"limit\" is a whole number; 0 means no limit").value_or(0));
			FDomain& Domain = DomainUnder(ClientRequest, Model, In, (Limit != 0U) ? Limit + Extra : 0);
			if (const std::optional<int64_t> Offset = NumberUnder(In, "offset", 4000000000, "\"offset\" is a whole number: how many groups to skip"))
			{
				Domain.Offset(NumberAs<uint32_t>(*Offset));
			}
			if (In.contains("order"))
			{ // "amount:sum desc": the groups with the most first
				const std::string& Order = OrderText(In, "amount_total:sum desc");
				const std::string By = Order.substr(0, Order.find_first_of(" ,"));
				if (std::ranges::find(KeyTexts, By) == KeyTexts.end() && std::ranges::find(TotalTexts, By) == TotalTexts.end())
				{
					RefuseRequest(400, R"("order" names one of the "groupby" or "aggregates" asked for, not ')" + NameForMessage(By) + "'");
				}
				Domain.OrderBy(Order, &MakeRequestName);
			}
			return Domain;
		}

		// Gives the groups as the client gets them, one after another, until `Take` wants no more: a list for each, its keys
		// first and its totals after them. How many it took.
		uint32_t WriteGroups(FRequest& ClientRequest, const FModelClass* Model, const std::vector<std::string>& KeyTexts, TListView<const st_value> Cells, uint32_t Rows, size_t Width,
		                     const FTakeOne& Take)
		{
			// Room for the answer too, which holds every cell as JSON, and once more as text: a rough guess that is seldom too much.
			constexpr size_t BytesOfCell = 4 * sizeof(FJson);
			ClientRequest.Env()->CheckMemory(NumberAs<size_t>(Rows) * Width * BytesOfCell); // untested: to the byte; that it is asked at all is seen by the store's part
			std::vector<FModelClass*> Linked(KeyTexts.size(), nullptr);                     // the model each key leads to, if it is a link
			for (size_t Column = 0; Column < KeyTexts.size(); ++Column)
			{
				const std::string& Key = KeyTexts.at(Column);
				const Core::FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Key.substr(0, Key.find(':'))));
				FModelClass* const Others = (Field != nullptr) ? Field->LinkedModel : nullptr;
				Linked.at(Column) = Others;
				std::vector<st_id> Ids;
				for (uint32_t Row = 0; (Others != nullptr) && Row < Rows; ++Row)
				{
					if (const st_value& Cell = Cells.at((Row * Width) + Column); Cell.type == ST_REF)
					{
						Ids.push_back(Detail::WholeIn(Cell));
					}
				}
				if (!Ids.empty())
				{
					ClientRequest.KnowNames(Others, Ids); // speed: one question for all the names, not one for each group
				}
			}
			for (uint32_t Row = 0; Row < Rows; ++Row)
			{
				FJson Line = FJson::array();
				CountAnswer(Line);
				for (size_t Column = 0; Column < Width; ++Column)
				{
					const st_value& Cell = Cells.at((Row * Width) + Column);
					// untested (without "Column < KeyTexts.size()"; < as <=): no total is a link
					if (Cell.type == ST_REF && Column < KeyTexts.size())
					{ // a link: the record's id and its name, as a list shows it
						FModelClass* const Others = Linked.at(Column);
						const st_id Record = Detail::WholeIn(Cell);
						Line.push_back(FJson::array({Record, (Others != nullptr) ? ClientRequest.DisplayName(Others, Record) : std::string()}));
					}
					else
					{
						Line.push_back(ValueToJson(Cell));
					}
					CountAnswer(Line.back()); // each before the next is made: every one may be a long text
				}
				if (!Take(std::move(Line)))
				{
					return Row + 1;
				}
			}
			return Rows;
		}

		// The same, all of them held at once.
		FJson GroupLines(FRequest& ClientRequest, const FModelClass* Model, const std::vector<std::string>& KeyTexts, TListView<const st_value> Cells, uint32_t Rows, size_t Width)
		{
			FJson Groups = FJson::array();
			WriteGroups(ClientRequest, Model, KeyTexts, Cells, Rows, Width, [&](FJson Line)
			{
				Groups.push_back(std::move(Line));
				return true;
			});
			return Groups;
		}

		// The sets of "grouping_sets", each as bits of the groupings of "groupby" it names (the first the lowest).
		std::vector<uint64_t> SetsWanted(const FJson& In, const std::vector<std::string>& KeyTexts)
		{
			const char* Shape = "\"grouping_sets\" is a list of 1 to 64 lists, each of what \"groupby\" names, like [[], [\"state\"], [\"state\", \"user_id\"]], "
								"with neither \"order\", \"offset\" nor \"expand\"";
			// Whatever is not a list is refused below, as a set that is not one.
			if (In["grouping_sets"].empty() || In["grouping_sets"].size() > 64 || In.contains("order") || In.contains("offset") || In.contains("expand"))
			{
				RefuseRequest(400, Shape);
			}
			std::vector<uint64_t> Sets;
			for (const FJson& Set : In["grouping_sets"])
			{
				uint64_t Bits = 0;
				for (const FJson& Item : Set.is_array() ? Set : FJson::array({nullptr}))
				{
					const auto Found = Item.is_string() ? std::ranges::find(KeyTexts, Item.get<std::string>()) : KeyTexts.end();
					if (Found == KeyTexts.end())
					{
						RefuseRequest(400, Shape);
					}
					Bits |= uint64_t{1} << NumberAs<uint32_t>(Found - KeyTexts.begin());
				}
				Sets.push_back(Bits);
			}
			return Sets;
		}

		// Odoo's formatted_read_grouping_sets: the groups of every set, read in one pass. {"sets": [the lines of each set:
		// its own groupings, then the totals], "more": whether "limit" cut them}.
		FJson GroupingSets(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const std::vector<std::string>& KeyTexts, const std::vector<st_name>& Keys,
		                   const std::vector<st_name>& Totals)
		{
			const std::vector<uint64_t> Sets = SetsWanted(In, KeyTexts);
			const auto Limit = NumberAs<uint32_t>(NumberUnder(In, "limit", 1000000, "\"limit\" is a whole number of lines in all; 0 means no limit").value_or(0));
			const st_domain Raw = DomainUnder(ClientRequest, Model, In, (Limit != 0U) ? Limit + 1 : 0).Raw();
			const st_value* Cells = nullptr;
			uint32_t Rows = 0;
			if (Core::ReadGroupingSets(ClientRequest.Env()->Raw(), ClientRequest.All(Model).Raw(), &Raw, Keys.data(), NumberAs<uint32_t>(Keys.size()), Totals.data(),
			                           NumberAs<uint32_t>(Totals.size()), Sets, &Cells, &Rows) == 0)
			{
				ClientRequest.ThrowPendingError();
			}
			std::vector<std::string> Columns{""}; // the set's place stands first, and leads to no model
			Columns.insert(Columns.end(), KeyTexts.begin(), KeyTexts.end());
			const bool bMore = (Limit != 0U) && Rows > Limit;
			FJson Lines = GroupLines(ClientRequest, Model, Columns, Detail::ListOf(Cells, Rows * (Columns.size() + Totals.size())), bMore ? Limit : Rows, Columns.size() + Totals.size());
			FJson Out = {{"sets", FJson::array()}, {"more", bMore}};
			for (size_t Place = 0; Place < Sets.size(); ++Place)
			{
				Out["sets"].push_back(FJson::array());
			}
			for (FJson& Line : Lines)
			{
				const uint64_t Bits = Sets.at(Line[0].get<size_t>());
				FJson Own = FJson::array();
				for (size_t Column = 1; Column < Line.size(); ++Column)
				{
					if (Column > KeyTexts.size() || ((Bits >> (Column - 1) & 1U) != 0U))
					{
						Own.push_back(std::move(Line[Column]));
					}
				}
				Out["sets"][Line[0].get<size_t>()].push_back(std::move(Own));
			}
			return Out;
		}

		// Whether a read_group is of a board's columns: "expand" is said, true or false.
		bool AsksForColumns(const FJson& In, size_t Groupings)
		{
			if (In.contains("expand") && (!In["expand"].is_boolean() || Groupings != 1 || In.contains("offset")))
			{
				RefuseRequest(400, R"("expand" is true or false, for one "groupby" and no "offset")");
			}
			return In.contains("expand");
		}

	} // namespace

	FJson DoReadGroup(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"domain", "groupby", "aggregates", "limit", "offset", "expand", "order", "grouping_sets"}, "read_group");
		const std::vector<std::string> KeyTexts = SpecTexts(In, "groupby", MostGroupings);
		std::vector<std::string> TotalTexts = SpecTexts(In, "aggregates", MostTotals);
		if (TotalTexts.empty())
		{
			TotalTexts.emplace_back("__count");
		}
		std::vector<st_name> Keys;
		std::vector<st_name> Totals;
		Keys.reserve(KeyTexts.size());
		for (const std::string& Text : KeyTexts)
		{
			Keys.push_back(MakeRequestName(Text));
		}
		Totals.reserve(TotalTexts.size());
		for (const std::string& Text : TotalTexts)
		{
			Totals.push_back(MakeRequestName(Text));
		}
		FJson Out = FJson::object();
		if (In.contains("grouping_sets"))
		{
			Out = GroupingSets(ClientRequest, Model, In, KeyTexts, Keys, Totals);
			return Out;
		}
		const bool bColumns = AsksForColumns(In, Keys.size());
		FDomain& Domain = GroupsWanted(ClientRequest, Model, In, KeyTexts, TotalTexts, bColumns ? 1 : 0);
		const st_domain Raw = Domain.Raw();
		const st_value* Cells = nullptr;
		uint32_t Rows = 0;
		if (GApi->read_group(ClientRequest.Env()->Raw(), ClientRequest.All(Model).Raw(), &Raw, Keys.data(), NumberAs<uint32_t>(Keys.size()), Totals.data(), NumberAs<uint32_t>(Totals.size()), &Cells, &Rows) == 0)
		{
			ClientRequest.ThrowPendingError();
		}
		const size_t Width = Keys.size() + Totals.size();
		const TListView<const st_value> All = Detail::ListOf(Cells, Rows * Width);
		// The columns of a board are put in order below, and so are held: they are as many as people can look at, or as "limit" says.
		const uint32_t Asked = (Raw.limit != 0U) ? Raw.limit - 1 : Rows;
		const bool bMore = bColumns && Rows > Asked;
		FJson Groups = bColumns ? GroupLines(ClientRequest, Model, KeyTexts, All, bMore ? Asked : Rows, Width)
		                        : ListInPieces(&ClientRequest, Rows, RecordsPerPiece, [&](size_t At, size_t Many, const FTakeOne& Take)
		{ return At + WriteGroups(ClientRequest, Model, KeyTexts, All.subspan(At * Width), NumberAs<uint32_t>(Many), Width, Take); });
		if (bColumns && In["expand"].get<bool>())
		{
			AddEmptyGroups(ClientRequest, Model, KeyTexts.at(0), Domain.Limit(0), Totals.size(), bMore, Groups, Out);
		}
		if (bMore)
		{
			Out["more"] = true;
		}
		Out["groups"] = std::move(Groups);
		return Out;
	}

} // namespace Strata::Server

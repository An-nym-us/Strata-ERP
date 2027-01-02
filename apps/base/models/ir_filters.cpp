// Who receives a saved search (ir_filters.h): what a person is given of the filters shared with them, and whom one may be
// shared with. Both ask the same of the person: their right to the model, and every field it searches, groups or sorts by.
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "basics/Values.h"
#include "json.hpp"

#include "access/Access.h"
#include "basics/OutsideJson.h"
#include "basics/WorkMeasure.h"
#include "records/Environment.h"
#include <base/models/ir_filters.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Strata
{

	namespace
	{
		// How deep "any" may lead from model to model in a filter that is given to somebody.
		constexpr int DeepestLinks = 8;

		// The most searches a person receives of a model, after those they may not use are left out.
		constexpr size_t MostReceived = 500;
		// The most of their own that are of no use any more.
		constexpr size_t MostBroken = 100;

		// Where a path ("partner_id.country_id.code") ends: whether all of it is there for the user asked about, and the model its last field leads to.
		struct FPathEnd
		{
			bool bShown = false;
			const Core::FModelClass* Linked = nullptr;
		};

		// Follows a path from `Model` as `Env`'s user. It is not there where a field or a model on the way is not, or where a dot
		// follows a field that leads nowhere. A record's number is no field and there for whoever sees the record.
		FPathEnd FollowPath(Core::FEnv* Env, const Core::FModelClass* Model, std::string_view Path)
		{
			const Core::FModelClass* At = Model;
			while (At != nullptr && Core::IsOperationAllowed(Env, At, ST_PERM_READ))
			{
				if (Path == "id")
				{
					return {.bShown = true};
				}
				const size_t Dot = Path.find('.');
				const Core::FField* const Field = At->FieldNamed(Core::FindPermanentName(Path.substr(0, Dot)));
				if (Field == nullptr || !Core::FieldShown(Env, At, *Field))
				{
					return {};
				}
				if (Dot == std::string_view::npos)
				{
					return {.bShown = true, .Linked = Field->LinkedModel};
				}
				At = Field->LinkedModel;
				Path.remove_prefix(Dot + 1);
			}
			return {};
		}

		// Whether everything a filter looks at is there for `Env`'s user: each field of each path, each model a path goes
		// through, and the conditions of "any" and "not any" on the model they lead to. What is not a condition is refused.
		bool AllShown(Core::FEnv* Env, const Core::FModelClass* Model, const nlohmann::ordered_json& Conditions, int Depth)
		{
			if (!Conditions.is_array() || Depth > DeepestLinks || !Core::IsOperationAllowed(Env, Model, ST_PERM_READ))
			{
				return false;
			}
			return std::ranges::all_of(Conditions, [&](const nlohmann::ordered_json& Item)
			{
				if (Item.is_string())
				{
					return Item == "&" || Item == "|" || Item == "!";
				}
				if (!Item.is_array() || Item.size() != 3 || !Item[0].is_string() || !Item[1].is_string())
				{
					return false;
				}
				const FPathEnd End = FollowPath(Env, Model, Item[0].get_ref<const std::string&>());
				if (!End.bShown)
				{
					return false;
				}
				const auto& Operator = Item[1].get_ref<const std::string&>();
				return (Operator != "any" && Operator != "not any") || ((End.Linked != nullptr) && AllShown(Env, End.Linked, Item[2], Depth + 1));
			});
		}

		// The texts of a list kept as JSON, or of a single text; none for anything else.
		std::vector<std::string> TextsIn(const nlohmann::ordered_json& Kept)
		{
			std::vector<std::string> Texts;
			if (Kept.is_string())
			{
				Texts.push_back(Kept.get<std::string>());
			}
			else if (Kept.is_array())
			{
				for (const nlohmann::ordered_json& One : Kept)
				{
					if (One.is_string())
					{
						Texts.push_back(One.get<std::string>());
					}
				}
			}
			return Texts;
		}

		// What a filter's records are grouped by: "partner_id", "date_order:month". Those kept by an older client say "field:partner_id",
		// or the name a search view gives to a grouping, which is no field.
		std::vector<std::string> GroupingsOf(const FIrFilters& Filter)
		{
			const nlohmann::ordered_json Context = Core::ReadOutsideJson(Filter.Context.Get());
			return Context.is_object() && Context.contains("group_by") ? TextsIn(Context["group_by"]) : std::vector<std::string>();
		}

		// What a filter's records are sorted by: "name", "date_order desc".
		std::vector<std::string> SortsOf(const FIrFilters& Filter)
		{
			return TextsIn(Core::ReadOutsideJson(Filter.Sort.Get()));
		}

		// The field a grouping is of: what stands before its part of a date.
		std::string_view GroupedField(std::string_view Grouping)
		{
			constexpr std::string_view Older = "field:";
			Grouping.remove_prefix(Grouping.starts_with(Older) ? Older.size() : 0);
			return Grouping.substr(0, Grouping.find(':'));
		}

		// Whether a grouping is of a field, and not a name some search view gave it.
		bool IsOfField(const Core::FModelClass& Model, std::string_view Grouping)
		{
			return Model.FieldNamed(Core::FindPermanentName(GroupedField(Grouping))) != nullptr;
		}

		// Whether `Env`'s user sees what a filter sorts by: one field, and after it nothing but which way.
		bool SortShown(Core::FEnv* Env, const Core::FModelClass* Model, std::string_view Sort)
		{
			const size_t Space = std::min(Sort.find(' '), Sort.size());
			const std::string_view Way = Sort.substr(Space);
			return (Way.empty() || Way == " asc" || Way == " desc") && FollowPath(Env, Model, Sort.substr(0, Space)).bShown;
		}

		// The model a filter is of, or null when no app has it any more.
		const Core::FModelClass* ModelOf(const Core::FEnv& Env, const FIrFilters& Filter)
		{
			const st_name Name = Core::FindPermanentName(Filter.ModelId.Get());
			return (Name != 0U) ? Env.ModelRegistry->Get(Name) : nullptr;
		}

		// Whether user `Uid`, by their own rights, may use a filter: see every field it searches, groups or sorts by.
		bool MayReceive(Core::FEnv& Env, st_id Uid, const FIrFilters& Filter)
		{
			const Core::FModelClass* const Model = ModelOf(Env, Filter);
			const nlohmann::ordered_json Conditions = Core::ReadOutsideJson(Filter.Domain.Get());
			if (Model == nullptr || Conditions.is_discarded())
			{
				return false;
			}
			const std::vector<std::string> Groupings = GroupingsOf(Filter);
			const std::vector<std::string> Sorts = SortsOf(Filter);
			bool bMay = false;
			Core::WorkAsUser(Env, Uid, [&](Core::FEnv& Other)
			{
				const auto GroupingShown = [&](std::string_view One)
				{ return !IsOfField(*Model, One) || FollowPath(&Other, Model, GroupedField(One)).bShown; };
				const auto Sorted = [&](std::string_view One)
				{ return SortShown(&Other, Model, One); };
				bMay = AllShown(&Other, Model, Conditions, 0) && std::ranges::all_of(Groupings, GroupingShown) && std::ranges::all_of(Sorts, Sorted);
			});
			return bMay;
		}

		// The context as somebody else's filter is given: its groupings alone, and of those the ones that are fields. A name that
		// is none would tell what a search view this person may not see calls it.
		std::string SharedContext(const Core::FEnv& Env, const FIrFilters& Filter)
		{
			const Core::FModelClass& Model = RequirePointed(ModelOf(Env, Filter));
			nlohmann::json Groupings = nlohmann::json::array();
			for (const std::string& One : GroupingsOf(Filter))
			{
				if (IsOfField(Model, One))
				{
					Groupings.push_back(One);
				}
			}
			return Groupings.empty() ? "{}" : nlohmann::json{{"group_by", Groupings}}.dump();
		}

		// A filter as the person asking is given it. Of somebody else's only what was looked at in it goes along, and it is not
		// said to be a default (`bStarts`): nobody chooses what another person's screen starts with.
		nlohmann::json ToldFilter(const Core::FEnv& Env, const FRecordset& One, const FIrFilters& Filter, bool bOwn, bool bStarts)
		{
			const std::string Context = bOwn ? std::string(Filter.Context.Get()) : SharedContext(Env, Filter);
			const std::string Sort = bOwn ? std::string(Filter.Sort.Get()) : nlohmann::json(SortsOf(Filter)).dump();
			return {{"id", One.Id()}, {"name", Filter.Name.Get()}, {"domain", Filter.Domain.Get()}, {"context", Context}, {"sort", Sort}, {"is_default", Filter.IsDefault.Get() && bStarts}, {"action_id", Filter.ActionId.Get()}, {"own", bOwn}};
		}

		bool HasAny(const std::vector<st_id>& Ids, const std::vector<st_id>& Among)
		{
			return std::ranges::any_of(Ids, [&](st_id Id)
			{ return std::ranges::find(Among, Id) != Among.end(); });
		}
	} // namespace

	std::string FIrFilters::GetFilters_Implementation(std::string_view Model)
	{
		// access: under sudo, for the filters of this user, of nobody, or shared with them or a company they work in; each is
		// then given only if this user may use it (MayReceive), as their own rights say
		const FEnv System = Env().Sudo();
		const st_id Uid = Env().Uid();
		Core::FEnv& Owning = RequirePointed(Core::Owner(Env().Raw()));
		std::vector<st_id> Working = Owning.Access.Companies(); // those the user works in now; none said: all of theirs
		if (Working.empty())
		{
			Working = Env().User().Related("company_ids").Ids();
		}
		// One of nobody's is for everyone, or for everyone of its company (S28).
		const FDomain Nobodys = FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue()}} && (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Working)}});
		const FDomain Theirs = FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}} || Nobodys || FDomain{{.Field = "user_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({Uid})}} || FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Working)}};
		const FRecordset Found = Base::Search(System["ir.filters"], (FDomain{{.Field = "model_id", .OperatorCode = ST_EQ, .Value = System.Hold(Model)}} && Theirs).OrderBy("name, id"));
		nlohmann::json Out = nlohmann::json::array();
		nlohmann::json Broken = nlohmann::json::array();
		for (const FRecordset&& One : Found)
		{
			const FIrFilters& Filter = Cast<FIrFilters>(One);
			const st_id Whose = One.Related("user_id").Id();
			const bool bOwn = Whose == Uid;
			if (MayReceive(Owning, Uid, Filter))
			{
				// Held as a value, as the text of all of them and in the answer, where a quote takes three letters.
				Core::FWorkMeasure::CountAnswer(size_t{200} + (5 * (Filter.Name.Get().size() + Filter.Domain.Get().size() + Filter.Context.Get().size() + Filter.Sort.Get().size())));
				Out.push_back(ToldFilter(Owning, One, Filter, bOwn, bOwn || Whose == 0));
				if (Out.size() >= MostReceived)
				{
					break;
				}
			}
			else if (bOwn && Broken.size() < MostBroken)
			{
				Core::FWorkMeasure::CountAnswer(size_t{200} + (5 * Filter.Name.Get().size()));
				Broken.push_back({{"id", One.Id()}, {"name", Filter.Name.Get()}, {"own", true}, {"broken", true}});
			}
		}
		Out.insert(Out.end(), Broken.begin(), Broken.end());
		return Out.dump();
	}

	void FIrFilters::OneDefault_Implementation()
	{
		// access: under sudo, for the other filters of the same owner alone, whose own rule let them change this one
		for (const FRecordset&& One : Sudo())
		{
			const FIrFilters& Filter = Cast<FIrFilters>(One);
			if (!Filter.IsDefault.Get() || !Filter.Active.Get())
			{
				continue;
			}
			const st_id Whose = One.Related("user_id").Id();
			FDomain Same = FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = (Whose != 0) ? FValue::Ref(Whose) : FValue()}, {.Field = "model_id", .OperatorCode = ST_EQ, .Value = One.Get("model_id")}, {.Field = "action_id", .OperatorCode = ST_EQ, .Value = One.Get("action_id")}, {.Field = "is_default", .OperatorCode = ST_EQ, .Value = true}, {.Field = "id", .OperatorCode = ST_NE, .Value = One.Id()}};
			if (Whose == 0) // each company may have one of its own beside the one of every company
			{
				const st_id Company = One.Related("company_id").Id();
				Same = Same && FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = (Company != 0) ? FValue::Ref(Company) : FValue()}};
			}
			if (const FRecordset Others = Base::Search(One.Env()["ir.filters"], Same); !Others.IsEmpty())
			{
				Base::Write(Others, One.Env().Vals({{"is_default", false}}));
			}
		}
	}

	void FIrFilters::CheckShare_Implementation()
	{
		if (Env().IsSudo())
		{
			return;
		}
		const bool bSettings = Env().HasGroup("base.group_system");
		const bool bManages = bSettings || Env().HasGroup("base.group_erp_manager"); // may see who has which role anyway
		const std::vector<st_id> Mine = Env().User().Related("company_ids").Ids();
		Core::FEnv& Owning = RequirePointed(Core::Owner(Env().Raw()));
		for (const FRecordset&& One : Sudo())
		{
			const FIrFilters& Filter = Cast<FIrFilters>(One);
			const st_id Company = One.Related("company_id").Id();
			if ((Company != 0) && !bSettings && !HasAny({Company}, Mine))
			{
				throw FAccessError(FLocText("Base", "FilterCompany", "A filter is shared only with a company you work in."));
			}
			const FRecordset Chosen = One.Related("user_ids");
			if (!Chosen.IsEmpty() && !MayReceive(Owning, Env().Uid(), Filter))
			{
				throw FError(FLocText("Base", "FilterNotYours", "Only a filter you may use yourself is shared with others: this one looks at something that is not there, or not for you."));
			}
			std::string Refused;
			for (const FRecordset&& Person : Chosen)
			{
				if (!bSettings && !HasAny(Person.Related("company_ids").Ids(), Mine))
				{
					throw FAccessError(FLocText("Base", "FilterPeople", "A filter is shared only with people of your companies."));
				}
				if (bManages && !MayReceive(Owning, Person.Id(), Filter))
				{
					Refused += (Refused.empty() ? "" : ", ") + std::string(Person.Get("name").AsStr());
				}
			}
			if (!Refused.empty())
			{
				throw FError(FLocText::Format(FLocText("Base", "FilterNotFor", "Not everybody chosen may use this filter, which looks at what they cannot see: {0}."), Refused));
			}
		}
	}

} // namespace Strata

// Searches people keep in the search bar: a name, the conditions, how the records are grouped (`context`, {"group_by":
// ["partner_id", "date_order:month"]}) and sorted (`sort`, ["name desc"]). They are only kept here; whenever they are used they are an ordinary search, checked as every search is. A filter may be shared
// with people of the owner's companies, or with everyone in one of them: each receives it only while they may see every
// field it looks at (ir_filters.cpp).
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrFilters(models.Model):
	//     _name = 'ir.filters'
	// Everybody keeps and changes their own; what was shared with them, or is of nobody's (made by a settings administrator),
	// they reach through get_filters alone, which leaves out what they may not use.
	struct FIrFilters : TModel<FIrFilters>
	{
		STRATA_MODEL_CLASS(FIrFilters)
		static constexpr auto _name = "ir.filters";
		static constexpr auto _description = "Filters";
		static constexpr auto _order = "model_id, name, id desc";

		// The most a filter's conditions may hold, and its context and its order: a few hundred conditions.
		static constexpr size_t LongestDomain = size_t{32} * 1024;
		// Everybody it is shared with is sent its name with those of all the others.
		static constexpr size_t LongestName = 1000;

		FChar Name = Char("name").String("Filter Name").Required();
		FMany2one UserId = Many2one("user_id", "res.users").String("User").DefaultFrom("_default_user").OnDelete(Cascade).Index().Help("Whose it is. Nobody: everyone who may see all it looks at has it.");
		FText Domain = Text("domain").Required().Default("[]").Help(R"(The conditions, as the search bar sends them: [["name", "ilike", "Ada"]].)");
		FText Context = Text("context").Required().Default("{}");
		FChar Sort = Char("sort").Required().Default("[]");
		FChar ModelId = Char("model_id").String("Model").Required().Index();
		FBoolean IsDefault = Boolean("is_default").String("Default Filter").Default(false).Help("Whether its owner's screens of the model start with it; one of nobody's is everybody's to start with.");
		FInteger ActionId = Integer("action_id").String("Screen").Default(0).Help("The window action it was kept on, the only one that starts with it. 0: every screen of the model.");
		FBoolean Active = Boolean("active").Default(true);
		FMany2many UserIds = Many2many("user_ids", "res.users").Relation("ir_filters_res_users_rel", "filter_id", "user_id").String("Shared with").Help("People of your companies. Who may not see everything the filter looks at does not receive it.");
		FMany2one CompanyId = Many2one("company_id", "res.company").String("Shared with everyone in").OnDelete(Cascade).Index();

		FConstraint NameUnique = Unique("name_model_uid_unique", {"model_id", "user_id", "name"}, "A filter of that name is there already: choose another name.");

		FRecordRule OwnRule = Rule("ir_filters_own_rule", FLocText("Base", "RuleFiltersOwn", "Own filters"), FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_user"});
		FRecordRule AllRule = Rule("ir_filters_all_rule", FLocText("Base", "RuleFiltersAll", "Every filter"), FDomain()).OnFor({"base.group_system"});

		STRATA_METHOD("_default_user", DefaultUser)
		FValue DefaultUser_Implementation()
		{
			return FValue::Ref(Env().Uid());
		}

		// The conditions are a list, and not without end. What is in it is checked when it is used, as every search's is.
		STRATA_CONSTRAINS("_check_domain", CheckDomain, "domain")
		void CheckDomain_Implementation()
		{
			for (const FIrFilters& Filter : *this)
			{
				const std::string_view Text = Filter.Domain.Get();
				if (Text.size() > LongestDomain || Text.empty() || Text.front() != '[' || Text.back() != ']') // untested (> as >=): one letter more or less
				{
					throw FError(FLocText("Base", "FilterDomain", R"(A filter's conditions are a list, like [["name", "ilike", "Ada"]], and at most 32 KB long.)"));
				}
			}
		}

		STRATA_CONSTRAINS("_check_lengths", CheckLengths, "context", "sort")
		void CheckLengths_Implementation()
		{
			for (const FIrFilters& Filter : *this)
			{
				if (Filter.Context.Get().size() > LongestDomain || Filter.Sort.Get().size() > LongestDomain)
				{
					throw FError(FLocText("Base", "FilterLong", "A filter's context and its order are at most 32 KB long each."));
				}
			}
		}

		STRATA_CONSTRAINS("_check_name", CheckName, "name")
		void CheckName_Implementation()
		{
			for (const FIrFilters& Filter : *this)
			{
				if (Filter.Name.Get().size() > LongestName)
				{
					throw FError(FLocText("Base", "FilterName", "A filter's name is at most 1,000 bytes long."));
				}
			}
		}

		// A filter is not handed to somebody else, nor made nobody's, but by a settings administrator: the rules see only what a
		// filter was before it is changed.
		STRATA_CONSTRAINS("_check_owner", CheckOwner, "user_id")
		void CheckOwner_Implementation()
		{
			if (Env().IsSudo() || Env().HasGroup("base.group_system"))
			{
				return;
			}
			for (const FIrFilters& Filter : *this)
			{
				if (Filter.Sudo().Related("user_id").Id() != Env().Uid())
				{
					throw FAccessError(FLocText("Base", "FilterOwner", "A filter stays its maker's: only settings administrators give one to somebody else or make one of nobody's."));
				}
			}
		}

		// A screen starts with one search: made the default, it takes the place of its owner's other one for the same screen.
		STRATA_CONSTRAINS("_check_default", OneDefault, "is_default", "action_id", "model_id", "user_id", "company_id", "active")
		void OneDefault_Implementation(); // ir_filters.cpp

		// The filters of `Model` the user has (their own, those shared with them or their company, those of nobody's), as
		// JSON: [{"id", "name", "domain", "context", "sort", "is_default", "action_id", "own"}]. Only those whose model and every
		// field they look at the user may see, at this moment: what was shared before a role was taken away is not received after.
		// One of their own that they may not use any more is there as {"id", "name", "own", "broken": true}, for it to be deleted.
		STRATA_METHOD("get_filters", GetFilters)
		std::string GetFilters_Implementation(std::string_view Model); // ir_filters.cpp

		// Who a filter is shared with: people of the sharer's companies, or a company of theirs, and only a filter that the sharer
		// may use. That somebody chosen may not see what it looks at is said to who manages users alone, as it tells which roles
		// they lack (488); anybody else shares it, and those do not receive it.
		STRATA_CONSTRAINS("_check_share", CheckShare, "user_ids", "company_id", "domain", "model_id", "context", "sort")
		void CheckShare_Implementation(); // ir_filters.cpp
	};

} // namespace Strata

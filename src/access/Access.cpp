// What a user may do, asked of the rights their roles give (AccessPlan.cpp) in the companies they work in: the
// operations on a model, the roles they hold, and which models and fields are there for them. The record rules are asked
// in RecordRules.cpp.
#include "access/Access.h"
#include "access/AccessParts.h"
#include "access/AccessPlan.h"
#include "access/AgentLimits.h"
#include "access/PublicDemo.h"
#include "access/RoleRights.h"
#include "basics/Values.h"
#include "basics/Text.h"
#include "models/Field.h"
#include "records/Environment.h"
#include "settings/Settings.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	// Odoo's rule, with Strata's remove and forbid: the user may do the operation if a role they hold
	// allows it, or an active row with no role does (every user), or nobody is given anything on the
	// model and the user is an administrator (base.group_system); and no role they hold forbids it,
	// which no allow overrides, an administrator's included.
	bool IsOperationAllowed(FEnv* Env, const FModelClass* Model, uint32_t Perm)
	{
		if (Env->bAsSystem)
		{
			return true;
		}
		const FModelClass& Asked = RequirePointed(Model);
		if (GPublicDemo && (IsKeyToLogIn(Model) || IsKeptFromVisitors(Asked)))
		{
			return false; // every visitor has the same login: which logins there are, and from which address, is not theirs to see
		}
		if (Asked.bByCode || (GPublicDemo && IsClosedInPublicDemo(Asked)))
		{
			Perm &= uint32_t{ST_PERM_READ}; // the rest is for code, under sudo
		}
		if (Env->Who.Agent)
		{ // an AI agent: what its person did not tick is not there for it, whatever they may do themselves
			Perm &= AgentMay(*Env->Who.Agent, Model);
		}
		if (const FField* Link = Asked.ThroughLink())
		{
			return IsOperationAllowed(Env, Link->LinkedModel, ThroughPerm(Perm));
		}
		const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(Env); // held: a later lookup may replace the one kept
		const FAccessPlan& Plan = *HeldPlan;
		// untested (without "!Plan.InCompany.empty()"): then every company worked in is asked for the same rights, which only takes longer
		if (!Plan.InCompany.empty() && IsOfCompanies(Plan, Model))
		{ // in one company worked in is enough: RuleTerms holds each record to the rights in its own
			return !HoldsAtWork(Env, [&](const FRights& Rights)
			{ return !Rights.MayDo(Model, Perm); });
		}
		return HoldsAtWork(Env, [&](const FRights& Rights)
		{ return Rights.MayDo(Model, Perm); });
	}

	namespace
	{
		// review: rows that let somebody in are made and changed by the login code alone, whoever asks, under sudo and as the
		// system too (ROADMAP 351): the one check every create and write passes, before sudo lets the rest go. IsKeyToLogIn names
		// the models by hand: a new one whose rows let somebody in has to be added there
		void RequireKeysMadeByLogin(const FModelClass* Model, uint32_t Perm)
		{
			if ((HasFlag(Perm, ST_PERM_CREATE) || HasFlag(Perm, ST_PERM_WRITE)) && !FMakingKeysToLogIn::IsOn() && IsKeyToLogIn(Model))
			{
				throw FAccessError(Model->Description + " records (" + Model->NameText + ") are made and changed by logging in, making a key or an AI agent, or choosing a password, and by nothing else");
			}
		}
	} // namespace

	bool IsKeyToLogIn(const FModelClass* Model)
	{
		static constexpr auto Keys = FixedSet<std::string_view>({"res.users.session", "res.users.apikeys", "res.users.password_link", "res.users.passkey", "res.users.agent", "res.users.agent.app"});
		return Keys.contains(Model->NameText);
	}

	void RequireRight(FEnv* Env, const FModelClass* Model, uint32_t Perm)
	{
		RequireKeysMadeByLogin(Model, Perm);
		if (Env->bAsSystem)
		{
			return;
		}
		if (!std::has_single_bit(Perm) || !HasFlag(Perm, ST_PERM_ALL))
		{
			throw FError("an access check names one operation: read, write, create or unlink");
		}
		if (!IsOperationAllowed(Env, Model, Perm))
		{
			throw FAccessError("you may not " + std::string(Operations.at(static_cast<size_t>(std::countr_zero(Perm))).second) + " " + Model->Description + " records (" + Model->NameText + ")");
		}
	}

	bool HoldsAny(FEnv* Env, const std::vector<st_id>& Roles)
	{
		if (Env->bAsSystem)
		{
			return true;
		}
		// A role that counts in one company worked in is enough: what it opens is checked record by record.
		return !HoldsAtWork(Env, [&](const FRights& Rights)
		{ return std::ranges::none_of(Roles, [&](st_id Role)
		  { return Rights.Holds(Role); }); });
	}

	bool HoldsNamed(FEnv* Env, const std::vector<std::string>& Roles)
	{
		if (Env->bAsSystem)
		{
			return true;
		}
		return HoldsAtWork(Env, [&](const FRights& Rights)
		{ return PassesRoles(Strata::FEnv(&Env->SudoAbi), Rights, Roles); });
	}

	bool KeepsOutUnknown(FEnv* Env, const std::vector<std::string>& Roles)
	{
		// access: whether a role is there at all is asked as the system, and nobody is told
		const Strata::FEnv SystemEnv(&RequirePointed(Env).SudoAbi);
		return !Env->bAsSystem && std::ranges::any_of(Roles, [&](const std::string& Entry)
		{
			const std::string Name(Trimmed(std::string_view(Entry).substr(Entry.starts_with('!') ? 1 : 0)));
			return Entry.starts_with('!') && !SwitchFor(Env, Name) && SystemEnv.Ref(Name, false).Model() != "res.groups";
		});
	}

	uint8_t RightsOverAccess(FEnv* Env)
	{
		const Strata::FEnv Api(RequirePointed(Env).Raw());
		return NumberAs<uint8_t>((IsOperationAllowed(Env, ClassOf(Api["res.groups"]), ST_PERM_WRITE) ? 1U : 0U) | (IsOperationAllowed(Env, ClassOf(Api["ir.model.access"]), ST_PERM_WRITE) ? 2U : 0U));
	}

	bool KnowsModel(FEnv* Env, const FModelClass* Model)
	{
		return IsOperationAllowed(Env, Model, ST_PERM_ALL);
	}

	namespace
	{
		// Whether an AI agent may read every record a related field goes through. A person is shown the field whatever they
		// may read; of an agent its person said which records it may touch.
		bool IsPathTicked(FEnv* Env, const FModelClass* Model, const FField& Field)
		{
			for (const st_name Step : Field.Related)
			{
				if (!IsOperationAllowed(Env, Model, ST_PERM_READ))
				{
					return false;
				}
				const FModelClass* const Next = RequirePointed(Model).RequireField(Step).LinkedModel;
				Model = (Next != nullptr) ? Next : Model; // the last step leads nowhere
			}
			return true;
		}
	} // namespace

	bool FieldShownThrough(st_env* Raw, const FModelClass* Model, const FField& Field)
	{
		const FEntry Env = Enter(Raw);
		return FieldShown(Env, Model, Field);
	}

	bool MayReadLinked(FEnv* Env, const FField& Field)
	{ // whoever may see a record may see its files, though nobody has a right to the rows of files
		return Field.LinkedModel->bFiles || IsOperationAllowed(Env, Field.LinkedModel, ST_PERM_READ);
	}

	bool FieldShown(FEnv* Env, const FModelClass* Model, const FField& Field)
	{
		if (Env->bAsSystem)
		{
			return true;
		}
		if (HasFlag(Field.Flags, ST_FF_SECRET) || (GPublicDemo && IsKeptFromVisitors(RequirePointed(Model), Field)))
		{
			return false;
		}
		if (IsMany(Field.Type) && (Field.LinkedModel != nullptr) && !MayReadLinked(Env, Field)) // the lists of an abstract model lead nowhere
		{
			return false; // a list of records the user may read none of: there is nothing in it for them
		}
		if (Env->Who.Agent && !IsPathTicked(Env, Model, Field))
		{
			return false;
		}
		if (Field.Groups.empty())
		{
			return true;
		}
		return HoldsAtWork(Env, [&](const FRights& Rights)
		{ return Rights.Shows(Model, Field); }, true);
	}

	std::vector<std::pair<std::string, std::string>> ChoicesShown(FEnv* Env, const FModelClass* Model, const FField& Field)
	{
		std::vector<std::pair<std::string, std::string>> Out;
		const bool bModels = (Field.ModelsWith != 0U) || Field.Type == ST_F_REFERENCE;
		for (const auto& [Value, Label] : Field.Selection)
		{
			const FModelClass* const Target = bModels ? RequirePointed(Env).ModelRegistry->Get(FindPermanentName(Value)) : nullptr;
			if (bModels && ((Target == nullptr) || !IsOperationAllowed(Env, Target, ST_PERM_READ)))
			{
				continue;
			}
			Out.emplace_back(Value, (Field.ModelsWith != 0U) && (Target != nullptr) ? DeclaredText(Target, "model", Target->Description) : DeclaredText(Model, "selection." + NameToText(Field.Name) + "." + Value, Label));
		}
		return Out;
	}

	bool HasGroup(FEnv* Env, std::string_view Xmlid)
	{
		if (const std::optional<bool> bSwitch = SwitchFor(Env, std::string(Xmlid)))
		{
			return *bSwitch;
		}
		// The plan holds the roles by name, kept until a table it was made from changes, as every other right is.
		// The same answer as below for every user the plan was made from the roles of (not while it is made)
		// untested (never so; without "!Env->Access.IsPlanning()"): below answers the same from the database, and nothing asks for a role while a user's access is worked out
		if (!Env->Access.IsPlanning() && PlanOf(Env)->bOfRoles)
		{
			return HoldsAtWork(Env, [&](const FRights& Rights)
			{ return Rights.HoldsNamed(Xmlid); });
		}
		// An archived user (the system user is one), and a user whose access is being worked out.
		const Strata::FEnv SystemEnv(&Env->SudoAbi);
		const FRecordset Role = SystemEnv.Ref(Xmlid, false);
		if (Role.Model() != "res.groups")
		{
			return false;
		}
		const FRecordset User = SystemEnv["res.users"].Browse({Env->Who.Uid}).Exists();
		// An archived user holds no role, as the plan gives them no rights (S14); the system user and the public user are
		// archived only so that nobody logs in as them, and keep their roles.
		if (User.IsEmpty() || (!User.Get("active").AsBool() && User.Id() != SystemEnv.Ref("base.user_root", false).Id() && !IsPublicUser(SystemEnv, User)))
		{
			return false;
		}
		const FRoleLimits Limits(User);
		if (Limits.IsEmpty() || Env->Access.IsPlanning()) // untested (without "Env->Access.IsPlanning()"; without "Limits.IsEmpty()"): nothing asks for a role while a user's access is worked out, and without limits one set of rights holds in every company
		{
			return WithBases(SystemEnv, Limits.RolesCountingIn(User.Related("group_ids").Ids(), 0)).contains(Role.Id());
		}
		return HoldsAtWork(Env, [&](const FRights& Rights)
		{ return Rights.Holds(Role.Id()); });
	}

	// The parts of a model's own order ("name desc, id": the first word of each part is a field) whose field the user sees:
	// one kept from them would tell its values by the order it gives (S3). `bAllShown` is cleared when a part is left out.
	std::string OrderShownTo(FEnv* Env, const FModelClass* Model, bool& bAllShown)
	{
		const FModelClass& Ordered = RequirePointed(Model);
		std::string Out;
		std::string_view Spec = Ordered.OrderSpec;
		while (!Spec.empty())
		{
			const size_t Comma = Spec.find(',');
			std::string_view Part = Spec.substr(0, Comma);
			Spec = Comma == std::string_view::npos ? std::string_view() : Spec.substr(Comma + 1);
			Part.remove_prefix(std::min(Part.find_first_not_of(' '), Part.size()));
			const int Position = Ordered.Find(FindPermanentName(std::string(Part.substr(0, Part.find(' ')))));
			if (Position >= 0 && !FieldShown(Env, Model, Ordered.Fields.at(static_cast<size_t>(Position))))
			{
				bAllShown = false;
				continue;
			}
			Out += (Out.empty() ? "" : ",") + std::string(Part);
		}
		return Out;
	}
} // namespace Strata::Core

// Keeps what apps ship, what Strata itself keeps and the system user's roles as they are, whoever asks for a change.
// A refusal comes before the save where the records as they were tell it, and after it, undoing it, where only the saved
// ones do.
#include "access/ShippedRecords.h"
#include "Strata/Base.h"
#include "access/RoleChecks.h"
#include "access/RoleRights.h"
#include "basics/AppHandles.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// Whether `Module` is the name of an app installed in the database these records are in.
		bool IsInstalledApp(const FRecordset& Records, std::string_view Module)
		{
			const std::vector<const FAppDef*>& Apps = HostEnv(Records)->ModelRegistry->AllApps();
			return std::ranges::any_of(Apps, [&](const FAppDef* App) noexcept
			{ return App->Name == Module; });
		}

		// The installed app whose files or code made this record (its external id's module), or "".
		// Only the system writes those ids (RequireNotAppIds), so this cannot be faked from outside.
		std::string AppThatMadeRecord(const FRecordset& Record)
		{
			const FRecordset Ids = Base::Search(Record.Env().Sudo()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Record.Model()}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Record.Id()}});
			for (uint32_t Index = 0; Index < Ids.Num(); ++Index)
			{
				const std::string Module(Ids[Index].Get("module").AsStr());
				if (IsInstalledApp(Record, Module))
				{
					return Module;
				}
			}
			return {};
		}
	} // namespace

	std::vector<st_id> LinkedIds(const FRecordset& Records, std::string_view Field)
	{
		std::vector<st_id> Out;
		for (uint32_t Index = 0; Index < Records.Num(); ++Index)
		{
			const FValue Linked = Records[Index].Get(Field);
			if (Linked.AsBool() && std::ranges::find(Out, Linked.AsInt()) == Out.end())
			{
				Out.push_back(Linked.AsInt());
			}
		}
		return Out;
	}

	FRecordset SaveChecked(const FRecordset& Records, const std::function<FRecordset()>& Save, const std::function<void(const FRecordset&)>& Check)
	{
		FRecordset Saved;
		if (IsSuperuser(Records.RawEnv()))
		{
			Saved = Save();
			return Saved;
		}
		Records.Env().Atomic([&]
		{
			Saved = Save();
			Check(Saved);
		});
		return Saved;
	}

	bool WriteChecked(TCall<bool(FVals)>& Self, const FVals& Vals, void (*Check)(const FRecordset&))
	{
		RequirePointed(Check)(Self);
		bool bDone = false;
		SaveChecked(Self, [&]
		{
			bDone = Self.Super(Vals);
			return FRecordset(Self.RawEnv(), Self.Raw());
		}, Check);
		return bDone;
	}

	void RequireNotAppIds(const FRecordset& Ids)
	{
		if (IsSuperuser(Ids.RawEnv()))
		{
			return;
		}
		for (uint32_t Index = 0; Index < Ids.Num(); ++Index)
		{
			const std::string Module(Ids[Index].Get("module").AsStr());
			if (!IsOutsideApps(Module))
			{
				throw FError("the external id '" + Module + "." + std::string(Ids[Index].Get("name").AsStr()) +
				             "' is refused: outside the system, external ids go in a module starting with '__' (such as __export__), which no app can "
				             "have; an app's ids say which records its install and upgrades write and delete");
			}
		}
	}

	void RequireOwnRoles(const FRecordset& Roles, bool bOnlyPeople)
	{
		if (IsSuperuser(Roles.RawEnv()) || bOnlyPeople)
		{
			return;
		}
		for (uint32_t Index = 0; Index < Roles.Num(); ++Index)
		{
			const std::string App = AppThatMadeRecord(Roles[Index]);
			if (!App.empty())
			{
				throw FError("role '" + std::string(Roles[Index].Get("name").AsStr()) + "' comes with the app '" + App +
				             "': only who holds it can be changed. To change what it may do, make a new role built on it");
			}
		}
	}

	void RequireOwnRows(const FRecordset& Rows)
	{
		if (IsSuperuser(Rows.RawEnv()))
		{
			return;
		}
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const std::string App = AppThatMadeRecord(Rows[Index]);
			if (!App.empty())
			{
				throw FError("access row '" + std::string(Rows[Index].Get("name").AsStr()) + "' comes with the app '" + App +
				             "' and cannot be changed or deleted. To change what a role may do, make a new role built on it");
			}
		}
		const std::vector<st_id> Roles = LinkedIds(Rows, "group_id");
		const FRecordset Given = Rows.Env()["res.groups"].Browse(Roles.data(), NumberAs<uint32_t>(Roles.size()));
		RequireOwnRoles(Given, false);
		KeepPublicRights(Given);
	}

	void RequireAppBasesKept(const FRecordset& Changed)
	{
		if (IsSuperuser(Changed.RawEnv()))
		{
			return;
		}
		for (uint32_t Index = 0; Index < Changed.Num(); ++Index)
		{
			const std::string App = AppThatMadeRecord(Changed[Index]);
			if (!App.empty())
			{
				throw FError("role '" + std::string(Changed[Index].Get("name").AsStr()) + "' comes with the app '" + App +
				             "': only the app says which roles it is built on. To build on it, make a new role with it in implied_ids");
			}
		}
	}

	bool OnlyPeople(const FVals& Vals)
	{
		const auto* Given = HostSide(Vals.Raw());
		return (Given != nullptr) && std::ranges::all_of(Given->Items, [](const auto& Item)
		{
			const std::string Name = NameToText(Item.first);
			return Name == "user_ids" || Name == "session_days";
		});
	}

	void RequireSystemForRoot(const st_env* Env)
	{
		if (!IsSuperuser(Env))
		{
			throw FError("the system user (base.user_root) is changed by the system only");
		}
	}

	void RequireSystemForPublic(const st_env* Env)
	{
		if (!IsSuperuser(Env))
		{
			throw FError("the public user (base.user_public) is changed by the system only: whoever is not logged in works as it");
		}
	}

	namespace
	{
		// Every link "role R is built on role B" with B one of these, as (R, B).
		std::set<std::pair<st_id, st_id>> BuiltOnLinks(const FRecordset& Roles)
		{
			// As the system: whoever has just taken themselves off the Settings role may not read roles any more.
			const FRecordset Bases = Roles.Sudo();
			std::set<std::pair<st_id, st_id>> Links;
			for (uint32_t Index = 0; Index < Bases.Num(); ++Index)
			{
				for (const st_id Role : Bases[Index].Related("implied_by_ids").Ids())
				{
					Links.emplace(Role, Bases[Index].Id());
				}
			}
			return Links;
		}

		// The roles the system user holds.
		std::set<st_id> RootRoles(const FRecordset& Records)
		{
			const std::vector<st_id> Held = Records.Env().Sudo()["res.users"].Browse({1}).Related("group_ids").Ids();
			return {Held.begin(), Held.end()};
		}

		// The roles the public user holds with all they are built on, as its access is worked out from them (BuildPlan):
		// what every stranger may do. None before base has made it (Ref gives a set of no model then, which reads nothing).
		std::set<st_id> PublicRoles(const FRecordset& Records)
		{
			const Strata::FEnv SystemEnv = Records.Env().Sudo();
			const FRecordset Public = SystemEnv.Ref("base.user_public", false).Exists();
			return Public.IsEmpty() ? std::set<st_id>() : WithBases(SystemEnv, Public.Related("group_ids").Ids());
		}

		// The roles in the public user's reach, each with what it is built on directly (as (role, 0) and (role, base)): what
		// strangers may do is worked out from the links too, as a role's removals count against what its bases allow.
		std::set<std::pair<st_id, st_id>> PublicReach(const FRecordset& Records)
		{
			const std::set<st_id> RolesSet = PublicRoles(Records);
			const std::vector<st_id> Roles(RolesSet.begin(), RolesSet.end());
			const FRecordset Reached = Records.Env().Sudo()["res.groups"].Browse(Roles.data(), NumberAs<uint32_t>(Roles.size()));
			std::set<std::pair<st_id, st_id>> Out;
			for (uint32_t Index = 0; Index < Reached.Num(); ++Index)
			{
				Out.emplace(Reached.Id(Index), 0);
				for (const st_id Base : Reached[Index].Related("implied_ids").Ids())
				{
					Out.emplace(Reached.Id(Index), Base);
				}
			}
			return Out;
		}
	} // namespace

	void KeepPublicRights(const FRecordset& Roles)
	{
		// untested (never so): RequireSystemForPublic lets the system by all the same; this spares it the reading at every install
		if (IsSuperuser(Roles.RawEnv()))
		{
			return;
		}
		for (const st_id Role : PublicRoles(Roles))
		{
			if (Roles.Contains(Role))
			{
				RequireSystemForPublic(Roles.RawEnv());
			}
		}
	}

	void KeepSystemAndPublicRoles(const FRecordset& Roles)
	{
		if (IsSuperuser(Roles.RawEnv()))
		{
			return;
		}
		for (const st_id Role : RootRoles(Roles))
		{
			if (Roles.Contains(Role))
			{
				RequireSystemForRoot(Roles.RawEnv());
			}
		}
		KeepPublicRights(Roles);
	}

	FRecordset SaveRoles(const FRecordset& Before, const FVals& Vals, const std::function<FRecordset()>& Save)
	{
		// untested (always so): every save of roles checked finds nothing moved but through these: only slower
		const bool bLinks = Vals.Has("implied_by_ids") || Vals.Has("user_ids") || Vals.Has("implied_ids");
		// untested (without "!bLinks"): the same
		if (IsSuperuser(Before.RawEnv()) || !bLinks) // untested (without "IsSuperuser(Before.RawEnv())"): every check below lets the system by: only slower
		{
			return Save();
		}
		// untested (without it): what another save changed meanwhile would count as this one's, which is then refused and not let by
		HoldRoles(Before.Env());
		const std::set<std::pair<st_id, st_id>> Was = BuiltOnLinks(Before);
		const std::set<st_id> RootHad = RootRoles(Before);
		const std::set<std::pair<st_id, st_id>> PublicHad = PublicReach(Before);
		return SaveChecked(Before, Save, [&](const FRecordset& Saved)
		{
			if (RootRoles(Saved) != RootHad)
			{
				RequireSystemForRoot(Saved.RawEnv());
			}
			if (PublicReach(Saved) != PublicHad)
			{
				RequireSystemForPublic(Saved.RawEnv());
			}
			const std::set<std::pair<st_id, st_id>> Now = BuiltOnLinks(Saved);
			std::vector<std::pair<st_id, st_id>> Moved;
			std::ranges::set_symmetric_difference(Was, Now, std::back_inserter(Moved));
			std::vector<st_id> Roles;
			Roles.reserve(Moved.size());
			for (const std::pair<st_id, st_id>& Link : Moved)
			{
				Roles.push_back(Link.first);
			}
			RequireAppBasesKept(Saved.Env()["res.groups"].Browse(Roles.data(), NumberAs<uint32_t>(Roles.size())));
		});
	}

	namespace
	{
		// The models whose rows only the system writes, and why: Strata itself fills them, or apps
		// declare them in their code. A change from outside would make them say what is not so (an
		// ir.model renamed moves every access row and rule that names it to another model).
		constexpr auto SystemKept = std::to_array<std::pair<const char*, const char*>>({
			{"ir.rule", "record rules are declared by apps, next to their models, and cannot be changed here; switch them on or off for a role instead"},
			{"ir.model", "ir.model is kept by Strata: a row per model, written as apps are installed and upgraded"},
			{"ir.module.module", "ir.module.module is kept by Strata: a row per app, written as apps are installed, upgraded and removed"},
			{"ir.setting", "ir.setting is kept by Strata: a setting is changed on the Settings screen, or with SetSetting() in an app's code"},
		});

		// Refuses, unless the environment is the system's, every create, write and delete of a SystemKept model.
		void RequireSystemKept(const FRecordset& Records)
		{
			if (IsSuperuser(Records.RawEnv()))
			{
				return;
			}
			for (const auto& [Model, Why] : SystemKept)
			{
				if (Records.Model() == Model)
				{
					throw FAccessError(Why);
				}
			}
		}
	} // namespace

	void DefineSystemKept(FAppDef& App)
	{
		for (const auto& [Model, Why] : SystemKept)
		{
			FModelBuilder(ModelDefOf(App, Model))
				.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
			{
				RequireSystemKept(Self);
				return Self.Super(Vals);
			}).Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
			{
				RequireSystemKept(Self);
				return Self.Super(Vals);
			}).Method(Base::Unlink, [](TCall<bool()>& Self)
			{
				RequireSystemKept(Self);
				return Self.Super();
			});
		}
	}
} // namespace Strata::Core

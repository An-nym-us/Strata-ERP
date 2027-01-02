// What one user may do, worked out once from the access tables and shared by their environments until one of those
// tables changes.
#pragma once

#include "records/Environment.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// What some roles give together, model by model. Filled while it is worked out (AccessPlan.cpp) and only asked after that.
	class FRights
	{
	public:
		// A record rule that holds for whoever has these roles.
		struct FRule
		{
			enum class EHow : uint8_t
			{
				Global, // holds for everyone
				Allow,  // switched on for a role the user holds: one of these is enough
				Forbid  // forbidden to a role the user holds: its records are out
			};
			EHow How = EHow::Global;
			uint32_t Perms = 0;
			const FRecordRuleDef* Definition = nullptr; // none: a rule no installed app declares, which chooses no record
			st_id Id = 0;                               // its ir.rule row
		};

		// Rights to nothing, for a registry of this many models.
		FRights(size_t ModelCount, std::set<st_id> InRoles)
			: Roles(std::move(InRoles)), AllowedPerms(ModelCount, 0), ForbiddenPerms(ModelCount, 0), NarrowedPerms(ModelCount, 0), Rules(ModelCount), Hidden(ModelCount)
		{
		}

		// Whether a role allows one of these operations (st_perm bits) on the model and none forbids it, which no allow overrides.
		bool MayDo(const FModelClass* Model, uint32_t Perm) const
		{
			return (uint32_t{AllowedPerms.at(Model->Abi.index)} & ~uint32_t{ForbiddenPerms.at(Model->Abi.index)} & Perm) != 0;
		}
		// Whether a record rule narrows one of these operations.
		bool IsNarrowed(const FModelClass* Model, uint32_t Perm) const
		{
			return (NarrowedPerms.at(Model->Abi.index) & Perm) != 0;
		}
		const std::vector<FRule>& RulesOf(const FModelClass* Model) const
		{
			return Rules.at(Model->Abi.index);
		}
		// Whether the field is kept for none, or for roles among these.
		bool Shows(const FModelClass* Model, const FField& Field) const
		{
			const std::vector<uint8_t>& OfModel = Hidden.at(Model->Abi.index);
			return Field.Slot >= OfModel.size() || (OfModel.at(Field.Slot) == 0U);
		}
		[[nodiscard]] bool Holds(st_id Role) const
		{
			return Roles.contains(Role);
		}
		// The same by a role's external id ("base.group_system"), with nothing to look up.
		[[nodiscard]] bool HoldsNamed(std::string_view ExternalId) const
		{
			return RoleNames.contains(ExternalId);
		}
		void NameRoles(std::set<std::string, std::less<>> Names) noexcept
		{
			RoleNames = std::move(Names);
		}
		// The roles, with the ones those are built on.
		[[nodiscard]] const std::set<st_id>& RolesHeld() const noexcept
		{
			return Roles;
		}

		// `Place` is a model's place in the registry, `Perms` are st_perm bits.
		void Allow(uint32_t Place, uint8_t Perms)
		{
			AllowedPerms.at(Place) |= Perms;
		}
		void Forbid(uint32_t Place, uint8_t Perms)
		{
			ForbiddenPerms.at(Place) |= Perms;
		}
		void AddRule(uint32_t Place, const FRule& Rule)
		{
			Rules.at(Place).push_back(Rule);
			NarrowedPerms.at(Place) |= NumberAs<uint8_t>(Rule.Perms);
		}
		void Hide(const FModelClass* Model, const FField& Field)
		{
			std::vector<uint8_t>& OfModel = Hidden.at(Model->Abi.index);
			OfModel.resize(Model->Fields.size(), 0);
			OfModel.at(Field.Slot) = 1;
		}

	private:
		std::set<st_id> Roles;
		std::set<std::string, std::less<>> RoleNames{}; // the external ids of Roles
		// By a model's place in the registry.
		std::vector<uint8_t> AllowedPerms;
		std::vector<uint8_t> ForbiddenPerms;
		std::vector<uint8_t> NarrowedPerms;
		std::vector<std::vector<FRule>> Rules;
		std::vector<std::vector<uint8_t>> Hidden; // by field: 1 where it is kept for other roles; empty for a model with no such field
	};

	// What a copy of the access tables or the settings kept in memory was made from (FTablesNow says whether it still holds).
	struct FTablesSeen
	{
		uint64_t Generation = 0; // FSharedAccess::Generation when it was made
		std::string Noted{};     // IStore::ChangesNoted just before
		uint64_t Classes = 0;    // FRegistry::SerialNumber
	};

	// What one user may do, worked out once from the access tables (AccessPlan.cpp) and shared by the
	// user's environments until one of those tables changes.
	struct FAccessPlan
	{
		FTablesSeen MadeFrom{};
		st_id Partner = 0;              // the user's contact
		st_id Company = 0;              // the company they work for unless the context names another
		std::vector<st_id> Companies{}; // the companies they may work in
		int64_t LoginDays = 0;          // how long their login lasts unused: the fewest days a role of theirs says (0: none does)
		bool bDecidesAccess = false;    // whether a role of theirs may change who may do what
		bool bPublic = false;           // the public user, whom everybody not logged in works as (IsPublicUser)
		bool bOfRoles = false;          // made from the user's roles: they are there, and active or the public user
		// What the roles give that count in every company.
		std::shared_ptr<const FRights> Everywhere{};
		// Where a role of theirs counts in chosen companies only (res.groups.limit): what they hold in each company
		// there is. Empty when no role is limited, and then Everywhere is all there is to ask.
		std::map<st_id, std::shared_ptr<const FRights>> InCompany{};

		// Whether they may work in the company.
		[[nodiscard]] bool MayWorkIn(st_id Asked) const
		{
			return std::ranges::find(Companies, Asked) != Companies.end();
		}
		// What they hold in a company.
		[[nodiscard]] const FRights* RightsIn(st_id Asked) const
		{
			const auto Found = InCompany.find(Asked);
			return Found == InCompany.end() ? Everywhere.get() : Found->second.get();
		}
	};
	// What the environment's user may do (never asked for the system). Worked out under sudo on
	// first use, then kept until an access table changes. Hold what it gives while it is used: the next call may replace it.
	std::shared_ptr<const FAccessPlan> PlanOf(FEnv* Env);

} // namespace Strata::Core

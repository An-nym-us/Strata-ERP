// What one user may do, worked out once from the access tables and shared by their environments until one of those
// tables changes: the operations their roles allow and forbid on each model, the record rules that hold for them, the
// fields kept from them, and how long their login lasts. Access.cpp asks this and refuses.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/AccessParts.h"
#include "access/AccessPlan.h"
#include "access/KeptCopies.h"
#include "access/RoleRights.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Database.h"
#include "records/EnvParts.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The operations a row of ir.model.access or ir.rule is about.
		uint8_t BitsOf(const FRecordset& Row)
		{
			uint8_t Bits = 0;
			for (uint32_t Which = 0; Which < 4; ++Which)
			{
				if (Row.Get(Operations.at(Which).first).AsBool())
				{
					Bits |= NumberAs<uint8_t>(1U << Which);
				}
			}
			return Bits;
		}

		// The place in the registry of each model the tables name by its ir.model row.
		using FModelPlaces = std::map<st_id, uint32_t>;

		FModelPlaces PlacesOfModels(const FEnv* Env, const Strata::FEnv& SystemEnv)
		{
			FModelPlaces IndexOf;
			const FRecordset Models = Base::Search(SystemEnv["ir.model"], FDomain());
			for (uint32_t Index = 0; Index < Models.Num(); ++Index)
			{
				if (const FModelClass* Model = Env->ModelRegistry->Get(MakePermanentName(Models[Index].Get("model").AsStr())))
				{
					IndexOf[Models.Id(Index)] = Model->Abi.index;
				}
			}
			return IndexOf;
		}

		// Each declared rule by the external id of its ir.rule row.
		using FDeclaredRules = std::map<std::string, std::pair<const FModelClass*, const FRecordRuleDef*>>;

		FDeclaredRules DeclaredRules(const FRegistry& ModelRegistry)
		{
			FDeclaredRules Declared;
			for (const auto& Model : ModelRegistry.AllModels())
			{
				for (const FModelClass::FDeclaredRule& Rule : Model->RecordRules)
				{
					Declared[Rule.Id] = {Model.get(), Rule.Definition};
				}
			}
			return Declared;
		}

		// The external ids ("module.name") of a model's rows, by row: of every row, or of these only. Only those Ref can
		// find: one whose module has a dot is read as another module's.
		std::multimap<st_id, std::string> ExternalIdsOf(const Strata::FEnv& SystemEnv, const char* Model, const std::vector<st_id>* Rows = nullptr)
		{
			const FDomain Every{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}};
			const FRecordset Named = Base::Search(SystemEnv["ir.model.data"], (Rows != nullptr) ? FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "res_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*Rows)}} : Every);
			std::multimap<st_id, std::string> Out;
			for (uint32_t Index = 0; Index < Named.Num(); ++Index)
			{
				const std::string Module(Named[Index].Get("module").AsStr());
				if (!Strata::HasPart(Module, '.'))
				{
					Out.emplace(Named[Index].Get("res_id").AsInt(), Module + "." + std::string(Named[Index].Get("name").AsStr()));
				}
			}
			return Out;
		}

		// The external id of each ir.rule row.
		std::map<st_id, std::string> RuleNames(const Strata::FEnv& SystemEnv)
		{
			std::map<st_id, std::string> ExternalId;
			for (const auto& [Id, Name] : ExternalIdsOf(SystemEnv, "ir.rule"))
			{
				ExternalId[Id] = Name;
			}
			return ExternalId;
		}

		// The external ids of roles.
		std::set<std::string, std::less<>> RoleNamesOf(const Strata::FEnv& SystemEnv, const std::set<st_id>& Roles)
		{
			const std::vector<st_id> Ids(Roles.begin(), Roles.end());
			std::set<std::string, std::less<>> Out;
			for (auto& [Id, Name] : ExternalIdsOf(SystemEnv, "res.groups", &Ids))
			{
				Out.insert(std::move(Name));
			}
			return Out;
		}

		// Works out what some roles give together, from the tables: the operations, then the fields kept from them, then the rules.
		class FRightsMaker
		{
		public:
			// `InPlaceOf` must outlive it.
			FRightsMaker(FEnv* InEnv, const FModelPlaces& InPlaceOf, const std::vector<st_id>& Roles)
				: Env(InEnv), SystemEnv(&InEnv->SudoAbi), PlaceOf(InPlaceOf), Rights(std::make_shared<FRights>(InEnv->ModelRegistry->AllModels().size(), WithBases(SystemEnv, Roles)))
			{
				Rights->NameRoles(RoleNamesOf(SystemEnv, Rights->RolesHeld()));
				TakeWhatRolesSay(Roles);
				GiveWhatEverybodyHas();
				HideFields();
				AddRules();
			}
			FRightsMaker(const FRightsMaker&) = delete;
			FRightsMaker& operator=(const FRightsMaker&) = delete;
			FRightsMaker(FRightsMaker&&) = delete;
			FRightsMaker& operator=(FRightsMaker&&) = delete;
			~FRightsMaker() = default;
			[[nodiscard]] std::shared_ptr<const FRights> Made() const noexcept
			{
				return Rights;
			}

		private:
			void TakeWhatRolesSay(const std::vector<st_id>& Roles)
			{
				FRoleReader Reader(SystemEnv);
				for (const st_id Held : Roles)
				{
					const std::shared_ptr<const FRoleRights> OfRole = Reader.RightsOf(Held);
					AllowedItems.insert(OfRole->Allow.begin(), OfRole->Allow.end());
					ForbiddenItems.insert(OfRole->Forbid.begin(), OfRole->Forbid.end());
				}
				GiveEach(AllowedItems, [this](uint32_t Place, uint8_t Operation)
				{ Rights->Allow(Place, Operation); });
				GiveEach(ForbiddenItems, [this](uint32_t Place, uint8_t Operation)
				{ Rights->Forbid(Place, Operation); });
			}

			// Hands on the operations among these items, each with the place of its model; one on a model no app has is left out.
			template <class FGive>
			void GiveEach(const std::set<FItem>& Items, const FGive& Give) const
			{
				for (const FItem& Item : Items)
				{
					if (const auto Found = PlaceOf.find(Item.Target); Item.Operation && Found != PlaceOf.end())
					{
						Give(Found->second, Item.Operation);
					}
				}
			}

			// Rows with no role hold for every user. A model nobody is given anything on is the administrators': a row that only
			// forbids a role something, or takes back what a row gave it, gives nobody anything (736).
			void GiveWhatEverybodyHas()
			{
				const size_t Count = Env->ModelRegistry->AllModels().size();
				std::vector<uint8_t> bGiven(Count, 0);
				const FRecordset Rows = Base::Search(SystemEnv["ir.model.access"], ActiveAccessRows());
				for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
				{
					const FRecordset Row = Rows[Index];
					const auto Found = PlaceOf.find(Row.Get("model_id").AsInt());
					if (Found == PlaceOf.end())
					{
						continue;
					}
					bGiven.at(Found->second) = (bGiven.at(Found->second) != 0) || Row.Get("mode").AsStr() == "allow" ? uint8_t{1} : uint8_t{0};
					if (Row.Related("group_id").IsEmpty())
					{
						Rights->Allow(Found->second, BitsOf(Row)); // the table holds no such row that does anything but allow
					}
				}
				const FRecordset Settings = SystemEnv.Ref("base.group_system", false);
				if (!Settings.IsEmpty() && Rights->Holds(Settings.Id()))
				{
					for (uint32_t Place = 0; Place < Count; ++Place)
					{
						if (bGiven.at(Place) == 0U)
						{
							Rights->Allow(Place, ST_PERM_ALL);
						}
					}
				}
			}

			// The fields kept for some roles: hidden unless the user's roles pass the field's list.
			void HideFields()
			{
				for (const auto& Model : Env->ModelRegistry->AllModels())
				{
					for (const FField& Field : Model->Fields)
					{
						// untested (without "!Field.Groups.empty()"): a field kept for no roles is shown without the plan (FieldShown)
						if (!Field.Groups.empty() && !PassesRoles(SystemEnv, *Rights, Field.Groups))
						{
							Rights->Hide(Model.get(), Field);
						}
					}
				}
			}

			// The rules: each ir.rule row with what its app declared under the row's external id.
			void AddRules()
			{
				const FDeclaredRules Declared = DeclaredRules(*Env->ModelRegistry);
				std::set<std::string> WithRow;
				std::map<st_id, std::string> ExternalId = RuleNames(SystemEnv);
				const FRecordset Rows = Base::Search(SystemEnv["ir.rule"], FDomain());
				for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
				{
					const FRecordset Row = Rows[Index];
					const auto Found = PlaceOf.find(Row.Get("model_id").AsInt());
					if (Found == PlaceOf.end())
					{
						continue;
					}
					FRights::FRule Rule;
					Rule.Id = Row.Id();
					Rule.Perms = BitsOf(Row);
					const auto Known = Declared.find(ExternalId[Rule.Id]);
					if (Known != Declared.end() && Known->second.first->Abi.index == Found->second)
					{
						Rule.Definition = Known->second.second;
						WithRow.insert(Known->first);
					}
					for (const FRights::FRule::EHow How : WaysItHolds(Row))
					{
						Rule.How = How;
						Rights->AddRule(Found->second, Rule);
					}
				}
				for (const auto& [Id, Rule] : Declared)
				{ // what is declared in records may be known here before the rows of its rules: closed to everybody until they are there
					if (Rule.first->bFromRecords && !WithRow.contains(Id))
					{
						Rights->AddRule(Rule.first->Abi.index, FRights::FRule{.How = FRights::FRule::EHow::Global, .Perms = ST_PERM_ALL});
					}
				}
			}

			// How a rule holds for these roles: for everyone, switched on for one of them, forbidden to one of them, or not at all.
			[[nodiscard]] std::vector<FRights::FRule::EHow> WaysItHolds(const FRecordset& Row) const
			{
				std::vector<FRights::FRule::EHow> Ways;
				if (Row.Get("global").AsBool())
				{
					Ways.push_back(FRights::FRule::EHow::Global);
					return Ways;
				}
				if (AllowedItems.contains(FItem{.Target = Row.Id(), .Operation = 0}))
				{
					Ways.push_back(FRights::FRule::EHow::Allow);
				}
				if (ForbiddenItems.contains(FItem{.Target = Row.Id(), .Operation = 0}))
				{
					Ways.push_back(FRights::FRule::EHow::Forbid);
				}
				return Ways;
			}

			FEnv* Env;
			const Strata::FEnv SystemEnv;
			const FModelPlaces& PlaceOf;
			std::set<FItem> AllowedItems{}, ForbiddenItems{}; // what the roles say, all together
			std::shared_ptr<FRights> Rights;
		};

		// The fewest days a role of the user says their login lasts unused; 0 when none does.
		int64_t LoginDaysOf(const Strata::FEnv& SystemEnv, const std::set<st_id>& Roles)
		{
			const std::vector<st_id> Held(Roles.begin(), Roles.end());
			const FRecordset Says = Base::Search(SystemEnv["res.groups"], FDomain{{.Field = "session_days", .OperatorCode = ST_GT, .Value = FValue(int64_t{0})}, {.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Held)}}.OrderBy("session_days, id").Limit(1));
			return Says.IsEmpty() ? 0 : Says.Get("session_days").AsInt();
		}

		// What the user holds in each company, where a role of theirs counts in some only.
		void PlanCompanies(FEnv* Env, const Strata::FEnv& SystemEnv, const std::vector<st_id>& Held, const FRoleLimits& Limits, const FModelPlaces& PlaceOf, FAccessPlan* Plan)
		{
			std::map<std::vector<st_id>, std::shared_ptr<const FRights>> Known{{Limits.RolesCountingIn(Held, 0), Plan->Everywhere}};
			for (const st_id Company : Base::Search(SystemEnv["res.company"], FDomain().WithArchived()).Ids())
			{
				const std::vector<st_id> Roles = Limits.RolesCountingIn(Held, Company);
				std::shared_ptr<const FRights>& Rights = Known[Roles];
				Rights = Rights ? Rights : FRightsMaker(Env, PlaceOf, Roles).Made();
				Plan->InCompany[Company] = Rights;
			}
		}

		// Works a user's access out from the tables, under sudo: their own row, what their roles
		// allow and forbid, the access rows that hold for everyone, and the rules that hold for them.
		// A user that is gone or archived is allowed nothing; the public user alone is archived and has its role's rights.
		std::shared_ptr<FAccessPlan> BuildPlan(FEnv* Env)
		{
			// speed: about fifteen searches, and more per role held, each time an access table changes
			// and for each user; one pass over the few tables for all users at once would do.
			const Strata::FEnv SystemEnv(&Env->SudoAbi);
			auto Plan = std::make_shared<FAccessPlan>();
			Plan->Everywhere = std::make_shared<const FRights>(Env->ModelRegistry->AllModels().size(), std::set<st_id>()); // rights to nothing
			// The plan is everyone's who asks for this user: it must not depend on who asks first.
			const FContextScope Usual = SystemEnv.WithContext({{"active_test", true}});
			const st_id Uid = Env->Who.Uid;
			const FRecordset User = Uid > 0 ? SystemEnv["res.users"].Browse({Uid}).Exists() : SystemEnv["res.users"];
			// The public user is archived and still reads what its role allows (IsPublicUser).
			if (User.IsEmpty() || (!User.Get("active").AsBool() && !IsPublicUser(SystemEnv, User)))
			{
				return Plan;
			}
			Plan->Partner = User.Related("partner_id").IsEmpty() ? 0 : User.Related("partner_id").Id();
			Plan->Company = User.Related("company_id").IsEmpty() ? 0 : User.Related("company_id").Id();
			Plan->Companies = User.Related("company_ids").Ids();
			Plan->bPublic = IsPublicUser(SystemEnv, User);
			Plan->bOfRoles = true; // untested: without it has_group asks the database, which answers the same (HasGroup)
			if ((Plan->Company != 0) && !Plan->MayWorkIn(Plan->Company))
			{
				Plan->Companies.push_back(Plan->Company);
			}

			const FModelPlaces PlaceOf = PlacesOfModels(Env, SystemEnv);
			const std::vector<st_id> Held = User.Related("group_ids").Ids();
			const FRoleLimits Limits(User);
			Plan->Everywhere = FRightsMaker(Env, PlaceOf, Limits.RolesCountingIn(Held, 0)).Made();
			if (!Limits.IsEmpty())
			{
				PlanCompanies(Env, SystemEnv, Held, Limits, PlaceOf, Plan.get());
			}
			const std::set<st_id> Roles = WithBases(SystemEnv, Held); // wherever they count
			Plan->LoginDays = LoginDaysOf(SystemEnv, Roles);
			Plan->bDecidesAccess = DecidesAccess(SystemEnv, Roles);
			return Plan;
		}

		// The access tables are read again from storage: what this environment read of them before may be what changed.
		void ReadAccessAgain(FEnv* Env)
		{
			for (const auto& Cache : Env->Caches)
			{
				if (Cache && Cache->ModelClass->bAccessTable)
				{
					for (uint32_t Slot = 0; Slot < Cache->States.size(); ++Slot)
					{
						Cache->ForgetField(Slot);
					}
					std::fill(Cache->Gone.begin(), Cache->Gone.end(), uint8_t{0});
				}
			}
		}

	} // namespace

	// What others change meanwhile: what was changed is asked before the reading and after it, and a plan read across a commit is
	// not given to others, who may read where that commit has not come yet. What this transaction changes itself is noted before its first row is stored (NoteWritten), so that a plan which
	// has read any of it is never given to others.
	std::shared_ptr<const FAccessPlan> PlanOf(FEnv* Env)
	{
		FDatabase* OwningDatabase = Env->OwningDatabase;
		const FTablesNow Now(Env);
		if (Now.StillHolds(Env->Access.Plan().get()))
		{
			return Env->Access.Plan();
		}
		const FWatch Everything(Env); // the roles are read in the middle of any read, a compute method's too
		Env->Access.AskAgain();       // what the user may read is being settled anew
		if (!Env->Access.IsWritten())
		{
			if (const std::shared_ptr<const FAccessPlan> Known = OwningDatabase->Access.PlanOf(Env->Who.Uid); Now.StillHolds(Known.get()))
			{
				Env->Access.KeepPlan(Known);
				return Env->Access.Plan();
			}
		}
		// A guard that no way is known to reach (288, kept): the plan is built with reads as the system, and every place
		// that asks for a plan stops first while that is so (IsOperationAllowed, HasRecordRules and RuleTerms: bAsSystem;
		// CompanyOf: IsPlanning; the context's company: bAsSystem).
		if (Env->Access.IsPlanning())
		{
			throw FFault("a user's access was needed to work that same access out");
		}
		const FKnownAccess::FPlanning Planning(Env->Access);
		ReadAccessAgain(Env);
		std::shared_ptr<FAccessPlan> const Built = BuildPlan(Env);
		Built->MadeFrom = Now.Seen();
		Env->Access.KeepPlan(Built);
		if (Now.MayBeShared())
		{
			OwningDatabase->Access.KeepPlan(Env->Who.Uid, Env->Access.Plan());
		}
		return Env->Access.Plan();
	}
} // namespace Strata::Core

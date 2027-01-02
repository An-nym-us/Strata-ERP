// Which models apps follow by names given while the server runs (ir.follow): read once and shared by all environments until the
// list changes, on whichever server, as the big deletes under way are (RecordsOnTheirWayOut.cpp).
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "access/AccessPlan.h"
#include "access/KeptCopies.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/NamedChanges.h"
#include "storage/Store.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FFollowedNames
	{
		FFollowedNames(FTablesSeen Seen, size_t ModelCount)
			: MadeFrom(std::move(Seen)), Of(ModelCount)
		{
		}
		FFollowedNames(const FFollowedNames&) = delete;
		FFollowedNames& operator=(const FFollowedNames&) = delete;
		FFollowedNames(FFollowedNames&&) = delete;
		FFollowedNames& operator=(FFollowedNames&&) = delete;
		~FFollowedNames() = default;

		const FTablesSeen MadeFrom;
		std::vector<FNamedFollowers> Of; // by a model's place in the registry
	};

	namespace
	{
		// The list as it is stored. A model or a field no app has any more is nobody's to change.
		void ReadList(FEnv& Env, FFollowedNames& Names)
		{
			const FRegistry& Models = *Env.ModelRegistry;
			const std::string& Table = Models.TableOf("ir.follow");
			// access: none, who follows a model is asked at every change, whoever makes it, and shown to nobody
			for (const std::vector<FVal>& Row : Env.Store().Read(Table, Env.Store().Search(Table, {}, {}), {"model", "res_model", "field_names", "made", "deleted"}))
			{
				const FModelClass* const Model = Row.size() == 5 ? Models.Get(FindPermanentName(Row.at(1).Text())) : nullptr;
				if (Model == nullptr || Models.Get(FindPermanentName(Row.at(0).Text())) == nullptr)
				{
					continue;
				}
				FNamedFollowers::FFollower One{.Name = std::string(Row.at(0).Text()), .bMade = Row.at(3).IntValue != 0, .bDeleted = Row.at(4).IntValue != 0};
				for (const std::string& Name : Split(Row.at(2).Text(), ','))
				{
					for (const FField& Field : Model->Fields)
					{
						if (Field.MayBeFollowed() && (NameToText(Field.Name) == Name || (Name == "*" && !Field.Computed())))
						{
							One.Slots.insert(Field.Slot);
						}
					}
				}
				FNamedFollowers& Of = Names.Of.at(Model->Abi.index);
				Of.Slots.insert(One.Slots.begin(), One.Slots.end());
				Of.All.push_back(std::move(One));
			}
		}

		const FFollowedNames& NamesOf(FEnv& Env)
		{
			const FTablesNow Now(&Env);
			if (Now.StillHolds(Env.Access.Followed().get())) // untested (never so): they are then read again, which is only slower
			{
				return *Env.Access.Followed();
			}
			if (!Env.Access.IsWritten()) // untested (never so): they are then read again, which is only slower
			{
				if (const std::shared_ptr<const FFollowedNames> Known = Env.OwningDatabase->Access.Followed(); Now.StillHolds(Known.get())) // untested (never so): reading them again gives the same, only later
				{
					Env.Access.KeepFollowed(Known);
					return *Env.Access.Followed();
				}
			}
			const auto Built = std::make_shared<FFollowedNames>(Now.Seen(), Env.ModelRegistry->AllModels().size());
			ReadList(Env, *Built);
			Env.Access.KeepFollowed(Built);
			if (Now.MayBeShared()) // untested (always so; never so): others would take up what is not saved yet, and only for as long as it is not
			{
				Env.OwningDatabase->Access.KeepFollowed(Built); // untested: without it everyone reads them for themselves, which only takes longer
			}
			return *Env.Access.Followed();
		}
	} // namespace

	const FNamedFollowers* FollowersOf(FEnv* Env, const FModelClass* Model)
	{
		const FNamedFollowers& Of = NamesOf(RequirePointed(Env)).Of.at(Model->Abi.index);
		return Of.All.empty() ? nullptr : &Of;
	}

} // namespace Strata::Core

// What is asked of the user before the engine works as the system: that they may read, or change, every record a step works on
// and every one its values name. Inside one step each record is asked for when it is first met and once more at its end.
#include "StockEngineParts.h"
#include "Strata/Base.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	namespace
	{
		[[noreturn]] void RefuseOutOfReach()
		{
			throw FAccessError(LOCTEXT("OutOfReach", "This step works on records that do not exist, or that you may not read."));
		}
		thread_local FAskingOnce* GRemembering = nullptr;
	} // namespace
	FAskingOnce::FAskingOnce(const FEnv& UserEnv)
		: User(UserEnv.Uid()), Before(GRemembering)
	{
		if (Before == nullptr || Before->User != User) // inside another of the same person it is that one that remembers
		{
			GRemembering = this;
		}
	}
	FAskingOnce::~FAskingOnce()
	{
		GRemembering = Before;
	}
	FAskingOnce* FAskingOnce::Of(const FRecordset& Records)
	{
		return GRemembering != nullptr && !Records.IsSudo() && Records.Env().Uid() == GRemembering->User ? GRemembering : nullptr;
	}
	bool FAskingOnce::AreThere(const FRecordset& Records)
	{
		std::set<st_id>* const Found = GRemembering == nullptr ? nullptr : &GRemembering->There[std::string(Records.Model())];
		const FRecordset New = Records.Filtered([&](const FRecordset& One)
		{ return Found == nullptr || !Found->contains(One.Id()); });
		if (New.Exists().Num() < New.Num())
		{
			return false;
		}
		if (const std::vector<st_id> Ids = New.Ids(); Found != nullptr)
		{
			Found->insert(Ids.begin(), Ids.end());
		}
		return true;
	}
	FRecordset FAskingOnce::NotAsked(const FRecordset& Records) const
	{
		const auto Known = Seen.find(Records.Model());
		return Known == Seen.end() ? Records : Records.Filtered([&](const FRecordset& One)
		{ return !Known->second.contains(One.Id()); });
	}
	void FAskingOnce::Note(const FRecordset& Records)
	{
		const std::vector<st_id> Ids = Records.Ids();
		Seen[std::string(Records.Model())].insert(Ids.begin(), Ids.end());
	}
	void FAskingOnce::AskAgain(const FEnv& UserEnv)
	{
		if (GRemembering != this)
		{
			return; // the one around it asks
		}
		for (const auto& [Model, Ids] : std::exchange(Seen, {}))
		{
			const FRecordset Records = UserEnv[Model].Browse(std::vector<st_id>(Ids.begin(), Ids.end()));
			const FRecordset Hidden = Records - Records.Seen();
			if (!Hidden.IsEmpty() && !Hidden.Sudo().Exists().IsEmpty()) // what the step itself deleted is no more to be seen
			{
				RefuseOutOfReach();
			}
		}
	}

	void RequireSeen(const FRecordset& Records)
	{
		FAskingOnce* const Asking = FAskingOnce::Of(Records);
		const FRecordset New = Asking == nullptr ? Records : Asking->NotAsked(Records);
		if (!(New - New.Seen()).IsEmpty())
		{
			RefuseOutOfReach();
		}
		if (Asking != nullptr && !New.IsEmpty())
		{
			Asking->Note(New);
		}
	}
	namespace
	{
		// The records a value written to a link names: one, a list, or those Odoo's commands link, take out, set, change
		// or delete (a record a command makes is asked by its own model's create).
		std::vector<st_id> IdsNamedBy(const FValue& Value)
		{
			std::vector<st_id> Given;
			if (Value.Raw.type == ST_COMMANDS)
			{
				for (const st_command& Command : Detail::CommandsIn(Value.Raw))
				{
					if (Command.op == ST_CMD_SET)
					{
						const auto Listed = Detail::ListOf(Command.ids, Command.n);
						Given.insert(Given.end(), Listed.begin(), Listed.end());
					}
					else if (Command.op != ST_CMD_CREATE && Command.op != ST_CMD_CLEAR)
					{
						Given.push_back(Command.id);
					}
				}
				return Given;
			}
			for (uint32_t Index = 0; Index < Value.Count(); ++Index)
			{
				Given.push_back(Value.IdAt(Index));
			}
			if (!Value.IsIds() && !Value.IsNull())
			{
				Given.push_back(Value.AsInt());
			}
			return Given;
		}
	} // namespace

	// review: the links to ask about are lists kept by hand: each against all the links its model has, other apps' included
	void RequireGivenSeen(const FEnv& UserEnv, const FVals& Vals, TListView<const std::pair<std::string_view, std::string_view>> Links)
	{
		RequireGivenSeen(UserEnv, std::vector<FVals>{Vals}, Links);
	}
	void RequireGivenSeen(const FEnv& UserEnv, const std::vector<FVals>& Rows, TListView<const std::pair<std::string_view, std::string_view>> Links)
	{
		for (const auto& Link : Links)
		{
			const std::string_view Field = Link.first;
			const std::string_view Model = Link.second;
			std::set<st_id> Named;
			for (const FVals& Vals : Rows)
			{
				const std::vector<st_id> Ids = IdsNamedBy(Vals.Has(Field) ? Vals.Get(Field) : FValue());
				Named.insert(Ids.begin(), Ids.end());
			}
			if (Named.empty())
			{
				continue;
			}
			const std::vector<st_id> Given(Named.begin(), Named.end());
			const FRecordset Seen = UserEnv[Model].Browse(Given);
			if (UserEnv.IsSudo() && !FAskingOnce::AreThere(Seen)) // of a person RequireSeen finds it out: what is not there is not theirs to see
			{
				RefuseOutOfReach();
			}
			Model == "stock.move" ? RequirePlacesSeen(Seen) : RequireSeen(Seen);
		}
	}
	void TakeStartingLinks(const FRecordset& Model, FVals& Vals, TListView<const std::pair<std::string_view, std::string_view>> Links)
	{
		for (const auto& Link : Links)
		{
			const std::string_view Field = Link.first;
			if (Vals.Has(Field) || Model.Env().Context("default_" + std::string(Field)).IsNull())
			{
				continue;
			}
			const FVals Start = Base::DefaultGet(Model); // which leaves out what the person may not fill in
			if (Start.Has(Field))
			{
				Vals.Set(Field, Start.Get(Field));
			}
		}
		RequireGivenSeen(Model.Env(), Vals, Links);
	}
	void RequirePlacesSeen(const FRecordset& Records)
	{
		RequireSeen(Records);
		for (const std::string_view Link : {"picking_id", "location_id", "location_dest_id"})
		{
			RequireSeen(AllLinked(Records, Link));
		}
	}
	void RequireMayChange(const FRecordset& Records)
	{
		RequireSeen(Records);
		if (!Records.IsEmpty())
		{
			Records.CheckAccess(EPerm::Write);
		}
	}
	void RequireMayChangeMoves(const FRecordset& Moves)
	{
		RequireMayChange(Moves); // untested (without it): the engine writes moves as the user, who is refused there too, only later
		Moves.Env()["stock.move.line"].CheckAccess(EPerm::Write);
	}
	void RequireMayChangeTransfers(const FRecordset& Transfers)
	{
		RequireMayChange(Transfers);
		RequireMayChangeMoves(AllLinked(Transfers, "move_ids"));
	}
	FRecordset AllLinked(const FRecordset& Records, std::string_view Link)
	{
		const FRecordset All = Records.Sudo().Mapped(Link);
		return Records.Env()[All.Model()].Browse(All.Ids());
	}
} // namespace StockEngine

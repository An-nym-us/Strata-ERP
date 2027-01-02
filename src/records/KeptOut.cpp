// Records of a form being filled in, on their way to the table (KeptOut.h). A draft is held to no rule of its table: a rule is
// for what is saved, and saving asks them all. The table's own rules stay as they are and are never passed by: a value one of
// them refuses is left out of the statement, or stands empty in a new row, and the environment keeps what was typed.
// review: the one way a value goes round a rule. It never reaches the table, only the reads of this environment, only while
// FEnv::bDraft is set, and all of it is taken back before the form is answered (FormChanged); FEnv::Commit refuses meanwhile.
#include "records/EnvParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "records/KeptOut.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace Strata::Core
{

	void FKeptOut::Keep(uint32_t Model, st_id Id, const FRow& Values, bool bWhole, uint32_t Savepoint)
	{
		if (bWhole || !Values.empty())
		{
			Records[{Model, Id}].push_back({.Values = Values, .bWhole = bWhole, .Savepoint = Savepoint});
		}
	}

	void FKeptOut::Change(uint32_t Model, st_id Id, const FRow& Values, uint32_t Savepoint)
	{
		const auto Found = Records.find({Model, Id});
		if (Found == Records.end())
		{
			return;
		}
		FRow Newer;
		std::ranges::copy_if(Values, std::back_inserter(Newer), [&](const auto& One)
		{
			return std::ranges::any_of(Found->second, [&](const FKept& Kept)
			{ return Kept.bWhole || std::ranges::find(Kept.Values, One.first, &FRow::value_type::first) != Kept.Values.end(); });
		});
		Keep(Model, Id, Newer, false, Savepoint);
	}

	void FKeptOut::ForgetSince(uint32_t Savepoint)
	{
		for (auto& [Record, List] : Records)
		{
			std::erase_if(List, [&](const FKept& One) noexcept
			{ return One.Savepoint >= Savepoint; });
		}
		std::erase_if(Records, [](const auto& One)
		{ return One.second.empty(); }); // untested: a record nothing is kept of only takes room
	}

	void FKeptOut::LayOver(uint32_t Model, const std::vector<st_id>& Ids, const std::vector<std::string>& Columns, std::vector<std::vector<FVal>>& Rows) const
	{
		for (size_t Index = 0; !Records.empty() && Index < Ids.size(); ++Index)
		{
			const auto Found = Records.find({Model, Ids.at(Index)});
			if (Found == Records.end())
			{
				continue;
			}
			if (Rows.at(Index).empty() && std::ranges::any_of(Found->second, &FKept::bWhole))
			{
				Rows.at(Index).resize(Columns.size());
			}
			for (const FKept& Kept : Found->second)
			{
				for (const auto& [Column, Value] : Kept.Values)
				{
					const auto Place = std::ranges::find(Columns, Column);
					if (Place != Columns.end() && !Rows.at(Index).empty())
					{
						Rows.at(Index).at(NumberAs<size_t>(Place - Columns.begin())) = Value;
					}
				}
			}
		}
	}

	namespace
	{

		using FRule = FModelClass::FRule;

		// Sends a statement and gives the rule of the model that refused it, null when none did: a refused one ends no more
		// than itself.
		// speed: a savepoint and its end, two statements more for each change of a draft whose model has rules.
		const FRule* RefusedBy(FEnv* Env, const FModelClass* Model, const std::function<void()>& Send)
		{
			const uint32_t Mark = Env->Transaction.SetSavepoint();
			try
			{
				Send();
			}
			catch (const FStoreRefusal& Refusal)
			{
				const auto Rule = std::ranges::find(Model->Rules, Refusal.Rule, [](const FRule& One) noexcept -> const std::string&
				{ return One.Store.Name; });
				if (Rule == Model->Rules.end())
				{
					throw; // a clash, or a link to nothing: not what this is for
				}
				const std::string Name = Env->Transaction.CloseSavepoint(Mark);
				Env->Transaction.RollbackTo(Name);
				Env->Transaction.Release(Name); // untested: one left set costs the database a little until the form is answered
				return &*Rule;
			}
			Env->Transaction.Release(Env->Transaction.CloseSavepoint(Mark)); // untested: as above
			return nullptr;
		}

		void AddColumns(const std::vector<FStoreTerm>& Terms, std::vector<std::string>& Columns)
		{
			for (const FStoreTerm& Term : Terms)
			{
				Columns.push_back(Term.Column);
				AddColumns(Term.Parts, Columns);
			}
		}

		// The columns a rule looks at.
		std::vector<std::string> ColumnsOf(const FRule& Rule)
		{
			std::vector<std::string> Columns = Rule.Store.Columns;
			AddColumns(Rule.Store.Check, Columns);
			return Columns;
		}

		// What to leave empty in a new row for a rule to let it in: a condition on a value that is not there holds, and so do
		// two rows not both filled. Of a rule against twins one column is enough, best one that puts the record in no list.
		std::vector<std::string> ColumnsToEmpty(const FModelClass* Model, const FRule& Rule, bool bAgain)
		{
			std::vector<std::string> Columns = ColumnsOf(Rule);
			if (bAgain || Rule.Store.Columns.empty())
			{
				return Columns;
			}
			const auto IsInList = [&](const std::string& Column)
			{
				return std::ranges::any_of(Model->Fields, [&](const FField& Field) noexcept
				{ return Field.Column == Column && !Field.Watchers.empty(); });
			};
			const auto Best = std::ranges::find_if_not(Columns, IsInList);
			Columns = std::vector<std::string>{Best == Columns.end() ? Columns.front() : *Best};
			return Columns;
		}

		bool Names(const std::vector<std::string>& Columns, const std::string& Column)
		{
			return std::ranges::find(Columns, Column) != Columns.end();
		}

	} // namespace

	void InsertDraft(FEnv* InEnv, const FModelClass* Model, st_id Id, const FRow& Values)
	{
		FEnv& Env = RequirePointed(InEnv);
		IStore& Store = Env.StoreToChange();
		FRow Sent = Values;
		std::map<const FRule*, int> Refusals;
		const auto Send = [&]
		{ Store.InsertAt(Model->Table, Id, Sent); };
		if (Model->Rules.empty()) // untested (never so): only the time a savepoint takes
		{
			Send();
			return;
		}
		// review: a rule that asks for a value that is not there, and nothing else, or one that counts "none" as a value, lets no
		// row with empty columns in either: the record then stays in this environment alone. Searches do not find it, and
		// on PostgreSQL no line can link to it. No model of the shipped apps has such a rule.
		while (const FRule* const Rule = RefusedBy(&Env, Model, Send))
		{
			const int Before = Refusals[Rule]++;
			if (Before == 2)
			{
				Env.KeptOut.Keep(Model->Abi.index, Id, Values, true, Env.Transaction.LatestSavepoint());
				return;
			}
			for (const std::string& Column : ColumnsToEmpty(Model, *Rule, Before == 1))
			{
				std::ranges::for_each(Sent, [&](auto& One)
				{ One.second = One.first == Column ? FVal() : One.second; });
			}
		}
		FRow Emptied;
		for (size_t Place = 0; Place < Sent.size(); ++Place)
		{
			if (Sent.at(Place).second.IsNull() && !Values.at(Place).second.IsNull())
			{
				Emptied.push_back(Values.at(Place));
			}
		}
		Env.KeptOut.Keep(Model->Abi.index, Id, Emptied, false, Env.Transaction.LatestSavepoint());
	}

	void ChangeRows(FEnv* InEnv, const FModelClass* Model, const std::vector<st_id>& Ids, const FRow& Values)
	{
		FEnv& Env = RequirePointed(InEnv);
		CountWritten(Ids.size(), Values);
		IStore& Store = Env.StoreToChange(Model, Ids);
		if (!Env.bDraft || Model->Rules.empty()) // untested (without "Model->Rules.empty()"): only the time a savepoint takes
		{
			Store.Update(Model->Table, Ids, Values);
			NoteKept(Env, Model, Ids);
			return;
		}
		FRow Sent = Values;
		FRow Refused;
		while (!Sent.empty())
		{
			const FRule* const Rule = RefusedBy(&Env, Model, [&]
			{ Store.Update(Model->Table, Ids, Sent); });
			if (Rule == nullptr)
			{
				break;
			}
			// What the rows have met the rule until now: without the columns it looks at, the change leaves it met. One that
			// is refused all the same ends this too, with nothing sent.
			const std::vector<std::string> Columns = ColumnsOf(*Rule);
			const auto Leaves = [&](const auto& One)
			{ return Names(Columns, One.first); };
			const bool bNamed = std::ranges::any_of(Sent, Leaves);
			std::ranges::copy_if(Sent, std::back_inserter(Refused), [&](const auto& One)
			{ return !bNamed || Leaves(One); });
			std::erase_if(Sent, [&](const auto& One)
			{ return !bNamed || Leaves(One); });
		}
		const uint32_t Savepoint = Env.Transaction.LatestSavepoint();
		for (const st_id Id : Ids)
		{
			Env.KeptOut.Change(Model->Abi.index, Id, Sent, Savepoint);
			Env.KeptOut.Keep(Model->Abi.index, Id, Refused, false, Savepoint);
		}
	}

	void LayKeptOver(const FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids, const std::vector<std::string>& Columns, std::vector<std::vector<FVal>>& Rows)
	{
		if (Env->bDraft) // untested (always so): nothing is kept but by a draft, and it is all forgotten with it; the second guard
		{
			Env->KeptOut.LayOver(Model->Abi.index, Ids, Columns, Rows);
		}
	}

} // namespace Strata::Core

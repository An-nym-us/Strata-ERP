// A delete of very many records (ir.deletion): marking them, which hides them from everybody at once, and the job that
// removes them one lot after another, each lot saved, until none is left or a lot is refused.
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include "jobs/Jobs.h"
#include "models/Registry.h"
#include "records/EnvParts.h"
#include <base/models/ir_deletion.h>
#include <base/models/ir_job.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Strata
{
	namespace
	{

		// The marks of a deletion, in the order they were made.
		FDomain MarksOf(const FRecordset& Deletion, st_id After = 0)
		{
			return FDomain{{.Field = "deletion_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Deletion.Id())}, {.Field = "id", .OperatorCode = ST_GT, .Value = After}}.OrderBy("id");
		}

		// The lots of one deletion, removed one after another. A lot is as many records as an unlink deletes in one go.
		class FLots
		{
		public:
			// `InWork`: the job's own environment, as the person who asked for the delete.
			FLots(const FEnv& InWork, const FRecordset& InDeletion)
				: Work(InWork), Deletion(InDeletion), Marks(InDeletion.Env()["ir.deletion.record"]), Records(InWork[InDeletion.Get("res_model").AsStr()])
			{
			}

			// Each lot is saved before the next begins, and the job says how far it is: there it stops when it is asked to, or
			// when the server has to go, and the next run goes on with what is still marked.
			void RemoveAll()
			{
				const int64_t Total = Deletion.Get("total_count").AsInt();
				int64_t Done = Total - Base::SearchCount(Marks, MarksOf(Deletion));
				Base::NoteProgress(Work, Done, Total);
				while (const int64_t Removed = RemoveNextLot())
				{
					Work.Commit();
					Done += Removed;
					Base::NoteProgress(Work, Done, Total);
				}
				Base::Unlink(Deletion);
			}

		private:
			// How many marks it took care of; 0: none is left.
			int64_t RemoveNextLot()
			{
				const FRecordset Lot = Base::Search(Marks, MarksOf(Deletion, LastMark).Limit(NumberAs<uint32_t>(Work.Setting("delete_at_once").AsInt())));
				std::vector<st_id> Ids;
				for (const FRecordset&& Mark : Lot)
				{
					Ids.push_back(Mark.Get("res_id").AsInt());
					LastMark = Mark.Id(); // untested: the marks before it are gone, and only looked through again by the database
				}
				DeleteRecords(Ids);
				Base::Unlink(Lot);
				return Lot.Num();
			}

			// As an unlink of so many deletes them: the apps' own versions, which look at the records as they are now and do what
			// goes with it in the same save; the rights and rules of whoever asked; what points at them, and what goes with them.
			// A refusal here ends the job for good (NoteNoUse) and what it had not removed shows again (Jobs.cpp); only a
			// fault and what another try may not meet (somebody else at the same records) are tried again, with the records still hidden
			void DeleteRecords(const std::vector<st_id>& Ids)
			{
				// What went with another record since it was marked is gone already.
				const FRecordset There = Records.Browse(Records.Browse(Ids.data(), NumberAs<uint32_t>(Ids.size())).Sudo().Exists().Ids());
				if (There.IsEmpty())
				{ // the apps' versions are not run for nothing
					return;
				}
				try
				{
					Base::Unlink(There);
				}
				catch (const FError& Refusal)
				{
					// untested (without "Core::MayPassNextTime(Refusal.what())"): a deadlock with somebody else's save, which no test can place
					if (Detail::IsFault(&Refusal) || Core::MayPassNextTime(Refusal.what()))
					{
						throw;
					}
					Core::Jobs::NoteNoUse();
					throw FError(FLocText::Format(NSLOCTEXT("Base", "DeletionRefused", "{0}. What was not deleted yet is there again."), std::string(Refusal.what())));
				}
			}

			FEnv Work;
			FRecordset Deletion;
			FRecordset Marks;
			FRecordset Records;
			st_id LastMark = 0;
		};

	} // namespace

	FRecordset FIrDeletion::Begin_Implementation(FRecordset Records)
	{
		Core::FEnv& Owning = RequirePointed(Core::Owner(Env().Raw()));
		const Core::FModelClass* Model = Core::ClassOf(Records);
		const FEnv System = Env().Sudo();
		const FRecordset Deletion = Base::Create(System["ir.deletion"], System.Vals({{"res_model", Model->NameText}, {"total_count", static_cast<int64_t>(Records.Num())}}));
		const Core::IStore::FInsertHint Certain{.bCertain = true, .Links = {Core::ClassOf(Deletion)->Table}};
		const std::string& MarksTable = Core::ClassOf(System["ir.deletion.record"])->Table;
		Core::IStore& Store = Owning.StoreToChange();
		for (uint32_t Index = 0; Index < Records.Num(); ++Index)
		{ // straight to storage, which sends them many at a time: there may be millions
			Store.Insert(MarksTable, Core::FRow{{"deletion_id", Core::FVal::From(FValue::Ref(Deletion.Id()).Raw)}, {"res_id", Core::FVal::OfInt(Records.Id(Index))}}, Certain);
		}
		const std::string Title = FLocText::Format(NSLOCTEXT("Base", "JobDeletingRecords", "Deleting {0} records: {1}"), std::to_string(Records.Num()), Core::DeclaredText(Model, "model", Model->Description));
		const FRecordset Job = Base::Later(Browse({Deletion.Id()}), "_remove_in_steps", Title);
		Base::Write(Deletion, System.Vals({{"job_id", FValue::Ref(Job.Id())}}));
		Base::Write(Job.Sudo(), System.Vals({{"saves_as_it_goes", true}}));
		return Job;
	}

	void FIrDeletion::RemoveInSteps_Implementation()
	{
		Core::Owner(Env().Raw())->bRemovesInSteps = true; // the job's own environment, which ends with it
		const FRecordset Deletion = Sudo().Exists();
		if (Deletion.IsEmpty())
		{ // it failed for good before, and somebody has the job tried again
			Core::Jobs::NoteNoUse();
			throw FError(NSLOCTEXT("Base", "DeletionOver", "What was left of this delete is there again: pick the records anew."));
		}
		FLots(Env(), Deletion).RemoveAll();
	}

	namespace
	{
		// So many of the deletion's marks go, and the records they named are there again if they are still stored. False: none was left.
		bool ForgetSomeMarks(Core::FEnv& Env, const FRecordset& Deletion)
		{
			const std::string& MarksTable = Core::ClassOf(Deletion.Env()["ir.deletion.record"])->Table;
			Core::FStoreTerm Its;
			Its.Column = "deletion_id";
			Its.OperatorCode = ST_EQ;
			Its.Value = Core::FVal::From(FValue::Ref(Deletion.Id()).Raw);
			Core::FStorePage Page;
			Page.Limit = NumberAs<uint32_t>(Deletion.Env().Setting("delete_at_once").AsInt()); // untested: all at once only takes more memory
			std::vector<st_id> Marks;
			std::vector<st_id> Ids;
			std::vector<std::vector<Core::FVal>> Rows;
			// access: none, the marks of a deletion, which only code under sudo may delete
			Env.Store().SearchRead(MarksTable, {Its}, Page, {"res_id"}, Marks, Rows);
			if (Marks.empty())
			{
				return false;
			}
			Ids.reserve(Rows.size());
			for (const std::vector<Core::FVal>& Row : Rows)
			{
				Ids.push_back(Row.at(0).IntValue);
			}
			Env.StoreToChange().Remove(MarksTable, Marks);
			if (const Core::FModelClass* const Model = Env.ModelRegistry->Get(Core::FindPermanentName(Deletion.Get("res_model").AsStr()))) // none: its app has left, and its records with it
			{
				Core::NoteBackAgain(&Env, Model, Ids);
			}
			return true;
		}
	} // namespace

	bool FIrDeletion::ForgetMarks_Implementation(FSuper Super)
	{
		for (const FRecordset& Deletion : *this)
		{
			while (ForgetSomeMarks(RequirePointed(Core::Owner(Env().Raw())), Deletion))
			{
			}
		}
		return Super();
	}

} // namespace Strata

// A delete of very many records that is under way: the records are marked here, gone for everybody from that moment,
// and a background job removes them so many at a time, each lot saved (src/jobs/DeletionSteps.cpp).
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// One big delete that is not over yet. A row that is deleted takes its marks with it: what it had not removed is there
	// again. Only the server writes these.
	struct FIrDeletion : TModel<FIrDeletion>
	{
		STRATA_MODEL_CLASS(FIrDeletion)
		static constexpr auto _name = "ir.deletion";
		static constexpr auto _description = "Deletion in Steps";
		static constexpr auto _rec_name = "res_model";
		static constexpr bool _by_code = true;

		FChar ResModel = Char("res_model").String("Model").Required().Readonly();
		// The job goes when whoever started it does, or a week after it was stopped: the delete ends there, and what is left stays.
		FMany2one JobId = Many2one("job_id", "ir.job").String("Job").Index().OnDelete(Cascade).Readonly();
		FInteger TotalCount = Integer("total_count").String("Records").Default(0).Readonly();

		// Marks these records, which whoever asks may delete, and plans the job that removes them. Gives that job.
		STRATA_METHOD("_begin", Begin)
		FRecordset Begin_Implementation(FRecordset Records); // src/jobs/DeletionSteps.cpp
		// The job: removes what is still marked, one lot after another, and this row at the end.
		STRATA_METHOD("_remove_in_steps", RemoveInSteps)
		void RemoveInSteps_Implementation(); // src/jobs/DeletionSteps.cpp
		// Its marks go first, straight from storage and so many at a time: there may be millions.
		STRATA_METHOD("unlink", ForgetMarks)
		bool ForgetMarks_Implementation(FSuper Super); // src/jobs/DeletionSteps.cpp
	};

	// One record on its way out. A search leaves it out by looking here (Core::NotOnTheirWayOut).
	struct FIrDeletionRecord : TModel<FIrDeletionRecord>
	{
		STRATA_MODEL_CLASS(FIrDeletionRecord)
		static constexpr auto _name = "ir.deletion.record";
		static constexpr auto _description = "Record on its Way Out";
		static constexpr auto _rec_name = "res_id";
		static constexpr bool _by_code = true;
		static constexpr bool _log_access = false;

		FMany2one DeletionId = Many2one("deletion_id", "ir.deletion").String("Deletion").Required().Index().OnDelete(Cascade);
		FInteger ResId = Integer("res_id").String("Record ID").Required().Index();
	};

} // namespace Strata

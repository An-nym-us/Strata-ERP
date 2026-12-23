// Saving what an import has read (RecordSaver.h): as many records in one step as the database likes, one by one after an error.
#include "exchange/RecordSaver.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	// Some records in one step: an error goes on to the caller and leaves nothing behind.
	void FRecordSaver::Save(const std::vector<const FParsed*>& Some)
	{
		const Strata::FEnv Work(Env->Raw());
		const FRecordset All = Work[std::string_view(Model->NameText)];
		std::vector<st_id> Done;
		uint32_t New = 0;
		Work.Atomic([&]
		{
			std::vector<FVals> Fresh;
			std::vector<const FParsed*> Of;
			for (const FParsed* One : Some)
			{
				if (One->Update)
				{
					Base::Write(All.Browse({One->Update}), Values(Model, One->Values));
					Done.push_back(One->Update);
				}
				else
				{
					Fresh.push_back(Values(Model, One->Values));
					Of.push_back(One);
				}
			}
			const FRecordset Made = All.CreateMany(Fresh);
			New = Made.Num();
			for (uint32_t Index = 0; Index < New; ++Index)
			{
				Done.push_back(Made.Id(Index));
				if (!Of[Index]->NewExternalId.empty())
				{
					FIrModelData::Assign(Work.Sudo(), Of[Index]->NewExternalId, Made[Index]);
				}
			}
		});
		Saved.Ids.insert(Saved.Ids.end(), Done.begin(), Done.end());
		Saved.Created += New;
		Saved.Updated += Done.size() - New;
	}

	// Clashes are no fault of a line, which would stay out for good: they go on to the caller, and the whole import is done again
	// from its reading on, on what is stored now (DoAgainOnClash). Saved line by line after one, what was decided from records
	// read before would be written over what somebody else made of them, without a word.
	void FRecordSaver::SaveOrFindBad(const std::vector<const FParsed*>& Some)
	{
		try
		{
			Save(Some);
		}
		catch (const FError& Refusal)
		{ // one of them cannot be saved: each by itself then, to know which
			if (IsClash(Refusal.what()))
			{
				throw;
			}
			for (const FParsed* One : Some)
			{
				try
				{
					Save({One});
				}
				catch (const FError& Exception)
				{
					if (IsClash(Exception.what()))
					{
						throw;
					}
					Problems.AddRemark(One->Row, -1, Exception.what());
					Problems.MarkFailed(One->Row);
				}
			}
		}
	}

	FSaved FRecordSaver::SaveAll(const std::vector<FParsed>& Parsed, size_t Lines, const FProgress& Progress)
	{
		constexpr size_t Batch = 500;
		std::vector<const FParsed*> Waiting;
		for (const FParsed& One : Parsed)
		{
			if (One.bGood)
			{
				Waiting.push_back(&One);
			}
			// untested: how many are saved in one step changes only how long it takes
			if (Waiting.size() == Batch || (&One == &Parsed.back() && !Waiting.empty()))
			{
				SaveOrFindBad(Waiting);
				Waiting.clear();
				if (Progress)
				{
					Progress(static_cast<int64_t>(One.Row) + 1, static_cast<int64_t>(Lines));
				}
			}
		}
		return std::move(Saved);
	}

} // namespace Strata::Server::Exchange

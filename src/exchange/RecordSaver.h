// Saving the records an import has read, many at once, and finding out which of them cannot be saved.
#pragma once

#include "exchange/ImportParts.h"

namespace Strata::Server::Exchange
{

	struct FSaved
	{
		std::vector<st_id> Ids{};
		size_t Created = 0, Updated = 0;
	};

	class FRecordSaver
	{
	public:
		FRecordSaver(Core::FEnv* InEnv, Core::FModelClass* InModel, const FValuesOf& InValues, FImportProblems& InProblems) noexcept
			: Env(InEnv), Model(InModel), Values(InValues), Problems(InProblems)
		{
		}
		FRecordSaver(const FRecordSaver&) = delete;
		FRecordSaver& operator=(const FRecordSaver&) = delete;
		FRecordSaver(FRecordSaver&&) = delete;
		FRecordSaver& operator=(FRecordSaver&&) = delete;
		~FRecordSaver() = default;

		// Saves those that are good, and says after each step how many of the `Lines` there are lie behind it. What cannot be
		// saved is among the problems.
		FSaved SaveAll(const std::vector<FParsed>& Parsed, size_t Lines, const FProgress& Progress);

	private:
		Core::FEnv* const Env;
		Core::FModelClass* const Model;
		const FValuesOf& Values;
		FImportProblems& Problems;
		FSaved Saved{};

		void Save(const std::vector<const FParsed*>& Some);
		void SaveOrFindBad(const std::vector<const FParsed*>& Some);
	};

} // namespace Strata::Server::Exchange

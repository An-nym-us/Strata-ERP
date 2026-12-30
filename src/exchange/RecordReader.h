// Reading the rows of an import as records, with the lines of their lists, before anything is saved.
#pragma once

#include "exchange/CellValues.h"
#include "exchange/RecordFinder.h"

namespace Strata::Server::Exchange
{

	class FRecordReader
	{
	public:
		// What the records take is counted in `Held`, which stays for as long as they do.
		FRecordReader(Core::FEnv* InEnv, const FImportRows& InRows, const FCellValues& InValues, FImportProblems& InProblems, Core::FWorkMeasure::FHeld& InHeld)
			: Env(InEnv), Rows(InRows), Values(InValues), Problems(InProblems), Held(InHeld), Finder(InEnv, InProblems)
		{
		}
		FRecordReader(const FRecordReader&) = delete;
		FRecordReader& operator=(const FRecordReader&) = delete;
		FRecordReader(FRecordReader&&) = delete;
		FRecordReader& operator=(FRecordReader&&) = delete;
		~FRecordReader() = default;

		// The records in all the rows. What cannot be read is among the problems, and its record is not good.
		std::vector<FParsed> ReadAll(Core::FModelClass* Model, const std::vector<FColumn>& Columns)
		{
			Finder.HoldExternalIds(Model, Rows, Columns);
			return Records(Model, Columns, 0, Rows.Num(), nullptr);
		}

	private:
		// The columns of a model's own fields, and those that go on into each of its lists.
		struct FParted
		{
			// `Columns`: those of a model's records.
			FParted(Core::FEnv* InEnv, const Core::FModelClass* Model, const std::vector<FColumn>& Columns);
			FParted(const FParted&) = delete;
			FParted& operator=(const FParted&) = delete;
			FParted(FParted&&) = delete;
			FParted& operator=(FParted&&) = delete;
			~FParted() = default;
			std::vector<FColumn> Own{};
			std::map<std::string, std::vector<FColumn>> Lists{};
		};

		Core::FEnv* const Env;
		const FImportRows& Rows;
		const FCellValues& Values;
		FImportProblems& Problems;
		Core::FWorkMeasure::FHeld& Held;
		FRecordFinder Finder;

		[[nodiscard]] size_t EndOfRecord(const FParted& Columns, size_t Row, size_t To) const;
		std::vector<FParsed> Records(Core::FModelClass* Model, const std::vector<FColumn>& Columns, size_t From, size_t To, const size_t* Owner);
		template <typename BodyType>
		void ReadCells(const std::vector<FColumn>& Own, bool bIds, FParsed& One, size_t Owner, const BodyType& Body);
		void ReadOwnFields(Core::FModelClass* Model, const std::vector<FColumn>& Own, FParsed& One, size_t Owner);
		void ReadList(const std::string& Name, const Core::FField& List, const std::vector<FColumn>& Columns, size_t To, FParsed& One, size_t Owner);
		FJson Value(const Core::FModelClass* Model, const Core::FField& Field, const std::string& By, const std::string& Said, FPlace Place);
		[[nodiscard]] bool IsLineOf(const Core::FField& List, st_id Line, st_id Owner) const;
	};

} // namespace Strata::Server::Exchange

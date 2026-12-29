// Finding the records the cells of an import name: by name, by external id ("base.main_partner") or by number.
#pragma once

#include "basics/WorkMeasure.h"
#include "exchange/ImportParts.h"

#include <map>

namespace Strata::Server::Exchange
{

	// The external id cannot be given to a new record: in the same words whatever the reason, so that none says what is out of reach.
	[[noreturn]] void RefuseExternalId(const std::string& Said);
	// Whether what an external id names (FEnv::Ref) is a record that is there, whoever may open it.
	bool IsIdHeld(const FRecordset& Named);

	class FRecordFinder
	{
	public:
		FRecordFinder(Core::FEnv* InEnv, FImportProblems& InProblems)
			: Env(InEnv), Problems(InProblems)
		{
		}
		FRecordFinder(const FRecordFinder&) = delete;
		FRecordFinder& operator=(const FRecordFinder&) = delete;
		FRecordFinder(FRecordFinder&&) = delete;
		FRecordFinder& operator=(FRecordFinder&&) = delete;
		~FRecordFinder() = default;

		// Before any row is read: keeps the external ids the "id" cells of the file name to this transaction, so that of files
		// imported at once that name the same ones each finds what the one before it made (511). They are kept in IdLockGroups
		// groups for each model, always in one order: a long file takes few of the locks PostgreSQL has room for, and no two
		// files wait for each other.
		void HoldExternalIds(const Core::FModelClass* Model, const FImportRows& Rows, const std::vector<FColumn>& Columns);
		static constexpr int IdLockGroups = 64;
		// The record of `Target` a cell names: by its name, by its external id ("id") or by its number (".id").
		st_id Linked(Core::FModelClass* Target, const std::string& By, const std::string& Said, FPlace Place);
		// What an "id" or ".id" cell says of its record: which one to change, or what a new one is called.
		void RecordOfIdCell(Core::FModelClass* Model, const std::string& By, const std::string& Said, FParsed& One, size_t Column);

	private:
		Core::FEnv* const Env;
		FImportProblems& Problems;
		std::set<std::string> Given{};                                             // the external ids the new records of this file get
		std::map<std::pair<const Core::FModelClass*, std::string>, st_id> Known{}; // linked records found by what the cells call them
		Core::FWorkMeasure::FHeld Held{};                                          // both of these

		std::vector<st_id> Named(const FRecordset& All, const Core::FModelClass* Target, const std::string& Said, FPlace Place);
	};

} // namespace Strata::Server::Exchange

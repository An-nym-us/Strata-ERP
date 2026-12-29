// The front door of many databases: what people connect to. The web address of a request says which database it is for, and
// that one's server answers it.
#pragma once

#include "basics/FairTurns.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseServers.h"
#include "server/HttpEdge.h"

#include <cstdint>
#include <memory>
#include <string>

namespace Strata::Databases
{

	// `Filter`: which database an address opens (DatabaseNames.h). An address of no database has nothing at it, but for the pages of
	// the `Manager`, for whom that may be; none: there is none.
	std::shared_ptr<Server::IAnswers> AnswersOfDatabases(std::string Filter, std::shared_ptr<FDatabaseServers> Servers, std::shared_ptr<FDatabaseManager> Manager = nullptr);

	// How many requests of one database are at the door at once, a quarter of its threads, and whose turns those are: each holds
	// a thread of the door's until its server has answered and a long answer is sent, and the door is everybody's. One sender
	// has half of them at the most, and the last quarter is for senders who have none, so that a few who read slowly do not keep
	// out the others. A few more wait; the rest are told to come again. The database is the group of its senders (FTurnHolder).
	int DatabasesShare() noexcept;
	Core::FFairTurns& DoorTurns();
	// The number a name has there.
	int64_t HolderNamed(const std::string& Name) noexcept;

} // namespace Strata::Databases

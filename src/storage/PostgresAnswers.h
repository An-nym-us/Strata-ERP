// Waiting for an answer of PostgreSQL's with an end. libpq's own waiting has none: a PostgreSQL that hangs on a computer that lives
// keeps its connections open, and whoever asked it would wait for as long as it hangs.
#pragma once

#include <libpq-fe.h>

#include <chrono>

namespace Strata::Core
{
	// Whether PQgetResult() can be asked without waiting, for the next part of an answer or for what went wrong, before so much time
	// has passed. What is still to be sent on the connection, which is one that never blocks (PQsetnonblocking), is sent meanwhile.
	bool AnswersWithin(PGconn* Connection, std::chrono::milliseconds Patience) noexcept;
} // namespace Strata::Core

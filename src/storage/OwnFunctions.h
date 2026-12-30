// The functions Strata makes in a database of its own (PostgreSQL only): what is not here is neither made nor, when a backup
// is brought back, known as Strata's. They are found by the triggers that call them, which have them from here alone.
#pragma once

#include "storage/PostgresSql.h"

#include <array>

namespace Strata::Core
{

	// A function for triggers, which takes nothing. `Body`: PL/pgSQL, without the $$ around it.
	struct FOwnFunction
	{
		FWrittenSql Name, Body;
	};

	// Every one of them. They are made again whenever a database is opened first (FPostgresConnection), and one that a backup
	// brought is dropped before anything runs (TakeRestored), whatever it does.
	inline constexpr std::array<FOwnFunction, 2> OwnFunctions{{
		// Of the triggers of a watched table (FPostgresSchema::EnsureWatched).
		{.Name = "strata_note_change",
	     .Body = "BEGIN INSERT INTO strata_change VALUES (pg_current_xact_id()::text::bigint) ON CONFLICT DO NOTHING; "
	             "DELETE FROM strata_change WHERE transaction IN (SELECT transaction FROM strata_change WHERE transaction <> pg_current_xact_id()::text::bigint FOR UPDATE SKIP LOCKED); "
	             "RETURN NULL; END"},
		// While a renamed column and the one that takes its place are both there, a server that still works with the first goes
		// on writing to it: a trigger (FPostgresSchema::CarryOver) gives what it writes to the other. An insert that fills the
		// other itself, and an update that leaves the first as it was, are not touched.
		// review: which of two different values wins while two builds write, also when one is emptied, a default fills in or a copy is restored
		{.Name = "strata_carry_over",
	     .Body = "DECLARE Now jsonb := to_jsonb(NEW); BEGIN "
	             "IF TG_OP = 'INSERT' THEN IF Now->>TG_ARGV[0] IS NULL OR Now->>TG_ARGV[1] IS NOT NULL THEN RETURN NEW; END IF; "
	             "ELSIF to_jsonb(OLD)->TG_ARGV[0] IS NOT DISTINCT FROM Now->TG_ARGV[0] THEN RETURN NEW; END IF; "
	             "RETURN jsonb_populate_record(NEW, jsonb_build_object(TG_ARGV[1], Now->TG_ARGV[0])); END"},
	}};

} // namespace Strata::Core

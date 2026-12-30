// Whether the database tells the capitals of accented letters (DatabaseCapitals.h).
#include "mounting/DatabaseCapitals.h"
#include "Strata/Base.h"
#include "basics/OutsideText.h"

#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "storage/Store.h"
#include <base/models/ir_notice.h>

#include <exception>
#include <iostream>

namespace Strata::Core
{
	void SayIfCapitalsAreAtoZOnly(IStore& Store)
	{
		try
		{
			if (Store.KnowsUnicodeCapitals())
			{
				return;
			}
			std::cerr << "warning: searches in this database miss words with accented letters when capitals differ (caf\u00e9 does not find "
						 "CAF\u00c9), as PostgreSQL made it without a language. Make a new one as README.md says under \"A database that knows "
						 "accented letters\", and bring a backup of this one back into it\n";
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			if (Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = CapitalsNotice}}.Limit(1)).IsEmpty())
			{
				Base::NoteForOperator(Env, "server", CapitalsNotice, NSLOCTEXT("Server", "NoticeCapitals", "Searches in this database miss words with accented letters when capitals differ: PostgreSQL made it without a language, so it knows capitals of A to Z only. Nothing is lost. A new database that knows them all, with a backup of this one brought back into it, finds them (README.md, \"A database that knows accented letters\").").ToString());
				Env.Commit();
			}
		}
		catch (const std::exception& Problem) // untested: the database went away since it was opened
		{
			std::cerr << "strata: whether the database knows accented letters could not be asked or noted: " << ForLog(Problem) << "\n"; // untested: as above
		}
	}
} // namespace Strata::Core

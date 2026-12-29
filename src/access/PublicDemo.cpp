// Which records a public demo lets nobody change (PublicDemo.h).
#include "access/PublicDemo.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

#include "access/AgentLimits.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include <algorithm>
#include <atomic>
#include <string_view>
#include <utility>

namespace Strata::Core
{
	std::atomic<bool> GPublicDemo{false};

	// review: a model that base gains is closed until it is named here; one of another app is open unless it keeps a secret text.
	bool IsClosedInPublicDemo(const FModelClass& Model)
	{
		static constexpr auto Open = FixedSet<std::string_view>({"res.partner", "ir.filters", "res.users.settings"});
		if (AppOf(&Model) == "base")
		{
			return !Open.contains(Model.NameText);
		}
		if (Model.Find(MakePermanentName("is_published")) >= 0)
		{
			return true; // strangers are shown it: a visitor of the demo would speak to them in its owner's name
		}
		// What the host keeps itself is no secret of an app's: the parent_path of every model that is a tree is never shown either.
		return std::ranges::any_of(Model.Fields, [&](const FField& Field)
		{ return HasFlag(Field.Flags, ST_FF_SECRET) && (Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT) && !Model.IsKeptByHost(NumberAs<int>(Field.Slot)); });
	}

	// review: every place of base that keeps the raw words of a fault. An app's own is its own to keep short.
	bool IsKeptFromVisitors(const FModelClass& Model)
	{
		static constexpr auto Kept = FixedSet<std::string_view>({"ir.acme", "ir.notice"});
		return Kept.contains(Model.NameText);
	}

	bool IsKeptFromVisitors(const FModelClass& Model, const FField& Field)
	{
		static constexpr auto Kept = FixedSet<std::pair<std::string_view, std::string_view>>({{"ir.cron", "last_error"}, {"ir.job", "problem"}});
		return Kept.contains({Model.NameText, NameToText(Field.Name)});
	}
} // namespace Strata::Core

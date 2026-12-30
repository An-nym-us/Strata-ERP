// The rows of ir.config_parameter that are the host's alone: what it keeps there about the database itself and about which
// of its apps run (Access.h, FKeepingHostSettings).
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// Of their keys: about the database (src/records/FilePlace.h), and an administrator's choices about its apps, which
		// `strata apps check` and the Apps screen write (src/mounting/StoredApps.cpp).
		constexpr std::array<std::string_view, 2> Beginnings = {{"database.", "strata."}};
		constexpr const char* KeyColumn = "key";

		// By its table: a model an app lays over it holds the same rows.
		bool HoldsSettings(const FModelClass* Model) noexcept
		{
			return Model->Table == "ir_config_parameter";
		}
		FStoreTerm IsHostSetting()
		{
			FStoreTerm OneOf;
			OneOf.Group = FStoreTerm::Any;
			for (const std::string_view Beginning : Beginnings)
			{
				FStoreTerm Term;
				Term.Column = KeyColumn;
				Term.OperatorCode = ST_EQ_LIKE;
				Term.Value = FVal::OfStr(std::string(Beginning) + "%");
				OneOf.Parts.push_back(std::move(Term));
			}
			return OneOf;
		}
		[[noreturn]] void Refuse()
		{
			throw FAccessError(R"(system parameters whose key begins with "database." or "strata." are written by Strata itself, and by nothing else)");
		}
	} // namespace

	void RequireNoHostSetting(const FModelClass* Model, const FField& Field, const FVal& Value)
	{
		if (HoldsSettings(Model) && Field.Column == KeyColumn && !FKeepingHostSettings::IsOn() && std::ranges::any_of(Beginnings, [&](std::string_view Beginning) noexcept
		{ return Value.StringValue.starts_with(Beginning); }))
		{
			Refuse();
		}
	}

	void RequireNoHostSettings(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		if (!HoldsSettings(Model) || FKeepingHostSettings::IsOn())
		{
			return;
		}
		FStoreTerm Among;
		Among.Column = "id";
		Among.OperatorCode = ST_IN;
		Among.Ids = Ids;
		// access: none, whoever asks: the rows themselves are asked what they are
		if (RequirePointed(Env).Store().Count(Model->Table, {Among, IsHostSetting()}) > 0)
		{
			Refuse();
		}
	}

	std::vector<FStoreTerm> NoHostSettings(const FEnv* Env, const FModelClass* Model)
	{
		std::vector<FStoreTerm> Out;
		if (!Env->bAsSystem && HoldsSettings(Model))
		{
			FStoreTerm None;
			None.Group = FStoreTerm::Not;
			None.Parts.push_back(IsHostSetting());
			Out.push_back(std::move(None));
		}
		return Out;
	}
} // namespace Strata::Core

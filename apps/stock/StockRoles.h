// A role people hold only while a setting is on: what a switch hides or shows asks for it, and so do menus and fields.
#pragma once

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

namespace Stock
{
	// Gives everybody with the role `HeldBy` another one, or takes it from them, as the setting says now. Whether the switch
	// is on, when that is new; nothing when it was so already.
	inline std::optional<bool> KeepRoleInStep(const Strata::FEnv& Where, std::string_view SettingKey, std::string_view RoleId, std::string_view HeldBy = "stock.group_stock_user")
	{
		const Strata::FEnv System = Where.Sudo();
		const Strata::FRecordset Holders = System.Ref(HeldBy, false);
		const Strata::FRecordset Role = System.Ref(RoleId, false);
		// untested: the roles exist whenever a setting of an installed app is written; the guard covers an app half installed or removed.
		if (Holders.IsEmpty() || Role.IsEmpty())
		{
			return std::nullopt; // the app's records are not loaded yet, or are being removed
		}
		const bool bOn = System.Setting(SettingKey).AsBool();
		const std::vector<st_id> Bases = Holders.Related("implied_ids").Ids();
		const bool bImplied = std::ranges::find(Bases, Role.Id()) != Bases.end();
		// untested (never so): writing a link that is already there, or removing one that is not, changes nothing.
		if (bOn == bImplied)
		{
			return std::nullopt;
		}
		const st_id RoleNumber = Role.Id();
		Strata::Base::Write(Holders, System.Vals({{"implied_ids", Strata::FValue::Ids(&RoleNumber, 1, bOn ? ST_IDS_ADD : ST_IDS_REMOVE)}}));
		return bOn;
	}
} // namespace Stock

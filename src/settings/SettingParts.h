// What the files of the settings share with each other and nobody else: how a value stands in a row of ir.setting.
// Settings.cpp reads and writes the values, SettingDeclarations.cpp checks what apps declare, SettingUpgrades.cpp brings
// the rows in line when an app is installed, upgraded or removed.
#pragma once

#include "settings/Settings.h"

#include <array>
#include <string>

namespace Strata::Core
{
	using FSetting = FRegistry::FSetting;

	// The two models whose fields are settings: one value per company or for the whole database, and one per user.
	inline constexpr const char* CompanyModel = "res.config.settings";
	inline constexpr const char* UserModel = "res.users.settings";

	// What a row of ir.setting calls the levels of FSetting.
	inline constexpr std::array<const char*, 3> Levels{{"database", "company", "user"}};

	inline const char* LevelOf(const FSetting& Setting)
	{
		return Levels.at(static_cast<size_t>(Setting.Level));
	}

	// The app a setting belongs to: the one that declared it first.
	inline const std::string& AppOf(const FSetting& Setting)
	{
		return Setting.Field().Apps.front();
	}
	// The value a setting has where none is kept: the code's default; a yes-or-no one is never "nothing".
	FVal StartingValue(const FField& Field);
	// A kept text as the setting's value; false when it is none any more (another type in a
	// newer version of the app, a choice that is gone, a value a required setting cannot miss).
	bool ReadKeptText(const FField& Field, const FVal& Text, FVal& Out);
	// What a row of ir.setting says of a value: as text, where the setting keeps it.
	void PutValue(FVals& Values, const FSetting& Setting, const FVal& Value);
} // namespace Strata::Core

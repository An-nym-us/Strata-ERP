// The settings apps declare: read and kept for a company or a user.
#pragma once

#include "records/Environment.h"

#include <optional>
#include <string>

namespace Strata::Core
{

	struct FEnv;

	// The value of a setting for the company or the user the work is done for. Throws an FError when
	// no installed app declares it. Any code may read any setting; what a person sees of them is
	// decided where res.config.settings and res.users.settings give their values.
	FVal ReadSetting(FEnv* Env, st_name Key);
	// Keeps a value for that company or user. Outside sudo the user must be allowed to change it.
	void WriteSetting(FEnv* Env, st_name Key, const FVal& Given);
	// Whether the yes-or-no setting that answers for this role name is on; nothing when none does.
	std::optional<bool> SwitchFor(FEnv* Env, const std::string& Role);
	// Brings the rows of ir.setting in line with the settings an app declares now, as it is installed
	// or upgraded: values that were kept stay, also when the app's default changed.
	void SyncSettings(FEnv& Env, const FAppDef& App);
	// The app is leaving: its settings go, every company's and user's values with them.
	void DropSettings(FEnv& Env, const std::string& App);
	void DefineSettingMethods(FAppDef& App);
} // namespace Strata::Core

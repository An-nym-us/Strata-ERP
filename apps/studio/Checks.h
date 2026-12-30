// What is asked before anything is arranged, whatever it is: who may, whether a role is there, and whether records can be searched.
#pragma once

#include <Strata/Sdk.h>

#include <string>
#include <vector>

namespace Studio
{
	// Screens and menus are everybody's, and are arranged by those who look after the settings and may change views: whoever is
	// forbidden that, as everybody is in a public demo, arranges nothing at all. Every method of Studio's that is called from
	// outside asks this first.
	void RequireSettings(const Strata::FEnv& Env);

	// Whether something is for everybody, or for a role whoever `Env` works for holds in a company they work in, as the menu asks
	// it. `Record`: under Sudo, `Env` never.
	bool IsForRoles(const Strata::FEnv& Env, const Strata::FRecordset& Record);

	// The role of this name ("sale.group_sale_manager"), none where it is gone. `System`: under Sudo.
	Strata::FRecordset RoleCalled(const Strata::FEnv& System, const std::string& Key);

	// Those of these roles that are there, in the order of their numbers.
	std::vector<st_id> RolesThere(const Strata::FEnv& System, const std::vector<std::string>& Roles);

	// Refuses the first of these roles that is not there.
	void RequireRoles(const Strata::FEnv& Env, const std::vector<std::string>& Roles);

	// Refuses the first of these fields the records cannot be searched by: whoever opened such a filter would see an error in
	// place of the list. `Records`: any of the model, under Sudo, or as somebody, whom a field that is kept from them is refused
	// as one that is not there.
	void RequireSearchable(const Strata::FRecordset& Records, const std::vector<std::string>& Fields);
} // namespace Studio

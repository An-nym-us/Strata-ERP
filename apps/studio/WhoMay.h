// Who may do what with the records of a screen, by their roles: put together to be looked at. Nothing here gives or takes a right.
#pragma once

#include "Documents.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>

namespace Studio
{
	// What each role may do with the records of a model. `System`: under Sudo; whoever calls this has asked whether the caller may
	// know. In the language of whoever asks, but for the rules for everybody, which are called what their app wrote.
	//   records    whether there are any that are kept and have rights of their own; where not, all the rest is empty
	//   alike      whether records of another kind go by the same name: rules of theirs are among those shown then
	//   everybody  a line of what everybody may do without any role, null for nothing
	//   rules      the rules that hold for everybody, whatever their role: sentences
	//   roles      a line for each role that says something of these records, in the order of their names
	//   more       whether there are more roles than were looked at
	// A line is {"name": of the role, "read", "write", "create", "unlink": whether it may, "never": those of the four it forbids, which
	// no other role gives back, "rules": [{"text", "forbid": whether it says which records the role never reaches}]}.
	FDocument RightsOn(const Strata::FEnv& System, const std::string& Model);
} // namespace Studio

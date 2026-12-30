// What is asked before anything is arranged (Checks.h).
#include "Checks.h"

#include <Strata/Base.h>

#include <algorithm>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

void Studio::RequireSettings(const FEnv& Env)
{
	if (!Env.HasGroup("base.group_system"))
	{
		throw FAccessError(LOCTEXT("OnlySettings", "Only a Settings administrator arranges screens and apps."));
	}
	Env["ir.ui.view"].CheckAccess(EPerm::Write); // as they are: a row that forbids it counts, and a public demo closes it
}

bool Studio::IsForRoles(const FEnv& Env, const FRecordset& Record)
{
	const std::vector<st_id> Roles = Record.Related("group_ids").Ids();
	return Roles.empty() || Base::IsRoleHeldAnywhere(Env["res.groups"].Browse(Roles));
}

FRecordset Studio::RoleCalled(const FEnv& System, const std::string& Key)
{
	const FRecordset Found = System.Ref(Key, false);
	return Found.IsEmpty() || Found.Model() != "res.groups" ? System["res.groups"] : Found.Exists(); // one that was deleted keeps the name it was exported by
}

std::vector<st_id> Studio::RolesThere(const FEnv& System, const std::vector<std::string>& Roles)
{
	std::vector<st_id> Out;
	for (const std::string& Role : Roles)
	{
		const std::vector<st_id> Found = RoleCalled(System, Role).Ids();
		Out.insert(Out.end(), Found.begin(), Found.end());
	}
	std::ranges::stable_sort(Out);
	return Out;
}

void Studio::RequireRoles(const FEnv& Env, const std::vector<std::string>& Roles)
{
	for (const std::string& Role : Roles)
	{
		if (RoleCalled(Env.Sudo(), Role).IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("NoRole", "There is no role '{0}'."), Role));
		}
	}
}

void Studio::RequireSearchable(const FRecordset& Records, const std::vector<std::string>& Fields)
{
	for (const std::string& Field : Fields)
	{
		try
		{
			Base::Search(Records, FDomain{{.Field = Field, .OperatorCode = ST_NE, .Value = FValue()}}.Limit(1));
		}
		catch (const FError&)
		{
			throw FError(FLocText::Format(LOCTEXT("NotSearched", "Nothing can be searched by '{0}'."), Field));
		}
	}
}

#undef LOCTEXT_NAMESPACE

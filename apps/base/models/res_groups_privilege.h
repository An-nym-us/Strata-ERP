// The headings roles are shown under.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class GroupsPrivilege(models.Model):
	//     _name = 'res.groups.privilege'
	//
	// A heading roles are shown under ("Sales", "Administration"). Kept so an Odoo
	// database's roles keep theirs when they are brought over.
	struct FResGroupsPrivilege : TModel<FResGroupsPrivilege>
	{
		STRATA_MODEL_CLASS(FResGroupsPrivilege)
		static constexpr auto _name = "res.groups.privilege";
		static constexpr auto _description = "Privileges";
		static constexpr auto _order = "sequence, name, id";

		FChar Name = Char("name").Required();
		Strata::FText Description = Text("description");
		FInteger Sequence = Integer("sequence").Default(100);
		FOne2many GroupIds = One2many("group_ids", "res.groups", "privilege_id").String("Groups");
	};

} // namespace Strata

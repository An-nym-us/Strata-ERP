// The smart buttons of a form: how many records of another model link to the one on screen, and the way to them. A model
// that links to another gets its button there by itself; a view names, orders or hides one with
// <button type="linked" name="sale.order.partner_id"/> in the form's button box.
#pragma once

#include <Strata/Sdk.h>

#include <set>
#include <string>
#include <string_view>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	struct FEnv;
	struct FField;
	struct FModelClass;
	class FRegistry;

	// What a record's text field says; empty where it says nothing.
	std::string TextOf(const FRecordset& Record, std::string_view Field);

	// A link by which records of one model lead to those of another: "sale.order.partner_id", a stored link to one record or
	// to several.
	struct FLinkFrom
	{
		FModelClass* Owner = nullptr; // whose records have the link; none: there is no such link
		const FField* Field = nullptr;
	};
	// The link of this name that leads to records of `To`; none for any other name, whatever is wrong with it.
	FLinkFrom LinkNamed(const FRegistry& Registry, const FModelClass* To, std::string_view Name);
	// Whether the environment's user may know of the records that have it: they may read the model and see the field.
	bool IsLinkShown(FEnv* Env, const FLinkFrom& Link);

	// The condition that finds the records behind a button on the record `Id` of `Model`. Where the model is a tree, those that
	// link to a record below it count too: a company's orders are also those of its contacts, as in Odoo.
	FDomain RecordsBehind(const FModelClass* Model, const FLinkFrom& Link, st_id Id);

	// The form's button box: <div name="button_box">, where a view keeps its smart buttons. None when it has no such box.
	pugi::xml_node ButtonBoxOf(const pugi::xml_node& Form);

	// The models whose records a form of `Model` shows already, by a button of its own or a list in it: none of them gets a
	// button by itself. Asked of the whole form, before anything is taken out of it for a user, so that a button that is not
	// for them does not come back as another. `System` reads the actions its buttons open.
	std::set<const FModelClass*> ModelsWithButtons(const Strata::FEnv& System, const pugi::xml_node& Form, const FModelClass* Model);
	// Makes the smart buttons of a form as the user of `Reader` gets them: those the view names, without the ones that are
	// hidden or lead to what the user may not read, and then one for each other model that links to this one and that a
	// person can open. <form smart_buttons="0"> has only those it names.
	void PutLinkedButtons(FEnv* Reader, const Strata::FEnv& System, pugi::xml_node Form, const FModelClass* Model, const std::set<const FModelClass*>& Shown);

} // namespace Strata::Core

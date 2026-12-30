// What an app's code declares about its models, kept as records people can see: the row of each model, and the record
// rules with the roles they are switched on for.
#pragma once

namespace Strata::Core
{

	class FDataLoad;
	struct FAppDef;

	// Odoo's _reflect_models: the ir.model row of every model this app declares or
	// adds to, in line with its class, and the external id <app>.model_<name> that
	// data files name it by (sale.model_sale_order). The id is given as code gives
	// one, so the files' own clean-up never takes it.
	void ReflectModels(const FDataLoad& Load);
	// The record rules the app's code declares, as ir.rule rows under their external ids
	// "<app>.<key>", given as code gives one and in line with the code on every install and
	// upgrade. Then the switches its code gives: a rule switched on for a role as allow
	// (rule_groups) or forbid (forbid_rule_ids). Run after the app's data files, which make
	// its roles. A rule under the app's name that its code does not declare (one an Odoo
	// database brought) is left as it is: an undeclared rule fails closed, and removing one
	// could widen access.
	void ReflectRules(const FDataLoad& Load, const FAppDef& App);
	// The rows and rules of what the app adds to models it does not need (IsOptional), where it has none yet: such a model
	// comes with another app, which may be new or a newer version of one, and nothing else sets this app up again then.
	// Where the model is gone the app's id for it goes, so that its coming back is seen.
	void TieOptional(const FDataLoad& Load, const FAppDef& App);
	// The app is leaving: every rule under its name goes, with the switches on them, and so do
	// the switches its code gave on rules of apps that stay, unless an app that stays gives the
	// same one. (An administrator's switch is the same link and goes with it.)
	void DropRules(const FDataLoad& Load, const FAppDef& App);

} // namespace Strata::Core

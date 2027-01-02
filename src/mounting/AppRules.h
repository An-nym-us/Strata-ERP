// What an app's code declares about its models, kept as records people can see: the row of each model, and the record
// rules with the roles they are switched on for.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FDataLoad;
	struct FAppDef;
	struct FEnv;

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
	// Whether an app's code declares a record rule under this key.
	bool DeclaresRule(const FAppDef& App, const std::string& Key);
	// Whether the app of a rule "<app>.<key>" declares it, in the version there is of it: also one that is switched off, which will
	// have it again.
	bool IsStillDeclared(const std::string& Id);
	// What the rules of an app were until now (FModelBuilder::RuleFormerly): the key each has, and the "<app>.<key>" it had.
	std::vector<std::pair<std::string, std::string>> FormerRules(const FAppDef& App);
	// The database's rules that were another app's, or had another key, go on as this app's, with every role that has them; not
	// one that is still declared. An undeclared rule matches nothing for ever: with it nobody would see a record of
	// a model that has moved. Asked at every start, before the apps are set up.
	void TakeOverRules(FEnv& Env, const FAppDef& App);
	// Names in the server's log the rules of apps that run which no code declares: they stay, and stay shut.
	void NameShutRules(FEnv& Env);
	// The app is leaving: every rule under its name goes, with the switches on them, and so do
	// the switches its code gave on rules of apps that stay, unless an app that stays gives the
	// same one. (An administrator's switch is the same link and goes with it.)
	void DropRules(const FDataLoad& Load, const FAppDef& App);

	// The same rows for what apps declared in records of the database (models/Declared.h): of each model, and the record rules of
	// the new ones; and the rules that such a model has no more go. To be run in the transaction in which the classes come into
	// use, before anybody works with them: a rule without its row would hold for nobody.
	void ReflectDeclared(FEnv& Env);

} // namespace Strata::Core

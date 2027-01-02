// The buttons of a view that run a server action kept in the database: <button type="action" name="ir.actions.server,12"/>,
// with a number or an external name ("sale.action_remind") after the comma, as a menu names one.
#pragma once

#include <Strata/Sdk.h>

#include <optional>
#include <string_view>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	struct FEnv;
	struct FModelClass;

	// What a button names after "ir.actions.server,": none where it runs no server action. The text is the element's own.
	std::optional<std::string_view> ServerActionIn(const pugi::xml_node& Button);
	// The server action of this number or external name, where it is there and one for records of `Model`; empty for any other.
	// Read as the system: whoever asks for somebody asks MayRunAction too.
	FRecordset ServerActionOf(const Strata::FEnv& Env, const FModelClass& Model, std::string_view Named);
	// Whether the user of `Env` may run a server action, as a menu, a button and the running of it ask alike: it is for
	// everybody, or for one of their roles. What it does to the records is asked when it does it.
	bool MayRunAction(FEnv* Env, const FRecordset& Action);
	// Whether a button that names this one, beside records of `Model`, is not there for the user of `Env`. The system knows all.
	bool IsHiddenServerAction(FEnv* Env, const FModelClass& Model, std::string_view Named);
	// Writes the number of each server action that a view's buttons name by its external name, which a client does not know.
	void NumberServerActions(const Strata::FEnv& System, const pugi::xml_node& Node, const FModelClass& Model);

} // namespace Strata::Core

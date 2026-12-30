// Where the server may connect when a person names the address (src/wire/OutgoingRule.h): what its settings file says of
// that, for an app that connects, as mail does. An app is a library of its own and holds no settings; it asks here each
// time, and nothing in the database is asked.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// Not a table: the method is the host's, and nobody calls it from outside.
	struct FIrOutgoing : TModel<FIrOutgoing>
	{
		STRATA_MODEL_CLASS(FIrOutgoing)
		static constexpr auto _name = "ir.outgoing";
		static constexpr auto _description = "Connections To Other Servers";
		static constexpr bool _abstract = true;

		STRATA_METHOD("_rule", Rule)
		std::string_view Rule_Implementation();
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view()> RuleOfOutgoing{"_rule"};
		// The rule of the settings file as one text, which Network::ReadOutgoingRule reads.
		inline std::string_view OutgoingRule(const FEnv& Env)
		{
			return RuleOfOutgoing(Env["ir.outgoing"]);
		}
	} // namespace Base

} // namespace Strata

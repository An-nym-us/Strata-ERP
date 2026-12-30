// What the model ir.outgoing does (ir_outgoing.h): hands an app the rule this server's settings file gave (src/wire/OutgoingRule.h).
#include "wire/OutgoingRule.h"
#include <base/models/ir_outgoing.h>

#include <string_view>

namespace Strata
{

	std::string_view FIrOutgoing::Rule_Implementation()
	{
		return Env().Hold(Network::WriteOutgoingRule(Network::RuleOfTheSettings()));
	}

} // namespace Strata

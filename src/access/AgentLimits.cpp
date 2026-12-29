// Which of the operations on a model an AI agent has, from the apps its person ticked for it.
#include "access/AgentLimits.h"
#include "Strata/Sdk.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Core
{
	const std::string& AppOf(const FModelClass* Model) noexcept
	{
		for (const FNode& Node : Model->InheritanceOrder)
		{
			if ((Node.Definition != nullptr) && !Node.Definition->bExtends && Node.Definition->Name == Model->Name)
			{
				return Node.Definition->App->Name;
			}
		}
		static const std::string Nobody;
		return Nobody; // untested: every model is declared by an app
	}

	uint32_t AgentMay(const FAgentLimits& Limits, const FModelClass* Model)
	{
		const FModelClass& Asked = RequirePointed(Model);
		if (const FField* const Link = Asked.ThroughLink())
		{ // what hangs on a record (its messages, its activities) is ticked with it
			return AgentMay(Limits, Link->LinkedModel);
		}
		const std::string& App = AppOf(Model);
		const auto Ticked = Limits.Apps.find(App);
		if (Ticked == Limits.Apps.end())
		{
			return 0;
		}
		if (App != "base")
		{
			return Ticked->second;
		}
		// A model added to base is closed to agents until it is named here.
		static constexpr auto Open = FixedMap<std::string_view, uint32_t>({{"res.partner", ST_PERM_ALL}, {"res.currency", ST_PERM_ALL}, {"res.currency.rate", ST_PERM_ALL}, {"res.company", ST_PERM_READ}});
		const auto Found = Open.find(Asked.NameText);
		return Found == Open.end() ? 0 : Ticked->second & Found->second;
	}

	bool AgentMayCall(const FAgentLimits& Limits, const FModelClass* Model, uint32_t Method)
	{
		if (!Model->Chains.Has(Method)) // untested (never so): who asks looked the method up on the model; asked again as AppsOf reads by its number
		{
			return false; // untested: as above
		}
		const std::string& Declares = Model->Chains.AppsOf(Method).back(); // the newest version stands first
		if (Declares == "base")
		{
			return true; // create, write, unlink, display_name...: they ask the right to the model themselves
		}
		const auto Ticked = Limits.Apps.find(Declares);
		return Ticked != Limits.Apps.end() && HasFlag(Ticked->second, ST_PERM_WRITE);
	}
} // namespace Strata::Core

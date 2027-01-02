// Who is sent a button that runs a kept server action, and which action it names (ServerButtons.h).
#include "views/ServerButtons.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "views/LinkedButtons.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		constexpr std::string_view ServerActions = "ir.actions.server";

		// Whether all an action does is to set fields, one of which is not there for the user. One that also calls a method does more
		// than its fields tell. Each action under it is looked at once, so a circle kept from before ends too.
		bool OnlyWritesHidden(FEnv* Env, const FModelClass& Model, const FRecordset& Action)
		{
			std::set<st_id> Visited{Action.Id()};
			std::vector<st_id> Left{Action.Id()};
			bool bHidden = false;
			while (!Left.empty())
			{
				const FRecordset One = Action.Browse({Left.back()});
				Left.pop_back();
				const std::string State = TextOf(One, "state");
				if (State == "method")
				{
					return false;
				}
				if (State == "object_write")
				{
					const FField* const Field = Model.FieldNamed(FindPermanentName(TextOf(One, "update_path")));
					bHidden = bHidden || Field == nullptr || !FieldShown(Env, &Model, *Field);
					continue;
				}
				for (const st_id Child : One.Related("child_ids").Ids())
				{
					if (Visited.insert(Child).second)
					{
						Left.push_back(Child);
					}
				}
			}
			return bHidden;
		}
	} // namespace

	std::optional<std::string_view> ServerActionIn(const pugi::xml_node& Button)
	{
		std::string_view Name = Button.attribute("name").value();
		if (std::string_view(Button.attribute("type").value()) != "action" || !Name.starts_with(ServerActions) || Name.substr(ServerActions.size(), 1) != ",")
		{
			return std::nullopt;
		}
		Name.remove_prefix(ServerActions.size() + 1);
		return Trimmed(Name);
	}

	FRecordset ServerActionOf(const Strata::FEnv& Env, const FModelClass& Model, std::string_view Named)
	{
		const Strata::FEnv System = Env.Sudo(); // access: MayRunAction, asked by whoever asks for somebody; the check of a view asks for nobody
		const size_t DotAt = Named.find('.');
		st_id Id = WholeNumber(Named).value_or(0);
		if (DotAt != std::string_view::npos)
		{
			const FRecordset Given = Base::Search(System["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = Named.substr(0, DotAt)}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Named.substr(DotAt + 1)}, {.Field = "model", .OperatorCode = ST_EQ, .Value = ServerActions}}.Limit(1));
			Id = Given.IsEmpty() ? 0 : Given.Get("res_id").AsInt();
		}
		const FRecordset Action = System[ServerActions].Browse({Id}).Exists();
		return Action.IsEmpty() || TextOf(Action, "model_name") == Model.NameText ? Action : Action.Browse(std::vector<st_id>());
	}

	bool MayRunAction(FEnv* Env, const FRecordset& Action)
	{
		const std::vector<st_id> Roles = Action.Related("group_ids").Ids();
		return Roles.empty() || HoldsAny(Env, Roles);
	}

	// review: who is sent the button. The same question as the menu "Actions" and the running ask, and for an action that only
	// sets fields, whether each is there for them: a button that says "Set the margin" tells that there is a margin.
	bool IsHiddenServerAction(FEnv* Env, const FModelClass& Model, std::string_view Named)
	{
		if (RequirePointed(Env).bAsSystem)
		{
			return false;
		}
		const FRecordset Action = ServerActionOf(Strata::FEnv(Env->Raw()), Model, Named);
		return Action.IsEmpty() || !MayRunAction(Env, Action) || OnlyWritesHidden(Env, Model, Action);
	}

	void NumberServerActions(const Strata::FEnv& System, const pugi::xml_node& Node, const FModelClass& Model)
	{
		for (const pugi::xml_node& Child : Node.children())
		{
			const std::optional<std::string_view> Named = ServerActionIn(Child);
			if (Named && !WholeNumber(*Named))
			{
				const FRecordset Action = ServerActionOf(System, Model, *Named);
				if (!Action.IsEmpty()) // one that is gone is sent to the system alone, as it is written
				{
					const std::string Numbered = std::string(ServerActions) + "," + std::to_string(Action.Id());
					RequireWritten(Child.attribute("name").set_value(Numbered.c_str()));
				}
			}
			const FField* const Field = std::string_view(Child.name()) == "field" ? Model.FieldNamed(FindPermanentName(Child.attribute("name").value())) : nullptr;
			NumberServerActions(System, Child, Field != nullptr && Field->LinkedModel != nullptr ? *Field->LinkedModel : Model);
		}
	}

} // namespace Strata::Core

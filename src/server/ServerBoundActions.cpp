// Server actions (ir.actions.server) run on the records a person chose, as that person: which ones a model's screens offer,
// and running one. Each step is an ordinary write or method call of the request, checked as one sent from outside is.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/OutsideJson.h"
#include "server/ServerActions.h"
#include "server/ServerInput.h"
#include "server/ServerMenus.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerScreens.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <base/models/ir_actions.h>

namespace Strata::Server
{

	namespace
	{

		std::string TextIn(const FRecordset& Record, const char* Field)
		{
			return std::string(Record.Get(Field).AsStr());
		}

		// Whether the person may run the action: it is for everybody, or for one of their roles.
		bool MayUse(const FRequest& ClientRequest, const FRecordset& Action)
		{
			const std::vector<st_id> Roles = Action.Related("group_ids").Ids();
			return Roles.empty() || Core::HoldsAny(ClientRequest.Env(), Roles);
		}

		// The action, if it is one of `Model`'s the person may run. Any other is answered as one that is not there.
		FRecordset UsableAction(const FRequest& ClientRequest, const FModelClass* Model, st_id Id)
		{
			// access: MayUse, right below; the records it works on are the person's own request
			const FRecordset Action = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo()["ir.actions.server"].Browse({Id}).Exists();
			if (Action.IsEmpty() || TextIn(Action, "model_name") != Model->NameText || !MayUse(ClientRequest, Action))
			{
				RefuseRequest(404, "there is no server action " + std::to_string(Id) + " for model '" + Model->NameText + "'");
			}
			return Action;
		}

		// Runs one action and those under it on the records `Ids`; what to show next, or null.
		FJson RunOne(FRequest& ClientRequest, FModelClass* Model, st_id Id, const FJson& Ids, int Depth)
		{
			FJson Next = nullptr;
			const FRecordset Action = UsableAction(ClientRequest, Model, Id);
			const std::string State = TextIn(Action, "state");
			if (State == "object_write")
			{
				FJson Values = FJson::object();
				const std::string Path = TextIn(Action, "update_path");
				Values[std::string_view(Path)] = Core::ReadOutsideJson(TextIn(Action, "value"), true); // not a body: kept with the action, checked when saved
				DoWrite(ClientRequest, Model, FJson{{"ids", Ids}, {"values", std::move(Values)}});
				return Next;
			}
			if (State == "method")
			{
				Next = DoCall(ClientRequest, Model, TextIn(Action, "method"), FJson{{"ids", Ids}})["result"];
				return Next;
			}
			if (Depth >= FIrActionsServer::DeepestChain) // saving refuses deeper ones, but looks at what is under an action, not over it
			{
				RefuseRequest(400, "multi actions go " + std::to_string(FIrActionsServer::DeepestChain) + " actions deep at the most");
			}
			const FRecordset Children = Base::Search(Action.Env()["ir.actions.server"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Action.Related("child_ids").Ids())}}.OrderBy("sequence, id"));
			for (uint32_t Index = 0; Index < Children.Num(); ++Index)
			{
				if (FJson Got = RunOne(ClientRequest, Model, Children[Index].Id(), Ids, Depth + 1); !Got.is_null())
				{
					Next = std::move(Got);
				}
			}
			return Next;
		}

	} // namespace

	FJson DoRunAction(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"action", "ids"}, "run_action");
		const std::optional<int64_t> Action = Core::WholeNumberIn(In.value("action", FJson()));
		if (!Action)
		{
			RefuseRequest(400, "\"action\" is the id of a server action, like 7");
		}
		FJson Out = FJson::object();
		Out["result"] = RunOne(ClientRequest, Model, *Action, In.value("ids", FJson::array()), 0);
		return Out;
	}

	namespace
	{
		// What an action of one of these kinds has beside its name. False when the user may not know of it.
		bool FillOtherAction(const FRequest& ClientRequest, const std::string& Kind, const FRecordset& Action, FJson& Out)
		{
			if (Kind == "ir.actions.server")
			{
				const FModelClass* Model = ReadableModel(ClientRequest, TextIn(Action, "model_name"));
				if ((Model == nullptr) || !MayUse(ClientRequest, Action))
				{
					return false;
				}
				Out["res_model"] = Model->NameText;
			}
			else if (Kind == "ir.actions.act_url")
			{
				const std::string Address = TextIn(Action, "url");
				if (!FIrActionsActUrl::IsSafeAddress(Address)) // saving refuses any other; this holds for one written past it
				{
					return false;
				}
				Out["url"] = Address;
				Out["target"] = TextIn(Action, "target");
			}
			else
			{
				if (!MayOpenTag(ClientRequest.Env(), TextIn(Action, "tag")))
				{ // a screen of an app's own for other roles: nobody else is told of it
					return false;
				}
				Out["tag"] = TextIn(Action, "tag");
				const FJson Params = Core::ReadOutsideJson(TextIn(Action, "params")); // not a body: kept with the action
				Out["params"] = Params.is_object() ? Params : FJson::object();
			}
			return true;
		}
	} // namespace

	FJson OtherActionJson(const FRequest& ClientRequest, const std::string& Kind, st_id Id)
	{
		const Strata::FEnv System = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo(); // access: FillOtherAction, which gives none that is not for them
		if (Kind != "ir.actions.server" && Kind != "ir.actions.act_url" && Kind != "ir.actions.client")
		{
			return nullptr;
		}
		const FRecordset Action = System[Kind].Browse({Id}).Exists();
		if (Action.IsEmpty())
		{
			return nullptr;
		}
		FJson Out{{"model", Kind}, {"id", Id}, {"name", TextIn(Action, "name")}};
		return FillOtherAction(ClientRequest, Kind, Action, Out) ? std::move(Out) : FJson();
	}

	FJson BoundActions(const FRequest& ClientRequest, const FModelClass* Model)
	{
		const Strata::FEnv System = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo(); // access: MayUse, for each of them below
		const FRecordset Bound = Base::Search(System["ir.actions.server"], FDomain{{.Field = "binding_model_id.model", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Model->NameText))}, {.Field = "binding_type", .OperatorCode = ST_EQ, .Value = "action"}}.OrderBy("sequence, name, id"));
		FJson Out = FJson::array();
		for (uint32_t Index = 0; Index < Bound.Num(); ++Index)
		{
			const FRecordset Action = Bound[Index];
			if (TextIn(Action, "model_name") == Model->NameText && MayUse(ClientRequest, Action))
			{
				Out.push_back({{"id", Action.Id()}, {"name", TextIn(Action, "name")}, {"views", TextIn(Action, "binding_view_types")}});
			}
		}
		return Out;
	}

} // namespace Strata::Server

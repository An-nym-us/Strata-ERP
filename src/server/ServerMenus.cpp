// Menus and the windows they open: where a client starts (ServerMenus.h).
#include "server/ServerMenus.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "server/ServerActions.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "views/ViewForUser.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		std::string TextOf(const FRecordset& Record, const std::string_view& Field)
		{
			const FValue Value = Record.Get(Field);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

		// The model a window action opens, if the person asking may read it: only then is the action
		// there for them. Null for an action that is gone, too.
		const FModelClass* ModelOfAction(const FRequest& ClientRequest, const FRecordset& Action)
		{
			return Action.IsEmpty() ? nullptr : ReadableModel(ClientRequest, TextOf(Action, "res_model"));
		}

	} // namespace

	std::map<st_id, std::string> ExternalIds(const Strata::FEnv& Env, const char* Model)
	{
		std::map<st_id, std::string> Out;
		// External ids are the administrators' to read; the ones of menus and actions name their texts for every user.
		const FRecordset Rows = Base::Search(Env.Sudo()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}});
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			Out[Rows[Index].Get("res_id").AsInt()] = TextOf(Rows[Index], "module") + "." + TextOf(Rows[Index], "name");
		}
		return Out;
	}

	std::string NamedIn(const std::map<st_id, std::string>& Keys, const char* Model, st_id Id, const std::string& Source)
	{
		const auto Key = Keys.find(Id);
		const std::string* Text = Key == Keys.end() || Core::GLang.IsEmpty() ? nullptr : Core::TextFor(Core::GLang, Model, Key->second, Source);
		return (Text != nullptr) ? *Text : Source;
	}

	std::string PictureOf(const std::string& Written)
	{
		const size_t Comma = Written.find(',');
		return Comma == std::string::npos ? std::string() : Host::Picture(Written.substr(0, Comma), Written.substr(Comma + 1));
	}

	const FModelClass* ReadableModel(const FRequest& ClientRequest, const std::string& Name)
	{
		const st_name Known = FindPermanentName(Name);
		const FModelClass* Model = (Known != 0U) ? ClientRequest.Env()->ModelRegistry->Get(Known) : nullptr;
		return (Model != nullptr) && Core::IsOperationAllowed(ClientRequest.Env(), Model, ST_PERM_READ) ? Model : nullptr;
	}

	// How deep entries may stand under one another and still be shown.
	// review: 10: the apps here and Odoo's use four at the most, and each level is a list within a list of the answer
	static constexpr size_t MostMenuLevels = 10;

	namespace
	{
		// The entries of a client's menu by their number, and which stand under which (0: at the top).
		struct FMenuTree
		{
			std::map<st_id, FJson> Nodes{};
			std::map<st_id, std::vector<st_id>> Children{};
			std::set<st_id> Opening{}; // entries with an action the user may use

			// Those under `Parent`, which stand on `Level`, each with its own. They are taken out: an entry stands under one parent.
			FJson TakeBelow(st_id Parent, size_t Level)
			{
				FJson Out = FJson::array();
				if (Level > MostMenuLevels)
				{
					return Out;
				}
				for (const st_id Id : Children[Parent])
				{
					FJson Node = std::move(Nodes[Id]);
					Node["children"] = TakeBelow(Id, Level + 1);
					if ((Opening.contains(Id)) || !Node["children"].empty())
					{ // an entry that opens nothing and holds nothing is not shown
						Out.push_back(std::move(Node));
					}
				}
				return Out;
			}
		};
	} // namespace

	FJson MenusJson(const FRequest& ClientRequest)
	{
		const Strata::FEnv Env = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo();
		const std::map<st_id, std::string> Keys = ExternalIds(Env, "ir.ui.menu");
		const FRecordset Menus = Base::Search(Env["ir.ui.menu"], FDomain().OrderBy("sequence, id"));
		const FRecordset Actions = Env["ir.actions.act_window"];
		FMenuTree Tree;
		for (uint32_t Index = 0; Index < Menus.Num(); ++Index)
		{
			const FRecordset Menu = Menus[Index];
			FJson Node = FJson::object();
			Node["id"] = Menu.Id();
			Node["name"] = NamedIn(Keys, "ir.ui.menu", Menu.Id(), TextOf(Menu, "name"));
			Node["sequence"] = Menu.Get("sequence").AsInt();
			const std::string Action = TextOf(Menu, "action");
			if (const std::string Picture = PictureOf(TextOf(Menu, "web_icon")); !Picture.empty())
			{
				Node["icon"] = Picture;
			}
			const size_t Comma = Action.find(',');
			Node["action"] = nullptr;
			if (!Core::HoldsAny(ClientRequest.Env(), Menu.Related("group_ids").Ids()) && !Menu.Related("group_ids").IsEmpty())
			{
				continue; // not for this user: nothing under it is reached either
			}
			if (Comma != std::string::npos)
			{
				const st_id ActionId = Core::WholeNumber(std::string_view(Action).substr(Comma + 1)).value_or(0);
				const std::string Kind = Action.substr(0, Comma);
				const FModelClass* Opened = Kind == "ir.actions.act_window" ? ModelOfAction(ClientRequest, Actions.Browse({ActionId}).Exists()) : nullptr;
				Node["action"] = (Opened != nullptr) ? FJson{{"model", Kind}, {"id", ActionId}, {"res_model", Opened->NameText}} : OtherActionJson(ClientRequest, Kind, ActionId);
				if (Node["action"].is_null())
				{
					continue;
				}
				Tree.Opening.insert(Menu.Id());
			}
			CountAnswer(Node);
			Tree.Nodes[Menu.Id()] = std::move(Node);
			const FValue Parent = Menu.Get("parent_id");
			Tree.Children[Parent.IsNull() ? 0 : Parent.AsInt()].push_back(Menu.Id());
		}
		return Tree.TakeBelow(0, 1);
	}

	void PutViewKinds(FJson& Action, const std::string& Written, const FJson& First)
	{
		FJson Modes = FJson::array();
		FJson Views = FJson::array();
		FJson ViewId = First;
		for (size_t At = 0; At <= Written.size();)
		{
			const size_t End = std::min(Written.find(',', At), Written.size());
			std::string Mode = Written.substr(At, End - At);
			std::erase(Mode, ' ');
			Mode = Mode == "tree" ? "list" : Mode; // what Odoo called a list until version 17
			if (!Mode.empty())
			{
				// The first kind written has the view, also where there is no such kind: it is never another's.
				const FJson Own = std::exchange(ViewId, nullptr);
				// Each kind there is, once: what is written is a text of any length.
				if (Core::IsSubview(Mode) && std::ranges::find(Modes, FJson(Mode)) == Modes.end())
				{
					Views.push_back(FJson::array({Own, Mode}));
					Modes.push_back(Mode);
				}
			}
			At = End + 1;
		}
		Action["view_mode"] = std::move(Modes);
		Action["views"] = std::move(Views);
	}

	namespace
	{
		// The domain or the context of an action as JSON, `Empty` when none is written; null for what cannot be read without the
		// client, which then has the text alone.
		FJson WrittenJson(const std::string& Written, FJson Empty)
		{
			constexpr size_t Most = size_t{64} << 10U; // it is written by hand; read, it takes many times its length
			std::string Json;
			if (Written.empty())
			{
				return Empty;
			}
			// fuzzed: PyValue (the JSON is what PythonToJson wrote, no deeper than its reader allows)
			return Written.size() <= Most && Core::PythonToJson(Written, Json) ? FJson::parse(Json) : FJson(nullptr);
		}
	} // namespace

	FJson WindowActionJson(const FRequest& ClientRequest, st_id Id)
	{
		FJson Out;
		const Strata::FEnv Env(ClientRequest.Env()->Raw());
		// access: ModelOfAction: an action is there for whoever may read the model it opens
		const FRecordset Action = Env.Sudo()["ir.actions.act_window"].Browse({Id}).Exists();
		if (ModelOfAction(ClientRequest, Action) == nullptr)
		{
			return Out;
		}
		Out["id"] = Id;
		Out["type"] = "ir.actions.act_window";
		Out["name"] = NamedIn(ExternalIds(Env, "ir.actions.act_window"), "ir.actions.act_window", Id, TextOf(Action, "name"));
		Out["res_model"] = TextOf(Action, "res_model");
		Out["target"] = TextOf(Action, "target");
		Out["limit"] = Action.Get("limit").AsInt();
		Out["res_id"] = (Action.Get("res_id").AsInt() != 0) ? FJson(Action.Get("res_id").AsInt()) : FJson(nullptr);
		Out["help"] = TextOf(Action, "help");
		const FValue ViewId = Action.Get("view_id");
		const FValue SearchViewId = Action.Get("search_view_id");
		Out["search_view_id"] = SearchViewId.IsNull() ? FJson(nullptr) : FJson(SearchViewId.AsInt());
		PutViewKinds(Out, TextOf(Action, "view_mode"), ViewId.IsNull() ? FJson(nullptr) : FJson(ViewId.AsInt()));
		for (const char* Name : {"domain", "context"})
		{
			const std::string Written = TextOf(Action, Name);
			Out[Name] = WrittenJson(Written, std::string_view(Name) == "domain" ? FJson::array() : FJson::object());
			const std::string AsWritten = std::string(Name) + "_text";
			Out[std::string_view(AsWritten)] = Written;
		}
		return Out;
	}

	FJson ActionJson(const FRequest& ClientRequest, const std::string& IdText)
	{
		FJson Out = WindowActionJson(ClientRequest, Core::WholeNumber(IdText).value_or(0));
		if (Out.is_null())
		{ // the same answer for an action that is gone and for one that opens what the user may not read
			RefuseRequest(404, "there is no window action with id " + NameForMessage(IdText));
		}
		return Out;
	}

} // namespace Strata::Server

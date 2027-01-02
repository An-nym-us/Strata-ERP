// Debug mode's questions: a screen's views, action, rights and rules for Settings, and a record's kept data.
#include "server/ServerDebug.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "server/ServerActions.h"
#include "server/ServerInput.h"
#include "server/ServerMenus.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerViewEditor.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// A record's external id, "module.name", or none.
		FJson ExternalIdOf(const Strata::FEnv& System, const std::string& Model, st_id Id)
		{
			const FRecordset Row = Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Id}}.Limit(1));
			return Row.IsEmpty() ? FJson(nullptr) : FJson(TextIn(Row, "module") + "." + TextIn(Row, "name"));
		}

		// A view as written and as finished, and every view that changes it, those that change them too, in turn.
		FJson ViewJson(const FRequest& ClientRequest, FModelClass* Model, st_id Wanted, const std::string& Type)
		{
			const Strata::FEnv System = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo(); // access: Settings only, who reads every view anyway
			if ((Wanted != 0) && TextIn(System["ir.ui.view"].Browse({Wanted}).Exists(), "model") != Model->NameText)
			{
				RefuseRequest(400, "view " + std::to_string(Wanted) + " is not a view of '" + Model->NameText + "'");
			}
			const FVals Got = Base::GetView(ClientRequest.All(Model), Wanted, Type); // the default view where none is asked for
			const st_id Id = Got.Get("id").AsInt();
			FJson Out = {{"id", (Id != 0) ? FJson(Id) : FJson(nullptr)}, {"name", ""}, {"arch", ""}, {"combined", std::string(Got.Get("arch").AsStr())}, {"inherited", FJson::array()}};
			if (Id == 0)
			{
				return Out; // made by Strata from the fields: nothing is written
			}
			const FRecordset View = System["ir.ui.view"].Browse({Id});
			Out["name"] = TextIn(View, "name");
			Out["arch"] = TextIn(View, "arch_db");
			std::vector<st_id> Next{Id};
			std::set<st_id> ListedViews{Id};
			while (!Next.empty())
			{
				const FRecordset Changing = Base::Search(System["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Next)}}.OrderBy("priority, id"));
				Next.clear();
				for (const FRecordset&& One : Changing)
				{
					if (ListedViews.insert(One.Id()).second) // untested (always so): a view changes one view, so none comes twice unless written round in a ring
					{
						Out["inherited"].push_back({{"id", One.Id()}, {"name", TextIn(One, "name")}, {"app", AppOf(System, One.Id())}, {"arch", TextIn(One, "arch_db")}});
						Next.push_back(One.Id());
					}
				}
			}
			return Out;
		}

		// The model's access rights and record rules, as kept.
		void RightsJson(const FRequest& ClientRequest, const FModelClass* Model, FJson& Out)
		{
			const Strata::FEnv System = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo(); // access: Settings only
			FJson Access = FJson::array();
			for (const FRecordset&& Row : Base::Search(System["ir.model.access"], FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = Model->NameText}}))
			{
				const FRecordset Group = Row.Related("group_id");
				Access.push_back({{"name", TextIn(Row, "name")}, {"group", Group.IsEmpty() ? std::string() : TextIn(Group, "name")}, {"mode", TextIn(Row, "mode")}, {"read", Row.Get("perm_read").AsBool()}, {"write", Row.Get("perm_write").AsBool()}, {"create", Row.Get("perm_create").AsBool()}, {"unlink", Row.Get("perm_unlink").AsBool()}});
			}
			Out["access"] = std::move(Access);
			FJson Rules = FJson::array();
			for (const FRecordset&& Rule : Base::Search(System["ir.rule"], FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = Model->NameText}}))
			{
				FJson Groups = FJson::array();
				for (const FRecordset&& Group : Rule.Related("groups"))
				{
					Groups.push_back(TextIn(Group, "name"));
				}
				Rules.push_back({{"name", TextIn(Rule, "name")}, {"groups", std::move(Groups)}, {"domain", TextIn(Rule, "domain_force")}, {"read", Rule.Get("perm_read").AsBool()}, {"write", Rule.Get("perm_write").AsBool()}, {"create", Rule.Get("perm_create").AsBool()}, {"unlink", Rule.Get("perm_unlink").AsBool()}});
			}
			Out["rules"] = std::move(Rules);
		}

		FJson ScreenJson(const FRequest& ClientRequest, const FJson& In)
		{
			RefuseUnknownKeys(In, {"model", "view_type", "view_id", "action_id"}, "debug/screen");
			if (!IsAdministrator())
			{
				RefuseRequest(403, "a screen's views, rights and rules are shown to Settings alone");
			}
			const std::string* ModelName = TextUnder(In, "model");
			const std::string* ViewType = TextUnder(In, "view_type");
			if ((ModelName == nullptr) || (ViewType == nullptr))
			{
				RefuseRequest(400, R"("model" and "view_type" are texts, like "res.partner" and "form")");
			}
			FModelClass* Model = FindModel(ClientRequest, *ModelName);
			const st_id ViewId = IdUnder(In, "view_id", false);
			const st_id ActionId = IdUnder(In, "action_id", false);
			FJson Out = FJson::object();
			Out["view"] = ViewJson(ClientRequest, Model, ViewId, *ViewType);
			FJson Search = ViewJson(ClientRequest, Model, 0, "search");
			Search.erase("inherited");
			Out["search"] = std::move(Search);
			Out["action"] = (ActionId != 0) ? ActionJson(ClientRequest, std::to_string(ActionId)) : FJson(nullptr);
			RightsJson(ClientRequest, Model, Out);
			return Out;
		}

		FJson RecordJson(FRequest& ClientRequest, const FJson& In)
		{
			RefuseUnknownKeys(In, {"model", "id"}, "debug/record");
			const std::string* ModelName = TextUnder(In, "model");
			if (ModelName == nullptr)
			{
				RefuseRequest(400, R"("model" is a text, like "res.partner")");
			}
			FModelClass* Model = FindModel(ClientRequest, *ModelName);
			const st_id Id = IdUnder(In, "id", true);
			if (Base::Search(ClientRequest.All(Model), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}}).IsEmpty())
			{ // one that is not there, and one the person may not read, alike
				RefuseRequest(404, "there is no such record");
			}
			FJson Values = DoRead(ClientRequest, Model, {{"ids", {Id}}})["records"][0];
			FJson Out = {{"id", Id}, {"external_id", nullptr}};
			for (const char* Kept : {"create_uid", "create_date", "write_uid", "write_date"})
			{
				Out[Kept] = Values.contains(Kept) ? Values[Kept] : FJson(false);
				Values.erase(Kept);
			}
			Values.erase("id");
			if (IsAdministrator())
			{ // access: external ids name the apps: the administrators' to read
				Out["external_id"] = ExternalIdOf(Strata::FEnv(ClientRequest.Env()->Raw()).Sudo(), Model->NameText, Id);
			}
			Out["values"] = std::move(Values);
			return Out;
		}

	} // namespace

	std::string TextIn(const FRecordset& Record, const char* Field)
	{
		return Record.IsEmpty() ? std::string() : std::string(Record.Get(Field).AsStr());
	}

	std::string AppOf(const Strata::FEnv& System, st_id View)
	{
		const FJson Named = ExternalIdOf(System, "ir.ui.view", View);
		return Named.is_string() ? Named.get<std::string>().substr(0, Named.get<std::string>().find('.')) : std::string();
	}

	const std::string* TextUnder(const FJson& In, const char* Key)
	{
		const auto Found = In.find(Key);
		return Found != In.end() && Found->is_string() ? Found->get_ptr<const std::string*>() : nullptr;
	}

	st_id IdUnder(const FJson& In, const char* Key, bool bRequired)
	{
		const auto Found = In.find(Key);
		if (Found == In.end() && !bRequired)
		{
			return 0;
		}
		if (Found == In.end() || !Found->is_number_integer() || Found->get<int64_t>() <= 0)
		{
			RefuseRequest(400, std::string("\"") + Key + "\" is the id of a record, a whole number above 0");
		}
		return Found->get<st_id>();
	}

	FReply AnswerDebug(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
	{
		static constexpr auto Known = FixedSet<std::string_view>({"screen", "record", "view", "view/try", "view/save"});
		std::string Asked = Parts.size() == 3 ? Parts.at(2) : "";
		if (Parts.size() == 4 && Parts.at(2) == "view")
		{
			Asked = "view/" + Parts.at(3);
		}
		if (!Known.contains(Asked))
		{
			RefuseRequest(404, "debug mode asks /api/debug/screen, /api/debug/record and /api/debug/view");
		}
		if (!bPost)
		{
			RefuseRequest(405, "use POST for debug/" + Asked);
		}
		const FJson In = ParseBody(Body);
		const FSpoken Language(In);
		FRequest ClientRequest(Who);
		if (Parts.at(2) == "view")
		{
			return Reply(AnswerViewEditor(ClientRequest, Parts.size() == 4 ? Parts.at(3) : "", In));
		}
		return Reply(Asked == "screen" ? ScreenJson(ClientRequest, In) : RecordJson(ClientRequest, In));
	}

} // namespace Strata::Server

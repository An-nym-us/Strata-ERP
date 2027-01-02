// Which app changes what (ServerApps.h): the models of others an app extends, with the fields it adds or changes and the
// methods it overrides in the order the apps' versions run; the apps that extend its own models; and the screens of others
// it changes, with what in them each change is anchored on.
#include "server/ServerApps.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include "views/InheritedViews.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		bool Has(const std::vector<std::string>& Apps, const std::string& App)
		{
			return std::ranges::find(Apps, App) != Apps.end();
		}

		// The app that makes the model: the one whose own definition of it extends no other.
		std::string MakerOf(const Core::FModelClass& Model)
		{
			for (const Core::FModelDef* Definition : Model.Defs)
			{
				if (Definition->Name == Model.Name && !Definition->bExtends)
				{
					return Definition->App->Name;
				}
			}
			return ""; // untested: every model has one that makes it, or the registry refuses it
		}

		// The apps that extend the model, its maker left out, each once, in the order their definitions apply.
		std::vector<std::string> ExtendersOf(const Core::FModelClass& Model, const std::string& Maker)
		{
			std::vector<std::string> Out;
			for (const Core::FModelDef* Definition : Model.Defs)
			{
				if (Definition->Name == Model.Name && Definition->App->Name != Maker && !Has(Out, Definition->App->Name))
				{
					Out.push_back(Definition->App->Name);
				}
			}
			return Out;
		}

		// What `App` does to one model: the fields it adds ("added") or changes, and the methods of which it has a version
		// beside another app's, with every app's version, the one that runs first first.
		FJson ModelChanges(const Core::FModelClass& Model, const std::string& App)
		{
			FJson Fields = FJson::array();
			FJson Methods = FJson::array();
			for (const Core::FField& Field : Model.Fields)
			{
				if (Has(Field.Apps, App))
				{
					Fields.push_back({{"name", NameToText(Field.Name)}, {"added", Field.Apps.front() == App}, {"apps", Field.Apps}});
				}
			}
			for (uint32_t Id = 1; Id < Model.Chains.Num(); ++Id)
			{
				if (Model.Chains.AppsOf(Id).size() > 1 && Has(Model.Chains.AppsOf(Id), App))
				{
					Methods.push_back({{"name", NameToText(Core::MethodName(Id))}, {"apps", Model.Chains.AppsOf(Id)}});
				}
			}
			return {{"model", Model.NameText}, {"made_by", MakerOf(Model)}, {"fields", std::move(Fields)}, {"methods", std::move(Methods)}};
		}

		FJson AnchorsJson(std::string_view Arch)
		{
			FJson Out = FJson::array();
			for (const Core::FChangeAnchor& Anchor : Core::ChangeAnchors(Arch))
			{
				Out.push_back({{"at", Anchor.At}, {"position", Anchor.Position}, {"named", Anchor.bNamed}});
			}
			return Out;
		}

		// The external id of each record of a model, by its id: "module.name".
		std::map<st_id, std::string> ExternalIds(const Strata::FEnv& System, std::string_view Model, const FDomain& More)
		{
			std::map<st_id, std::string> Out;
			for (const FRecordset&& Row : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = std::string(Model)}} && More))
			{
				Out[Row.Get("res_id").AsInt()] = std::string(Row.Get("module").AsStr()) + "." + std::string(Row.Get("name").AsStr());
			}
			return Out;
		}

		// The screens of other apps that `App` changes, and what each change is anchored on.
		FJson ScreenChanges(const Strata::FEnv& Asking, const std::string& App)
		{
			const Strata::FEnv System = Asking.Sudo(); // access: the caller holds Settings (ChangeApps), who reads every screen anyway
			const std::map<st_id, std::string> Own = ExternalIds(System, "ir.ui.view", FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App}});
			std::vector<st_id> Ids;
			Ids.reserve(Own.size());
			for (const auto& [Id, Name] : Own)
			{
				Ids.push_back(Id);
			}
			FJson Out = FJson::array();
			const std::map<st_id, std::string> All = ExternalIds(System, "ir.ui.view", FDomain());
			for (const FRecordset&& View : System["ir.ui.view"].Browse(Ids).Exists())
			{
				const FRecordset Target = View.Related("inherit_id");
				const auto Named = All.find(Target.Id());
				// untested (without): no app here changes a screen of its own, and every screen of the apps has an external id
				if (Target.IsEmpty() || (Named != All.end() && Named->second.starts_with(App + ".")))
				{
					continue; // a screen of its own, or a change of one
				}
				Out.push_back({{"view", Own.at(View.Id())}, {"changes", Named == All.end() ? std::string() : Named->second}, {"model", std::string(View.Get("model").AsStr())}, {"anchors", AnchorsJson(View.Get("arch_db").AsStr())}});
			}
			return Out;
		}

	} // namespace

	FReply WhatItChanges(const FRequest& ClientRequest, const std::string& App)
	{
		const std::vector<Host::FAppInfo> Apps = Host::Apps();
		if (std::ranges::none_of(Apps, [&App](const Host::FAppInfo& Info)
		{ return Info.Name == App && Info.State == "installed"; }))
		{
			RefuseRequest(422, "'" + App + "' is not installed");
		}
		FJson Changes = FJson::array();
		FJson ChangedBy = FJson::array();
		for (const auto& Model : ClientRequest.Env()->ModelRegistry->AllModels())
		{
			const std::string Maker = MakerOf(*Model);
			const std::vector<std::string> Extenders = ExtendersOf(*Model, Maker);
			if (Has(Extenders, App))
			{
				Changes.push_back(ModelChanges(*Model, App));
			}
			for (const std::string& Other : Maker == App ? Extenders : std::vector<std::string>())
			{
				FJson One = ModelChanges(*Model, Other);
				One["app"] = Other;
				ChangedBy.push_back(std::move(One));
			}
		}
		const Strata::FEnv Asking(ClientRequest.Env()->Raw());
		return Reply({{"app", App}, {"models", std::move(Changes)}, {"changed_by", std::move(ChangedBy)}, {"screens", ScreenChanges(Asking, App)}});
	}

} // namespace Strata::Server

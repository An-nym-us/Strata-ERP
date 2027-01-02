// Finding a view and making it ready for a person (FoundViews.h).
#include "views/FoundViews.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/PythonText.h"
#include "models/ModelClass.h"
#include "views/DefaultViews.h"
#include "views/InheritedViews.h"
#include "views/LinkedButtons.h"
#include "views/ServerButtons.h"
#include "views/ViewForUser.h"
#include "views/ViewMarks.h"
#include "views/ViewTexts.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

namespace Strata::Core
{
	namespace
	{
		// What only the host can do for a client: conditions and contexts written
		// as Python lists are also given as JSON (domain-json, context-json), and
		// the texts people read come in the language of the request. Those twins are
		// the host's alone: one a view's author wrote is dropped, not passed on.
		void FinishForClient(pugi::xml_node Node, const FModelClass* Model)
		{
			TranslateNode(Node, Model);
			if (Node.type() != pugi::node_element)
			{
				return;
			}
			if (std::string_view(Node.name()) == "tree")
			{
				RequireWritten(Node.set_name("list"));
			}
			for (const char* Name : {"domain", "context", "filter_domain"})
			{
				const pugi::xml_attribute Written = Node.attribute(Name);
				const std::string Twin = std::string(Name) + "-json";
				std::string Json;
				while (Node.remove_attribute(Twin.c_str()))
				{ // every one of them, should a view kept from before hold the attribute twice
				}
				if ((Written != nullptr) && PythonToJson(Written.value(), Json))
				{
					WriteAttribute(Node, Twin.c_str(), Json);
				}
			}
			for (const pugi::xml_node& Child : Node.children())
			{
				FinishForClient(Child, Model);
			}
		}

		// The view with this id, or the one that stands on its own which it changes. One of another model is answered for as one
		// that is not there: whoever asks may not know of that model, and a view's name would tell of it (507).
		FRecordset ViewOfId(const FRecordset& Views, int64_t ViewId, const FModelClass* Model)
		{
			const FRecordset Asked = Views.Browse({ViewId}).Exists();
			FRecordset View = Asked.IsEmpty() ? Asked : RootOf(Asked);
			if (View.IsEmpty() || View.Get("model").IsNull() || View.Get("model").AsStr() != Model->NameText)
			{
				throw FError("there is no view of " + Model->NameText + " with id " + std::to_string(ViewId));
			}
			return View;
		}

		// The view of this type that comes first for a model; none when nobody wrote one.
		FRecordset ViewOfType(const FRecordset& Views, const std::string& Type, const FModelClass* Model)
		{
			// "active" is asked for by name: a request's active_test=false does not bring an archived view back (S24)
			const FRecordset Found = Base::Search(Views, FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model->NameText}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Type}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id"));
			for (uint32_t Index = 0; Index < Found.Num(); ++Index)
			{
				if (!IsExtension(Found[Index]))
				{
					return Found[Index];
				}
			}
			return {};
		}

	} // namespace

	FRecordset OwnChangesTo(const Strata::FEnv& Env, const FRecordset& Root, const FViewKind& Kind, bool bArchived)
	{
		FDomain Wanted{{.Field = "key", .OperatorCode = ST_EQ, .Value = OwnChangesKey}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = Root.IsEmpty() ? FValue() : FValue::Ref(Root.Id())}};
		if (Root.IsEmpty())
		{
			Wanted = Wanted && FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Kind.Model}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Kind.Type}};
		}
		return Base::Search(Env["ir.ui.view"], bArchived ? Wanted.WithArchived() : (Wanted && FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}}));
	}

	void FindView(const Strata::FEnv& Env, const FModelClass* Model, int64_t ViewId, std::string_view AskedType, FFoundView& Found, const FCombineAsked& Asked)
	{
		const FRecordset Views = Env["ir.ui.view"];
		Found.Type = AskedType.empty() ? "form" : AskedType;
		if (Found.Type == "tree")
		{
			Found.Type = "list";
		}
		const FRecordset View = (ViewId != 0) ? ViewOfId(Views, ViewId, Model) : ViewOfType(Views, Found.Type, Model);
		if (View.IsEmpty())
		{
			const FViewKind Kind{.Model = Model->NameText, .Type = Found.Type};
			Found.LeftOut = CombineMadeView(Env, Kind, DefaultArch(Model, Found.Type), OwnChangesTo(Env, Views, Kind), Found.Document, Asked);
			return;
		}
		Found.Id = View.Id();
		Found.Type = std::string(View.Get("type").AsStr());
		Found.LeftOut = CombineView(Env, View, Found.Document, Asked);
	}

	std::string ArchFor(FEnv* Reader, const Strata::FEnv& System, const FFoundView& Found, const FModelClass* Model)
	{
		const pugi::xml_node Top = Found.Document.document_element();
		const bool bForm = Found.Type == "form";
		const std::set<const FModelClass*> Shown = bForm ? ModelsWithButtons(System, Top, Model) : std::set<const FModelClass*>();
		ForgetMarks(Top);
		ForgetRoles(Top);
		RemoveHidden(Reader, Top, Model);
		NumberServerActions(System, Top, *Model);
		FinishForClient(Top, Model);
		if (bForm)
		{
			PutLinkedButtons(Reader, System, Top, Model, Shown);
		}
		return PrintedXml(Top);
	}

} // namespace Strata::Core

// Strata: views. A screen is XML kept in ir.ui.view, and any app can change
// any other app's screen with a view that inherits from it. What a client gets
// is the view with every such change applied, as in Odoo.
#include "views/Views.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/PythonText.h"
#include "models/Definitions.h"
#include "records/Environment.h"
#include "views/DefaultViews.h"
#include "views/InheritedViews.h"
#include "views/LinkedButtons.h"
#include "views/ViewChecks.h"
#include "views/ViewForUser.h"
#include "views/ViewTexts.h"
#include "views/WholeXml.h"

#include <Strata/BaseModels.h>
#include <json.hpp>
#include <pugixml.hpp>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// Checks a view when it is saved: well-formed, its changes find their place, its fields exist.
		constexpr TMethod<void()> CheckXml{"_check_xml"};

		void CheckViews(const TCall<void()>& Self)
		{
			for (uint32_t Index = 0; Index < Self.Num(); ++Index)
			{
				const FRecordset View = Self[Index];
				if (View.Get("arch_db").IsNull() || View.Get("arch_db").AsStr().empty())
				{
					continue; // nothing to draw yet
				}
				const FEntry Env = HostEnv(View);
				try
				{
					CheckView(View);
				}
				catch (const FError&)
				{
					if (Env->UnfitViews == nullptr)
					{
						throw;
					}
					Env->UnfitViews->push_back({.View = View.Id(), .From = {}});
				}
			}
		}

		// ---- what a client gets ----------------------------------------------------------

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

		// The view with this id, or the one that stands on its own which it changes.
		FRecordset ViewOfId(const FRecordset& Views, int64_t ViewId, const FModelClass* Model)
		{
			const FRecordset Asked = Views.Browse({ViewId}).Exists();
			if (Asked.IsEmpty())
			{
				throw FError("there is no view with id " + std::to_string(ViewId));
			}
			FRecordset View = RootOf(Asked);
			if (View.Get("model").IsNull() || View.Get("model").AsStr() != Model->NameText)
			{
				ViewFail(View, "it is not a view of " + Model->NameText);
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

		// A view of a model with every change made to it, before anything is taken out of it for a user.
		struct FFoundView
		{
			FFoundView() = default;
			FFoundView(const FFoundView&) = delete;
			FFoundView& operator=(const FFoundView&) = delete;
			FFoundView(FFoundView&&) = delete;
			FFoundView& operator=(FFoundView&&) = delete;
			~FFoundView() = default;

			pugi::xml_document Document{};
			std::vector<FLeftOutChange> LeftOut{};
			int64_t Id = 0; // 0: made from the model's fields, as nobody wrote one
			std::string Type{};
		};

		// Puts the view asked for into `Found`. The views themselves are the administrators' to change, so they are read as
		// the system, `Env` (as Odoo reads them): who may have one is for the caller to ask.
		void FindView(const Strata::FEnv& Env, const FModelClass* Model, int64_t ViewId, std::string_view AskedType, FFoundView& Found)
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
				const std::string Made = DefaultArch(Model, Found.Type);
				// not fuzzed: the view the server makes itself when a model has none
				ReadXml(Found.Document, Made);
				return;
			}
			Found.Id = View.Id();
			Found.Type = std::string(View.Get("type").AsStr());
			Found.LeftOut = CombineView(Env, View, Found.Document);
		}

		using FViewCall = TCall<FVals(int64_t, std::string_view)>;

		FVals ViewOf(const FViewCall& Self, int64_t ViewId, std::string_view AskedType)
		{
			const FEntry Reader = HostEnv(Self);
			const FModelClass* const Model = ClassOf(Self);
			Self.CheckAccess(EPerm::Read); // whoever may read a model may have its screens
			const Strata::FEnv Env = Self.Env().Sudo();
			FFoundView Found;
			FindView(Env, Model, ViewId, AskedType, Found);
			const pugi::xml_node Top = Found.Document.document_element();
			const bool bForm = Found.Type == "form";
			const std::set<const FModelClass*> Shown = bForm ? ModelsWithButtons(Env, Top, Model) : std::set<const FModelClass*>();
			ForgetRoles(Top);
			RemoveHidden(Reader, Top, Model);
			FinishForClient(Top, Model);
			if (bForm)
			{
				PutLinkedButtons(Reader, Env, Top, Model, Shown);
			}
			return Env.Vals({{"arch", PrintedXml(Top)}, {"id", Found.Id}, {"type", Found.Type}, {"model", Model->NameText}});
		}

		// The view as it is before it is anybody's (Base::WholeView): for the system alone, as it tells which roles there are
		// and what is kept from whom.
		FVals WholeViewOf(const FViewCall& Self, int64_t ViewId, std::string_view AskedType)
		{
			if (!Self.Env().IsSudo())
			{
				throw FAccessError("a view with the roles of its parts is given to the system alone (Sudo())");
			}
			const FModelClass* const Model = ClassOf(Self);
			FFoundView Found;
			FindView(Self.Env(), Model, ViewId, AskedType, Found);
			nlohmann::json LeftOut = nlohmann::json::array();
			for (const FLeftOutChange& One : Found.LeftOut)
			{
				LeftOut.push_back({{"view", One.View.Id()}, {"name", One.View.Get("name").AsStr()}, {"change", One.Index}, {"at", One.At}, {"why", One.Why}});
			}
			return Self.Env().Vals({{"arch", PrintedXml(Found.Document.document_element())}, {"id", Found.Id}, {"type", Found.Type}, {"model", Model->NameText}, {"left_out", LeftOut.dump()}});
		}

	} // namespace

	void DefineViewMethods(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "base"))
			.Method(Base::GetView, [](FViewCall& Self, int64_t ViewId, std::string_view Type)
		{ return ViewOf(Self, ViewId, Type); })
			.Method(Base::WholeView, [](FViewCall& Self, int64_t ViewId, std::string_view Type)
		{ return WholeViewOf(Self, ViewId, Type); });
		FModelBuilder(ModelDefOf(App, "ir.ui.view"))
			.Method(CheckXml, [](TCall<void()>& Self)
		{ CheckViews(Self); })
			.Constrains("_check_xml", {"arch_db", "inherit_id", "model", "type", "mode", "active", "priority", "layer"});
	}

} // namespace Strata::Core

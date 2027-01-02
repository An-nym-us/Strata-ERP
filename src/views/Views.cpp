// Strata: views. A screen is XML kept in ir.ui.view, and any app can change
// any other app's screen with a view that inherits from it. What a client gets
// is the view with every such change applied, as in Odoo.
#include "views/Views.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "models/Definitions.h"
#include "records/Environment.h"
#include "views/FoundViews.h"
#include "views/InheritedViews.h"
#include "views/ViewChecks.h"
#include "views/ViewForUser.h"
#include "views/WholeXml.h"

#include <Strata/BaseModels.h>
#include <json.hpp>

#include <cstdint>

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

		using FViewCall = TCall<FVals(int64_t, std::string_view)>;

		FVals ViewOf(const FViewCall& Self, int64_t ViewId, std::string_view AskedType)
		{
			const FEntry Reader = HostEnv(Self);
			const FModelClass* const Model = ClassOf(Self);
			Self.CheckAccess(EPerm::Read); // whoever may read a model may have its screens
			const Strata::FEnv Env = Self.Env().Sudo();
			// "without_own_changes": the way back into a screen whose own changes went wrong, for those who may change it
			const bool bOwnChanges = !Self.Env().Context("without_own_changes").AsBool() || !HoldsNamed(Reader, {"base.group_system"});
			FFoundView Found;
			FindView(Env, Model, ViewId, AskedType, Found, {.bOwnChanges = bOwnChanges});
			return Env.Vals({{"arch", ArchFor(Reader, Env, Found, Model)}, {"id", Found.Id}, {"type", Found.Type}, {"model", Model->NameText}});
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

		bool AreWindowsThere(const TCall<bool()>& Self)
		{
			const FEntry Reader = HostEnv(Self);
			for (uint32_t Index = 0; Index < Self.Num(); ++Index)
			{
				if (ModelOfWindow(Reader, Self[Index].Id()) == nullptr)
				{
					return false;
				}
			}
			return Self.Num() != 0;
		}

	} // namespace

	void DefineViewMethods(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "base"))
			.Method(Base::GetView, [](FViewCall& Self, int64_t ViewId, std::string_view Type)
		{ return ViewOf(Self, ViewId, Type); })
			.Method(Base::WholeView, [](FViewCall& Self, int64_t ViewId, std::string_view Type)
		{ return WholeViewOf(Self, ViewId, Type); });
		FModelBuilder(ModelDefOf(App, "ir.actions.act_window"))
			.Method(Base::IsWindowThere, [](TCall<bool()>& Self)
		{ return AreWindowsThere(Self); });
		FModelBuilder(ModelDefOf(App, "ir.ui.view"))
			.Method(CheckXml, [](TCall<void()>& Self)
		{ CheckViews(Self); })
			.Constrains("_check_xml", {"arch_db", "inherit_id", "model", "type", "mode", "active", "priority", "layer", "key"});
	}

} // namespace Strata::Core

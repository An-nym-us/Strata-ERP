// Screens as the apps describe them, in Odoo's XML: forms, lists, search panels, kanban boards.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	namespace Detail
	{
		// The name of the outermost element of an XML text: "form" for "<form string=...>".
		inline std::string RootTag(std::string_view Xml)
		{
			for (size_t At = Xml.find('<'); At != std::string_view::npos; At = Xml.find('<', At + 1))
			{
				if (At + 1 < Xml.size() && (Xml.at(At + 1) == '?' || Xml.at(At + 1) == '!'))
				{
					continue; // <?xml ...?> and comments
				}
				const std::string_view Rest = Xml.substr(At + 1);
				return std::string(Rest.substr(0, Rest.find_first_of(" >/\n\t\r")));
			}
			return {};
		}
	} // namespace Detail

	// class View(models.Model):
	//     _name = 'ir.ui.view'
	//
	// A screen, written in Odoo's XML: a form, a list, a search panel, a kanban
	// board. A view with `inherit_id` changes another one, with <xpath> or by
	// naming the element; any app can change any view that way. What a client
	// gets is the view with every such change applied (Base::GetView). A change that
	// says optional="1" is left out when what it names is not there. A view with
	// `layer` holds what people changed on a screen, not an app (ROADMAP 672). One whose key is OwnChangesKey holds what
	// somebody changed of the XML in debug mode: one for each screen, on the view that stands on its own, or, with no
	// inherited view, on the screen Strata makes of a model nobody wrote one for.
	struct FIrUiView : TModel<FIrUiView>
	{
		STRATA_MODEL_CLASS(FIrUiView)
		static constexpr auto _name = "ir.ui.view";
		static constexpr auto _description = "View";
		static constexpr auto _order = "priority, name, id";
		static constexpr auto OwnChangesKey = "strata.own_changes"; // since 19

		FChar Name = Char("name").String("View Name").Required();
		FChar Model = Char("model").Index();
		FChar Key = Char("key").Index();
		FInteger Priority = Integer("priority").String("Sequence").Default(16).Required();
		FSelection Type = Selection("type", {{"list", "List"}, {"form", "Form"}, {"search", "Search"}, {"kanban", "Kanban"}, {"graph", "Graph"}, {"pivot", "Pivot"}, {"calendar", "Calendar"}, {"gantt", "Gantt"}, {"activity", "Activity"}, {"document", "Printed Document"}}).String("View Type").Help("Taken from the view's outermost element when it is not given.");
		Strata::FText ArchDb = Text("arch_db").String("Arch Blob");
		// What data files and people write; it is kept in arch_db.
		Strata::FText Arch = Text("arch").String("View Architecture").Compute("_compute_arch").Inverse("_inverse_arch").Depends({"arch_db"});
		TMany2one<FIrUiView> InheritId = Many2one("inherit_id", "ir.ui.view").String("Inherited View").OnDelete(Restrict).Index();
		TOne2many<FIrUiView> InheritChildrenIds = One2many("inherit_children_ids", "ir.ui.view", "inherit_id").String("Views which inherit from this one");
		FSelection Mode = Selection("mode", {{"primary", "Base view"}, {"extension", "Extension View"}}).String("View inheritance mode").Help("Left empty, a view with an inherited view changes that view (extension), and one without stands on its own (primary). 'primary' on a view with an inherited view makes a new view of its own out of the other.");
		FBoolean Active = Boolean("active").Default(true);
		FBoolean Layer = Boolean("layer").String("Layer").Default(false).Help("The changes of a layer come after those of every other view, one that no longer fits is left out instead of refusing the view, and it can only ask for more roles, never for fewer.");

		STRATA_METHOD("_compute_arch", ComputeArch)
		void ComputeArch_Implementation()
		{
			for (const FIrUiView& View : *this)
			{
				View.Arch = std::string(View.ArchDb);
			}
		}

		STRATA_METHOD("_inverse_arch", InverseArch)
		void InverseArch_Implementation()
		{
			for (const FIrUiView& View : *this)
			{
				const std::string Xml = View.Arch;
				View.ArchDb = Xml;
				if (std::string(View.Type).empty() && static_cast<const FRecordset&>(View).Get("inherit_id").IsNull())
				{
					const std::string Root = Detail::RootTag(Xml);
					View.Type = Root == "tree" ? std::string("list") : Root; // Odoo called lists trees until version 17
				}
			}
		}

		// Whether this view changes another one, rather than standing on its own.
		[[nodiscard]] bool IsExtension() const
		{
			const std::string Said = Mode;
			return Said.empty() ? !static_cast<const FRecordset&>(*this).Get("inherit_id").IsNull() : Said == "extension";
		}

		// What each of these views holds of somebody's own changes to a screen, in their order; "" for any other view, and for
		// one that is switched off.
		static std::vector<std::string> OwnTexts(const FRecordset& Views)
		{
			std::vector<std::string> Texts;
			Texts.reserve(Views.Num());
			for (const FRecordset&& One : Views)
			{
				const bool bOwn = One.Get("key").AsStr() == OwnChangesKey && One.Get("active").AsBool();
				Texts.emplace_back(bOwn ? One.Get("arch_db").AsStr() : std::string_view());
			}
			return Texts;
		}

		// Notes what became of the own changes of these views, which held `Before`.
		static void NoteOwnTexts(const FRecordset& Views, const std::vector<std::string>& Before, const std::vector<std::string>& After);

		STRATA_METHOD("create", OnCreate)
		FRecordset OnCreate_Implementation(FSuper Super, FVals Vals)
		{
			FRecordset Made;
			Env().Atomic([&]
			{
				Made = Super(Vals);
				NoteOwnTexts(Made, std::vector<std::string>(Made.Num()), OwnTexts(Made));
			});
			return Made;
		}

		STRATA_METHOD("write", OnWrite)
		bool OnWrite_Implementation(FSuper Super, FVals Vals)
		{
			bool bDone = false;
			Env().Atomic([&]
			{
				const std::vector<std::string> Before = OwnTexts(*this);
				bDone = Super(Vals);
				NoteOwnTexts(*this, Before, OwnTexts(*this));
			});
			return bDone;
		}

		// A view takes the own changes to it along: they keep no app from being updated or taken away.
		STRATA_METHOD("unlink", OnUnlink)
		bool OnUnlink_Implementation(FSuper Super)
		{
			bool bGone = false;
			Env().Atomic([&]
			{
				const FRecordset Own = Base::Search(Env()[_name], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = OwnChangesKey}, {.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}.WithArchived()) - *this;
				if (!Own.IsEmpty())
				{
					Base::Unlink(Own);
				}
				NoteOwnTexts(*this, OwnTexts(*this), std::vector<std::string>(Num()));
				bGone = Super();
			});
			return bGone;
		}
	};

	// What somebody changed of a screen's XML, each time they did, for whoever administers the database: `arch` is the whole
	// text of their changes from then on, empty where they were taken back. It goes when the screen does. Since 19.
	struct FIrUiViewChange : TModel<FIrUiViewChange>
	{
		STRATA_MODEL_CLASS(FIrUiViewChange)
		static constexpr bool _by_code = true; // written beside the change itself (FIrUiView), by nobody
		static constexpr auto _name = "ir.ui.view.change";
		static constexpr auto _description = "Change of a Screen";
		static constexpr auto _order = "id desc";
		static constexpr auto _rec_name = "model";

		TMany2one<FIrUiView> ViewId = Many2one("view_id", "ir.ui.view").String("Screen").Index().OnDelete(Cascade); // none: the screen is made from the fields
		FChar Model = Char("model").Required().Index();
		FChar Type = Char("type").String("View Type");
		Strata::FText Arch = Text("arch").String("Changes");
	};

	inline void FIrUiView::NoteOwnTexts(const FRecordset& Views, const std::vector<std::string>& Before, const std::vector<std::string>& After)
	{
		// access: the system writes what was done, in the name of who did it
		const FEnv System = Views.Env().Sudo();
		for (uint32_t Index = 0; Index < Views.Num(); ++Index)
		{
			const std::string& Now = After.at(Index);
			if (Before.at(Index) == Now)
			{
				continue;
			}
			const FRecordset View = Views[Index];
			const FRecordset Changes = System["ir.ui.view.change"];
			// Written through `arch` a view is written twice, one inside the other: the inner one has noted it.
			const FRecordset Last = Base::Search(Changes, FDomain{{.Field = "view_id", .OperatorCode = ST_EQ, .Value = View.Get("inherit_id")}, {.Field = "model", .OperatorCode = ST_EQ, .Value = View.Get("model")}, {.Field = "type", .OperatorCode = ST_EQ, .Value = View.Get("type")}}.OrderBy("id desc").Limit(1));
			if (Last.IsEmpty() || Last.Get("arch").AsStr() != Now)
			{
				Base::Create(Changes, System.Vals({{"view_id", View.Get("inherit_id")}, {"model", View.Get("model")}, {"type", View.Get("type")}, {"arch", Now}}));
			}
		}
	}

} // namespace Strata

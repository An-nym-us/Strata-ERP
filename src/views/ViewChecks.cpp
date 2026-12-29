// Checking a view when it is saved (ViewChecks.h): its kind, its fields, and what charts, calendars and documents need.
#include "views/ViewChecks.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "views/DefaultViews.h"
#include "views/InheritedViews.h"
#include "views/LinkedButtons.h"
#include "views/ViewForUser.h"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The first "t-" attribute or <t> of a template in what it walks through.
		struct FTemplateTag : pugi::xml_tree_walker
		{
			std::string Found{};
			bool for_each(pugi::xml_node& Node) override
			{
				const std::string_view Tag = Node.name();
				if (Tag == "t" || Tag == "templates")
				{
					Found = "<" + std::string(Tag) + ">";
				}
				for (const pugi::xml_attribute& Attribute : Node.attributes())
				{
					if (std::string_view(Attribute.name()).starts_with("t-"))
					{
						Found = Attribute.name();
					}
				}
				return Found.empty();
			}
		};

		// Odoo's QWeb, templates whose "t-" attributes are code, is not used here (the owner, 2026-12-12: no
		// layout holds code). A view written with it is refused, and told what to write instead.
		void RefuseTemplateTags(const FRecordset& View, const pugi::xml_node& Top)
		{
			FTemplateTag Finder;
			pugi::xml_node Node = Top;
			Node.traverse(Finder);
			if (!Finder.Found.empty())
			{
				ViewFail(View, "'" + Finder.Found + "' is QWeb, which Strata does not use: a board's card is written in <card> and its menu in <menu>, and a condition is invisible=\"...\"");
			}
		}

		// A smart button names a link of another model to this one, and stands where those are drawn.
		void CheckLinkedButton(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string Name = Node.attribute("name").value();
			if (LinkNamed(*Model.ModelRegistry, &Model, Name).Owner == nullptr)
			{
				ViewLacks(View, "'" + Name + "' is no stored link to '" + Model.NameText + "' for a smart button: write the other model and its field, like sale.order.partner_id");
			}
			if (std::string_view(Node.parent().attribute("name").value()) != "button_box")
			{
				ViewFail(View, "the smart button '" + Name + "' stands in no <div name=\"button_box\">");
			}
		}

		// A button names a method of the model that may be called from outside: the model has it, it is not its app's
		// own (its name does not start with '_'), and it takes no arguments, since a button sends only the records it
		// was pressed on.
		void CheckButton(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string_view Type = Node.attribute("type").value();
			if (Type == "linked" && std::string_view(Node.name()) == "button")
			{
				CheckLinkedButton(View, Node, Model);
			}
			if (Type != "object")
			{
				return;
			}
			const std::string Name = Node.attribute("name").value();
			const st_name NameId = FindPermanentName(Name); // looked up, not added: a refused view must not grow the names the process keeps
			const uint32_t Id = (NameId != 0U) ? MethodFind(NameId) : 0;
			if (!Model.Chains.Has(Id))
			{
				ViewLacks(View, "model '" + Model.NameText + "' has no method '" + Name + "' for a button");
			}
			if (const std::string Why = Model.OnlyForCode(Name, NameId); !Why.empty())
			{
				ViewFail(View, "method '" + Name + "' " + Why + " and cannot be called from a button");
			}
			const uint64_t Signature = MethodSig(Id);
			int Arguments = 0;
			for (uint64_t Codes = Signature >> 4U; Codes != 0U; Codes >>= 4U)
			{
				++Arguments;
			}
			if (Arguments != 0)
			{
				ViewFail(View, "method '" + Name + "' takes " + std::to_string(Arguments) + (Arguments == 1 ? " argument" : " arguments") + ", but a button passes none");
			}
		}

		void GatherForm(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model, std::set<std::string>& Fields, std::vector<pugi::xml_node>& Labels);

		// Every <label> of a form either names, with for, a field of the model that is in the form, or has a string of
		// its own. A form written for the records of a field that lists them is checked for the linked model.
		void CheckLabels(const FRecordset& View, const pugi::xml_node& Form, const FModelClass& Model)
		{
			std::set<std::string> Fields;
			std::vector<pugi::xml_node> Labels;
			GatherForm(View, Form, Model, Fields, Labels);
			for (const pugi::xml_node& Label : Labels)
			{
				const std::string For = Label.attribute("for").value();
				if (For.empty())
				{
					if ((*Label.attribute("string").value()) == 0)
					{
						ViewFail(View, "<label> has neither for nor string");
					}
					continue;
				}
				if (Model.Find(FindPermanentName(For)) < 0)
				{
					ViewLacks(View, "<label for=\"" + For + "\"> names no field of '" + Model.NameText + "'");
				}
				if (!Fields.contains(For))
				{
					ViewFail(View, "<label for=\"" + For + "\"> names a field of '" + Model.NameText + "' that is not in the view");
				}
			}
		}

		void GatherForm(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model, std::set<std::string>& Fields, std::vector<pugi::xml_node>& Labels)
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				const std::string_view Tag = Child.name();
				if (Tag == "label")
				{
					Labels.push_back(Child);
				}
				else if (Tag == "field")
				{
					const char* Name = Child.attribute("name").value();
					Fields.insert(Name);
					const FField* const Field = Model.FieldNamed(FindPermanentName(Name));
					const FModelClass* const Other = (Field != nullptr) ? Field->LinkedModel : nullptr;
					for (const pugi::xml_node& Inner : Child.children())
					{
						if ((Other != nullptr) && std::string_view(Inner.name()) == "form")
						{
							CheckLabels(View, Inner, *Other);
						}
					}
				}
				else
				{
					GatherForm(View, Child, Model, Fields, Labels);
				}
			}
		}

		// Refuses a widget on a kind of field it draws nothing of: an empty place on the screen that nobody is told about.
		void CheckWidget(const FRecordset& View, const pugi::xml_node& Node, const FField& Field)
		{
			// Up to two kinds of field, as each of these has.
			using FKinds = std::array<uint32_t, 2>;
			static constexpr FKinds Number{{ST_F_INT, ST_F_FLOAT}};
			static constexpr FKinds Choice{{ST_F_SELECTION}};
			static constexpr FKinds Several{{ST_F_MANY2MANY, ST_F_ONE2MANY}};
			// Only the widgets that draw a value in a way of their own; any other shows the field as it is.
			static constexpr auto Draws = FixedMap<std::string_view, FKinds>({{"percentpie", Number}, {"float_time", Number}, {"color_picker", {{ST_F_INT}}}, {"kanban_color_picker", {{ST_F_INT}}}, {"priority", Choice}, {"state_selection", Choice}, {"project_task_state_selection", Choice}, {"radio", {{ST_F_SELECTION, ST_F_MANY2ONE}}}, {"statusbar", {{ST_F_SELECTION, ST_F_MANY2ONE}}}, {"remaining_days", {{ST_F_DATE, ST_F_DATETIME}}}, {"next_activity", {{ST_F_DATE, ST_F_DATETIME}}}, {"many2many_tags", Several}, {"many2many_avatar_user", Several}, {"many2one_avatar_user", {{ST_F_MANY2ONE}}}, {"roles", {{ST_F_MANY2MANY}}}, {"role_rights", {{ST_F_JSON}}}, {"job_progress", {{ST_F_JSON}}}});
			const std::string_view Widget = Node.attribute("widget").value();
			const auto Known = Draws.find(Widget);
			if (Known != Draws.end() && std::ranges::find(Known->second, Field.Type) == Known->second.end())
			{
				ViewFail(View, "widget=\"" + std::string(Widget) + "\" cannot draw the field '" + Node.attribute("name").value() + "': it is of another kind");
			}
		}

		// A <filter date="day"> is by a day or moment kept in the table: its months and years are looked for there.
		void CheckDateFilter(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string Name = Node.attribute("date").value();
			if (std::string_view(Node.name()) != "filter" || Name.empty())
			{
				return;
			}
			const FField* const Field = Model.FieldNamed(FindPermanentName(Name));
			if (Field == nullptr)
			{
				ViewLacks(View, "date=\"" + Name + "\" names no field of '" + Model.NameText + "'");
			}
			if (!Field->Stored() || (Field->Type != ST_F_DATE && Field->Type != ST_F_DATETIME))
			{
				ViewFail(View, "date=\"" + Name + "\" is not a stored date or moment");
			}
		}

		// Every <field> names a field of the model; inside a field that lists records, of that other model.
		// A <chatter/> needs a model that has one.
		void CheckFields(const FRecordset& View, const pugi::xml_node& Node, const FModelClass& Model)
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				if (Child.type() != pugi::node_element)
				{
					continue;
				}
				CheckButton(View, Child, Model);
				CheckDateFilter(View, Child, Model);
				if (std::string_view(Child.name()) != "field")
				{
					if (std::string_view(Child.name()) == "chatter" && !HasChatter(&Model))
					{
						ViewLacks(View, "model '" + Model.NameText + "' has no chatter: it does not inherit mail.thread or mail.activity.mixin");
					}
					CheckFields(View, Child, Model);
					continue;
				}
				const char* Name = Child.attribute("name").value();
				const FField* const Field = Model.FieldNamed(FindPermanentName(Name)); // looked up, not added: a name nobody has is no field
				if (Field == nullptr)
				{
					ViewLacks(View, "model '" + Model.NameText + "' has no field '" + Name + "'");
				}
				CheckWidget(View, Child, *Field);
				const FModelClass* const Other = Field->LinkedModel;
				for (const pugi::xml_node& Inner : Child.children())
				{
					if ((Other != nullptr) && Inner.type() == pugi::node_element && IsSubview(Inner.name()))
					{
						CheckFields(View, Inner, *Other);
					}
				}
			}
		}

		// What a <graph> or <pivot> measures is a number kept in the table, and what it groups by is kept
		// there too: the database does the adding up.
		void CheckTotals(const FRecordset& View, const pugi::xml_node& Root, const FModelClass& Model)
		{
			for (const pugi::xml_node& Child : Root.children("field"))
			{
				const std::string Name = Child.attribute("name").value();
				const std::string_view Use = Child.attribute("type").value();
				const std::string_view Part = Child.attribute("interval").value();
				const FField& Field = Model.RequireField(FindPermanentName(Name));
				const bool bNumber = Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT || Field.Type == ST_F_MONETARY;
				if (!Use.empty() && Use != "measure" && Use != "row" && Use != "col")
				{
					ViewFail(View, "field '" + Name + "' has type=\"" + std::string(Use) + R"(": it is "measure", "row" or "col")");
				}
				if (Use == "measure" && (!bNumber || !Field.Stored()))
				{
					ViewFail(View, "field '" + Name + "' cannot be a measure: only a stored number can be added up");
				}
				if (!Use.empty() && !Field.Stored() && Field.Type != ST_F_MANY2MANY)
				{
					ViewFail(View, "records cannot be grouped by '" + Name + "': it is not stored");
				}
				static constexpr auto Known = FixedSet<std::string_view>({"hour", "day", "week", "month", "quarter", "year"});
				const bool bDate = Field.Type == ST_F_DATETIME || (Field.Type == ST_F_DATE && Part != "hour");
				if (!Part.empty() && (!bDate || !Known.contains(Part)))
				{
					ViewFail(View, "field '" + Name + "' has interval=\"" + std::string(Part) + "\": a date is grouped by day, week, month, quarter or year, a moment by hour as well");
				}
			}
		}

		// Where a <calendar> or <gantt> puts a record in time, what colours it and, in a <gantt>, how far it
		// is, what it waits for, what it is part of, whether it is done and when it was planned first: each a field of the
		// model that can say so.
		class FTimesCheck
		{
		public:
			FTimesCheck(const FRecordset& InView, const pugi::xml_node& InRoot, const FModelClass& InModel) noexcept
				: View(&InView), Root(InRoot), Model(&InModel)
			{
			}

			void CheckAll() const
			{
				CheckEachField();
				const FField& First = RequirePointed(Named("date_start", true));
				const FField* Last = Named("date_stop", false);
				if ((Last != nullptr) && Last->Type != First.Type)
				{
					ViewFail(*View, "date_start and date_stop are two days or two moments, not one of each");
				}
				CheckFirstPlan(First);
				CheckScales();
			}

		private:
			const FRecordset* View;
			pugi::xml_node Root;
			const FModelClass* Model;

			// The field an attribute names; null when it says nothing and need not.
			const FField* Named(const char* Attribute, bool bNeeded) const
			{
				const std::string_view Name = Root.attribute(Attribute).value();
				if (Name.empty() && !bNeeded)
				{
					return nullptr;
				}
				const FField* const Field = Model->FieldNamed(FindPermanentName(Name));
				if (Field == nullptr)
				{
					ViewLacks(*View, std::string(Attribute) + "=\"" + std::string(Name) + "\" names no field of '" + Model->NameText + "'");
				}
				return Field;
			}

			template <typename FitsType>
			void Check(const char* Attribute, bool bNeeded, const char* What, const FitsType& Fits) const
			{
				const FField* Field = Named(Attribute, bNeeded);
				if (Field && !Fits(*Field))
				{
					ViewFail(*View, std::string(Attribute) + "=\"" + Root.attribute(Attribute).value() + "\" is not " + What);
				}
			}

			void CheckEachField() const
			{
				const auto Dated = [](const FField& Field) noexcept
				{ return Field.Stored() && (Field.Type == ST_F_DATE || Field.Type == ST_F_DATETIME); };
				const auto Number = [](const FField& Field) noexcept
				{ return Field.Stored() && (Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT); };
				const bool bGantt = std::string_view(Root.name()) == "gantt";
				Check("date_start", true, "a stored date or moment", Dated);
				Check("date_stop", bGantt, "a stored date or moment", Dated);
				Check("date_delay", false, "a stored number of hours", Number);
				Check("all_day", false, "a stored yes or no", [](const FField& Field) noexcept
				{ return Field.Stored() && Field.Type == ST_F_BOOL; });
				Check("color", false, "a whole number, a choice or a link to one record", [](const FField& Field) noexcept
				{ return Field.Type == ST_F_INT || Field.Type == ST_F_SELECTION || Field.Type == ST_F_MANY2ONE; });
				Check("progress", false, "a number", [](const FField& Field) noexcept
				{ return Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT; });
				const auto Waits = [this](const FField& Field) noexcept
				{ return Field.Type == ST_F_MANY2MANY && Field.LinkedModel == Model; };
				Check("dependency_field", false, "a list of records of the same model", Waits);
				Check("dependency_inverted_field", false, "a list of records of the same model", Waits);
				Check("whole_field", false, "a stored link to one record", [](const FField& Field) noexcept
				{ return Field.Stored() && Field.Type == ST_F_MANY2ONE; });
				Check("done_field", false, "a yes or no, date or moment to search by, which has a value once a record is done", [&Dated](const FField& Field) noexcept
				{ return Dated(Field) || (Field.Type == ST_F_BOOL && (Field.Stored() || !Field.SearchMethod.empty())); });
			}

			// The dates planned first: both or neither, kept as the dates of now are.
			void CheckFirstPlan(const FField& Start) const
			{
				if (Root.attribute("first_date_start").empty() != Root.attribute("first_date_stop").empty())
				{
					ViewFail(*View, "first_date_start and first_date_stop go together");
				}
				for (const char* Attribute : {"first_date_start", "first_date_stop"})
				{
					Check(Attribute, false, "stored as date_start is", [&Start](const FField& Field) noexcept
					{ return Field.Stored() && Field.Type == Start.Type; });
				}
			}

			void CheckScales() const
			{
				static constexpr auto Scales = FixedSet<std::string_view>({"year", "quarter", "month", "week", "day", "hour"});
				for (const char* Attribute : {"mode", "default_scale"})
				{
					const std::string_view Scale = Root.attribute(Attribute).value();
					if (!Scale.empty() && !Scales.contains(Scale))
					{
						ViewFail(*View, std::string(Attribute) + "=\"" + std::string(Scale) + "\" is none of year, quarter, month, week, day and hour");
					}
				}
			}
		};

		// What a <document> says of the whole: whom it is written to is a contact, and roles are for its parts, since whoever may
		// read a record may print it.
		void CheckDocument(const FRecordset& View, const pugi::xml_node& Root, const FModelClass& Model)
		{
			if (Root.attribute("groups") != nullptr)
			{
				ViewFail(View, "groups on the outermost <document> would keep it from nobody: write it on the parts inside");
			}
			const std::string Name = Root.attribute("address").value();
			const FField* const Field = Name.empty() ? nullptr : Model.FieldNamed(FindPermanentName(Name));
			const FModelClass* const Linked = (Field != nullptr) ? Field->LinkedModel : nullptr;
			if (!Name.empty() && ((Linked == nullptr) || Linked->NameText != "res.partner"))
			{
				ViewFail(View, "address=\"" + Name + "\" names no link of '" + Model.NameText + "' to a contact");
			}
		}

		// A view of this model, all of it: `Top` is its outermost element.
		void CheckAgainstModel(const FRecordset& View, const pugi::xml_node& Top, const FModelClass& Model)
		{
			const std::string_view Tag = Top.name();
			CheckFields(View, Top, Model);
			if (Tag == "form")
			{
				CheckLabels(View, Top, Model);
			}
			if (Tag == "graph" || Tag == "pivot")
			{
				CheckTotals(View, Top, Model);
			}
			if (Tag == "activity" && Model.Find(FindPermanentName("activity_ids")) < 0)
			{
				ViewLacks(View, "model '" + Model.NameText + "' has no activities: it does not inherit mail.activity.mixin");
			}
			if (Tag == "calendar" || Tag == "gantt")
			{
				FTimesCheck(View, Top, Model).CheckAll();
			}
			if (Tag == "document")
			{
				CheckDocument(View, Top, Model);
			}
		}

	} // namespace

	void CheckView(const FRecordset& View)
	{
		if (View.Get("layer").AsBool() && !IsExtension(View))
		{
			ViewFail(View, "a layer is changes to another view; one that stands on its own cannot be one");
		}
		const FRecordset Root = RootOf(View);
		pugi::xml_document Document;
		CombineView(View.Env(), Root, Document);
		CheckWhole(View, Root, Document.document_element());
	}

	void CheckWhole(const FRecordset& View, const FRecordset& Root, const pugi::xml_node& Top)
	{
		const std::string ModelName = Root.Get("model").IsNull() ? std::string() : std::string(Root.Get("model").AsStr());
		const std::string Type = Root.Get("type").IsNull() ? std::string() : std::string(Root.Get("type").AsStr());
		const std::string_view Tag = Top.name();
		if (!Type.empty() && Tag != Type && !(Type == "list" && Tag == "tree"))
		{
			ViewFail(View, "it is a <" + std::string(Tag) + ">, but its type says '" + Type + "'");
		}
		if (Top.attribute("and_groups") != nullptr)
		{
			ViewFail(View, "and_groups on the outermost element would keep it from nobody: write it on the parts inside");
		}
		if (ModelName.empty())
		{
			return;
		}
		RefuseTemplateTags(View, Top);
		const FModelClass* Model = HostEnv(View)->ModelRegistry->Get(FindPermanentName(ModelName));
		if (Model == nullptr)
		{
			ViewFail(View, "there is no model '" + ModelName + "' (is the app that has it in \"depends\"?)");
		}
		CheckAgainstModel(View, Top, *Model);
	}

} // namespace Strata::Core

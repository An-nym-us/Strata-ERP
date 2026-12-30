// Checking a view when it is saved (ViewChecks.h): its kind, its fields, and what charts, calendars and documents need.
#include "views/ViewChecks.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "records/Environment.h"
#include "views/DefaultViews.h"
#include "views/InheritedViews.h"
#include "views/LinkedButtons.h"
#include "views/OwnText.h"
#include "views/ViewForUser.h"
#include "views/ViewMarks.h"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The view being checked, and for whom. What is wrong with it is told with the marks of the element that is (ViewMarks.h).
		class FChecking
		{
		public:
			FChecking(const FRecordset& InView, FEnv* InAsker) noexcept
				: View(&InView), Asker(InAsker)
			{
			}

			[[noreturn]] void Fail(const pugi::xml_node& Node, const std::string& Why) const
			{
				ViewFail(*View, Why, MarksOf(Node));
			}
			// The same where it names what is not there (FMissingPart).
			[[noreturn]] void Lacks(const pugi::xml_node& Node, const std::string& What) const
			{
				ViewLacks(*View, What, MarksOf(Node));
			}

			// The field, or the link of another model, that an element names; none where there is none. For the changes being edited
			// one that is kept from whoever makes them is none either: every check asks here, so it is refused in the same words.
			const FField* FieldNamed(const FModelClass& Model, std::string_view Name, const pugi::xml_node& Node) const
			{
				const FField* const Field = Model.FieldNamed(FindPermanentName(Name)); // looked up, not added: a name nobody has is no field
				return Field != nullptr && IsAsked(Node) && !FieldShown(Asker, &Model, *Field) ? nullptr : Field;
			}
			// The field a <field> shows. In a document it may be one of a linked record, along links to one record: "product_id.barcode".
			const FField* FieldShownBy(const FModelClass& Model, std::string_view Name, const pugi::xml_node& Node) const
			{
				const size_t DotAt = Name.find('.');
				if (DotAt == std::string_view::npos || std::string_view(Node.root().first_child().name()) != "document")
				{
					return FieldNamed(Model, Name, Node);
				}
				const FField* const Link = FieldNamed(Model, Name.substr(0, DotAt), Node);
				return Link != nullptr && Link->Type == ST_F_MANY2ONE ? FieldShownBy(*Link->LinkedModel, Name.substr(DotAt + 1), Node) : nullptr;
			}
			bool HasLink(const FModelClass& Model, std::string_view Name, const pugi::xml_node& Node) const
			{
				const FLinkFrom Link = LinkNamed(*Model.ModelRegistry, &Model, Name);
				return Link.Owner != nullptr && (!IsAsked(Node) || IsLinkShown(Asker, Link));
			}

		private:
			const FRecordset* View;
			FEnv* Asker;

			// Whether an element is of the changes somebody is making just now.
			bool IsAsked(const pugi::xml_node& Node) const
			{
				return Asker != nullptr && OwnLineIn(MarksOf(Node)) != 0;
			}
		};

		// The first "t-" attribute or <t> of a template in what it walks through.
		struct FTemplateTag : pugi::xml_tree_walker
		{
			std::string Found{};
			pugi::xml_node At{};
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
				At = Node;
				return Found.empty();
			}
		};

		// Odoo's QWeb, templates whose "t-" attributes are code, is not used here (the owner, 2026-12-12: no
		// layout holds code). A view written with it is refused, and told what to write instead.
		void RefuseTemplateTags(const FChecking& Of, const pugi::xml_node& Top)
		{
			FTemplateTag Finder;
			pugi::xml_node Node = Top;
			Node.traverse(Finder);
			if (!Finder.Found.empty())
			{
				Of.Fail(Finder.At, "'" + Finder.Found + "' is QWeb, which Strata does not use: a board's card is written in <card> and its menu in <menu>, and a condition is invisible=\"...\"");
			}
		}

		// A smart button names a link of another model to this one, and stands where those are drawn.
		void CheckLinkedButton(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string Name = Node.attribute("name").value();
			if (!Of.HasLink(Model, Name, Node))
			{
				Of.Lacks(Node, "'" + Name + "' is no stored link to '" + Model.NameText + "' for a smart button: write the other model and its field, like sale.order.partner_id");
			}
			if (std::string_view(Node.parent().attribute("name").value()) != "button_box")
			{
				Of.Fail(Node, "the smart button '" + Name + "' stands in no <div name=\"button_box\">");
			}
		}

		// A button that gets a letter ready (letters.js of the client): name="..." is the ready-made text and document="..." the
		// record's own document, each written %(app.id)d. The letter is shown in the chatter, so the form has one.
		void CheckLetterButton(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const auto IsNumber = [&Node](const char* Name)
			{
				const std::string_view Given = Node.attribute(Name).value();
				return Given.empty() || WholeNumber(Given).value_or(0) > 0;
			};
			if (!IsNumber("name") || !IsNumber("document"))
			{
				Of.Fail(Node, R"(a button of type "email" names a ready-made text and a document by their numbers: write name="%(app.text)d" document="%(app.document)d")");
			}
			bool bInForm = false;
			for (pugi::xml_node Above = Node.parent(); !Above.empty() && std::string_view(Above.name()) != "field"; Above = Above.parent())
			{
				bInForm = bInForm || (std::string_view(Above.name()) == "form" && !Above.child("chatter").empty());
			}
			if (!bInForm || Model.FieldNamed(FindPermanentName("message_ids")) == nullptr)
			{
				Of.Fail(Node, "a button of type \"email\" stands in a form that has a <chatter/>, where the letter is written");
			}
		}

		// A button that prints: name="..." is the document, written %(app.id)d, and records="..." a field that lists the records to print,
		// where they are not the form's own.
		void CheckPrintButton(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			if (WholeNumber(Node.attribute("name").value()).value_or(0) <= 0)
			{
				Of.Fail(Node, R"(a button of type "print" names a document by its number: write name="%(app.document)d")");
			}
			const std::string Records = Node.attribute("records").value();
			const FField* const Field = Records.empty() ? nullptr : Of.FieldNamed(Model, Records, Node);
			if (!Records.empty() && (Field == nullptr || !IsMany(Field->Type)))
			{
				Of.Lacks(Node, "'" + Records + "' is no field of '" + Model.NameText + "' that lists records to print");
			}
		}

		// A button names a method of the model that may be called from outside: the model has it, it is not its app's
		// own (its name does not start with '_'), and it takes no arguments, since a button sends only the records it
		// was pressed on.
		void CheckButton(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string_view Type = Node.attribute("type").value();
			if (Type == "linked" && std::string_view(Node.name()) == "button")
			{
				CheckLinkedButton(Of, Node, Model);
			}
			if (Type == "email")
			{
				CheckLetterButton(Of, Node, Model);
			}
			if (Type == "print")
			{
				CheckPrintButton(Of, Node, Model);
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
				Of.Lacks(Node, "model '" + Model.NameText + "' has no method '" + Name + "' for a button");
			}
			if (const std::string Why = Model.OnlyForCode(Name, NameId); !Why.empty())
			{
				Of.Fail(Node, "method '" + Name + "' " + Why + " and cannot be called from a button");
			}
			const uint64_t Signature = MethodSig(Id);
			int Arguments = 0;
			for (uint64_t Codes = Signature >> 4U; Codes != 0U; Codes >>= 4U)
			{
				++Arguments;
			}
			if (Arguments != 0)
			{
				Of.Fail(Node, "method '" + Name + "' takes " + std::to_string(Arguments) + (Arguments == 1 ? " argument" : " arguments") + ", but a button passes none");
			}
		}

		void GatherForm(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model, std::set<std::string>& Fields, std::vector<pugi::xml_node>& Labels);

		// Every <label> of a form either names, with for, a field of the model that is in the form, or has a string of
		// its own. A form written for the records of a field that lists them is checked for the linked model.
		void CheckLabels(const FChecking& Of, const pugi::xml_node& Form, const FModelClass& Model)
		{
			std::set<std::string> Fields;
			std::vector<pugi::xml_node> Labels;
			GatherForm(Of, Form, Model, Fields, Labels);
			for (const pugi::xml_node& Label : Labels)
			{
				const std::string For = Label.attribute("for").value();
				if (For.empty())
				{
					if ((*Label.attribute("string").value()) == 0)
					{
						Of.Fail(Label, "<label> has neither for nor string");
					}
					continue;
				}
				if (Of.FieldNamed(Model, For, Label) == nullptr)
				{
					Of.Lacks(Label, "<label for=\"" + For + "\"> names no field of '" + Model.NameText + "'");
				}
				if (!Fields.contains(For))
				{
					Of.Fail(Label, "<label for=\"" + For + "\"> names a field of '" + Model.NameText + "' that is not in the view");
				}
			}
		}

		void GatherForm(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model, std::set<std::string>& Fields, std::vector<pugi::xml_node>& Labels)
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
							CheckLabels(Of, Inner, *Other);
						}
					}
				}
				else
				{
					GatherForm(Of, Child, Model, Fields, Labels);
				}
			}
		}

		// Refuses a widget on a kind of field it draws nothing of: an empty place on the screen that nobody is told about.
		void CheckWidget(const FChecking& Of, const pugi::xml_node& Node, const FField& Field)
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
				Of.Fail(Node, "widget=\"" + std::string(Widget) + "\" cannot draw the field '" + Node.attribute("name").value() + "': it is of another kind");
			}
		}

		// A <filter date="day"> is by a day or moment kept in the table: its months and years are looked for there.
		void CheckDateFilter(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			const std::string Name = Node.attribute("date").value();
			if (std::string_view(Node.name()) != "filter" || Name.empty())
			{
				return;
			}
			const FField* const Field = Of.FieldNamed(Model, Name, Node);
			if (Field == nullptr)
			{
				Of.Lacks(Node, "date=\"" + Name + "\" names no field of '" + Model.NameText + "'");
			}
			if (!Field->Stored() || (Field->Type != ST_F_DATE && Field->Type != ST_F_DATETIME))
			{
				Of.Fail(Node, "date=\"" + Name + "\" is not a stored date or moment");
			}
		}

		// Every <field> names a field of the model; inside a field that lists records, of that other model.
		// A <chatter/> needs a model that has one.
		void CheckFields(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model)
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				if (Child.type() != pugi::node_element)
				{
					continue;
				}
				CheckButton(Of, Child, Model);
				CheckDateFilter(Of, Child, Model);
				if (std::string_view(Child.name()) != "field")
				{
					if (std::string_view(Child.name()) == "chatter" && !HasChatter(&Model))
					{
						Of.Lacks(Child, "model '" + Model.NameText + "' has no chatter: it does not inherit mail.thread or mail.activity.mixin");
					}
					CheckFields(Of, Child, Model);
					continue;
				}
				const char* Name = Child.attribute("name").value();
				const FField* const Field = Of.FieldShownBy(Model, Name, Child);
				if (Field == nullptr)
				{
					Of.Lacks(Child, "model '" + Model.NameText + "' has no field '" + Name + "'");
				}
				CheckWidget(Of, Child, *Field);
				const FModelClass* const Other = Field->LinkedModel;
				for (const pugi::xml_node& Inner : Child.children())
				{
					if ((Other != nullptr) && Inner.type() == pugi::node_element && IsSubview(Inner.name()))
					{
						CheckFields(Of, Inner, *Other);
					}
				}
			}
		}

		// What a <graph> or <pivot> measures is a number kept in the table, and what it groups by is kept
		// there too: the database does the adding up.
		void CheckTotals(const FChecking& Of, const pugi::xml_node& Root, const FModelClass& Model)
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
					Of.Fail(Child, "field '" + Name + "' has type=\"" + std::string(Use) + R"(": it is "measure", "row" or "col")");
				}
				if (Use == "measure" && (!bNumber || !Field.Stored()))
				{
					Of.Fail(Child, "field '" + Name + "' cannot be a measure: only a stored number can be added up");
				}
				if (!Use.empty() && !Field.Stored() && Field.Type != ST_F_MANY2MANY)
				{
					Of.Fail(Child, "records cannot be grouped by '" + Name + "': it is not stored");
				}
				static constexpr auto Known = FixedSet<std::string_view>({"hour", "day", "week", "month", "quarter", "year"});
				const bool bDate = Field.Type == ST_F_DATETIME || (Field.Type == ST_F_DATE && Part != "hour");
				if (!Part.empty() && (!bDate || !Known.contains(Part)))
				{
					Of.Fail(Child, "field '" + Name + "' has interval=\"" + std::string(Part) + "\": a date is grouped by day, week, month, quarter or year, a moment by hour as well");
				}
			}
		}

		// Where a <calendar> or <gantt> puts a record in time, what colours it and, in a <gantt>, how far it
		// is, what it waits for, what it is part of, whether it is done and when it was planned first: each a field of the
		// model that can say so.
		class FTimesCheck
		{
		public:
			FTimesCheck(const FChecking& InOf, const pugi::xml_node& InRoot, const FModelClass& InModel) noexcept
				: Of(&InOf), Root(InRoot), Model(&InModel)
			{
			}

			void CheckAll() const
			{
				CheckEachField();
				const FField& First = RequirePointed(Named("date_start", true));
				const FField* Last = Named("date_stop", false);
				if ((Last != nullptr) && Last->Type != First.Type)
				{
					Of->Fail(Root, "date_start and date_stop are two days or two moments, not one of each");
				}
				CheckFirstPlan(First);
				CheckScales();
			}

		private:
			const FChecking* Of;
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
				const FField* const Field = Of->FieldNamed(*Model, Name, Root);
				if (Field == nullptr)
				{
					Of->Lacks(Root, std::string(Attribute) + "=\"" + std::string(Name) + "\" names no field of '" + Model->NameText + "'");
				}
				return Field;
			}

			template <typename FitsType>
			void Check(const char* Attribute, bool bNeeded, const char* What, const FitsType& Fits) const
			{
				const FField* Field = Named(Attribute, bNeeded);
				if (Field && !Fits(*Field))
				{
					Of->Fail(Root, std::string(Attribute) + "=\"" + Root.attribute(Attribute).value() + "\" is not " + What);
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
					Of->Fail(Root, "first_date_start and first_date_stop go together");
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
						Of->Fail(Root, std::string(Attribute) + "=\"" + std::string(Scale) + "\" is none of year, quarter, month, week, day and hour");
					}
				}
			}
		};

		// What a <document> says of the whole: whom it is written to is a contact, and roles are for its parts, since whoever may
		// read a record may print it.
		void CheckDocument(const FChecking& Of, const pugi::xml_node& Root, const FModelClass& Model)
		{
			if (Root.attribute("groups") != nullptr)
			{
				Of.Fail(Root, "groups on the outermost <document> would keep it from nobody: write it on the parts inside");
			}
			const std::string Name = Root.attribute("address").value();
			const FField* const Field = Name.empty() ? nullptr : Of.FieldNamed(Model, Name, Root);
			const FModelClass* const Linked = (Field != nullptr) ? Field->LinkedModel : nullptr;
			if (!Name.empty() && ((Linked == nullptr) || Linked->NameText != "res.partner"))
			{
				Of.Fail(Root, "address=\"" + Name + "\" names no link of '" + Model.NameText + "' to a contact");
			}
		}

		// A view of this model, all of it: `Top` is its outermost element.
		void CheckAgainstModel(const FChecking& Of, const pugi::xml_node& Top, const FModelClass& Model)
		{
			const std::string_view Tag = Top.name();
			CheckFields(Of, Top, Model);
			if (Tag == "form")
			{
				CheckLabels(Of, Top, Model);
			}
			if (Tag == "graph" || Tag == "pivot")
			{
				CheckTotals(Of, Top, Model);
			}
			if (Tag == "activity" && Model.Find(FindPermanentName("activity_ids")) < 0)
			{
				Of.Lacks(Top, "model '" + Model.NameText + "' has no activities: it does not inherit mail.activity.mixin");
			}
			if (Tag == "calendar" || Tag == "gantt")
			{
				FTimesCheck(Of, Top, Model).CheckAll();
			}
			if (Tag == "document")
			{
				CheckDocument(Of, Top, Model);
			}
		}

	} // namespace

	void CheckView(const FRecordset& View)
	{
		pugi::xml_document Document;
		if (IsOwnChanges(View))
		{
			CheckOwnView(View);
			if (View.Get("inherit_id").IsNull())
			{ // changes to a screen made from the fields: they are left out where they do not fit, as a layer's are
				return;
			}
		}
		if (View.Get("layer").AsBool() && !IsExtension(View))
		{
			ViewFail(View, "a layer is changes to another view; one that stands on its own cannot be one");
		}
		const FRecordset Root = RootOf(View);
		CombineView(View.Env(), Root, Document);
		CheckWhole(View, KindOf(Root), Document.document_element());
	}

	void CheckWhole(const FRecordset& View, const FViewKind& Kind, const pugi::xml_node& Top, FEnv* Asker)
	{
		const FChecking Of(View, Asker);
		const std::string_view Tag = Top.name();
		if (!Kind.Type.empty() && Tag != Kind.Type && !(Kind.Type == "list" && Tag == "tree"))
		{
			Of.Fail(Top, "it is a <" + std::string(Tag) + ">, but its type says '" + Kind.Type + "'");
		}
		if (Top.attribute("and_groups") != nullptr)
		{
			Of.Fail(Top, "and_groups on the outermost element would keep it from nobody: write it on the parts inside");
		}
		if (Kind.Model.empty())
		{
			return;
		}
		RefuseTemplateTags(Of, Top);
		const FModelClass* Model = HostEnv(View)->ModelRegistry->Get(FindPermanentName(Kind.Model));
		if (Model == nullptr)
		{
			Of.Fail(Top, "there is no model '" + Kind.Model + "' (is the app that has it in \"depends\"?)");
		}
		CheckAgainstModel(Of, Top, *Model);
	}

} // namespace Strata::Core

// Taking out of a view what is not there for a user (ViewForUser.h): nothing says that it was there.
#include "views/ViewForUser.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "views/LinkedButtons.h"
#include "views/ServerButtons.h"
#include "views/ViewChanger.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{

	bool IsSubview(std::string_view Tag) noexcept
	{
		return Tag == "list" || Tag == "tree" || Tag == "form" || Tag == "kanban" || Tag == "graph" || Tag == "pivot" || Tag == "calendar" || Tag == "gantt" || Tag == "activity" || Tag == "search" || Tag == "document";
	}

	void ForgetRoles(pugi::xml_node Node)
	{
		for (const char* Name : {"groups", "and_groups"})
		{
			while (Node.remove_attribute(Name))
			{ // every one of them, should a view kept from before hold the attribute twice
			}
		}
	}

	namespace
	{
		// What a quoted text in a condition, domain or context is, by where it stands.
		enum class EQuoted : uint8_t
		{
			Value,    // a value: compared with, or given
			Field,    // the field of a domain's condition: the first of ( ) or of [ ] inside [ ]
			Key,      // a context's key
			UnderKey, // anything given for a context's key, however deep
		};

		// The model whose records the field at the end of a path leads to ("partner_id.country_id"); null for a path to anything else.
		const FModelClass* LedToBy(const FModelClass* Of, std::string_view Path)
		{
			for (const std::string& Step : Split(Path, '.'))
			{
				const FField* const Field = Of == nullptr ? nullptr : Of->FieldNamed(FindPermanentName(Step));
				Of = Field == nullptr ? nullptr : Field->LinkedModel;
			}
			return Of;
		}

		// Follows the brackets of a condition, domain or context, one sign or word at a time, and tells what stands next, and of which
		// model the fields are that are named there: those of the conditions after an "any" are of the records its field leads to.
		class FWhereQuoted
		{
		public:
			explicit FWhereQuoted(const FModelClass* InAsked) noexcept
				: Asked(InAsked)
			{
			}

			[[nodiscard]] const FModelClass* Of() const noexcept
			{
				return Open.empty() ? Asked : Open.back().Of;
			}

			[[nodiscard]] EQuoted Now() const
			{
				if (Open.empty())
				{
					return EQuoted::Value;
				}
				const FLevel& Top = Open.back();
				if (Top.Sign == '{')
				{
					return Top.bAfterColon ? EQuoted::UnderKey : EQuoted::Key;
				}
				if (Top.bUnderKey)
				{
					return EQuoted::UnderKey;
				}
				const bool bLeaf = Top.Sign == '(' || (Open.size() > 1 && Open.at(Open.size() - 2).Sign == '[');
				return Top.bFirst && bLeaf ? EQuoted::Field : EQuoted::Value;
			}

			// A quoted text, which may name a field.
			void ReadText(std::string_view Text)
			{
				const EQuoted Where = Now();
				Read('\'');
				const FModelClass* const Linked = Where == EQuoted::Field || Where == EQuoted::UnderKey ? LedToBy(Of(), Text) : nullptr;
				if (Linked != nullptr)
				{
					Open.back().LeadsTo = Linked; // only inside brackets a text is one of the two
				}
			}

			// `Sign`: a bracket, a comma or a colon; any other (the first letter of a word or quoted text) is an item.
			void Read(char Sign)
			{
				if (Sign == '(' || Sign == '[' || Sign == '{')
				{
					const bool bUnderKey = Now() == EQuoted::UnderKey;
					const FModelClass* const Linked = Open.empty() ? nullptr : Open.back().LeadsTo;
					Open.push_back({.Sign = Sign, .bFirst = true, .bAfterColon = false, .bUnderKey = bUnderKey, .Of = Linked != nullptr ? Linked : Of(), .LeadsTo = nullptr});
				}
				else if ((Sign == ')' || Sign == ']' || Sign == '}') && !Open.empty())
				{
					Open.pop_back();
					Item();
				}
				else if (Sign == ',' && !Open.empty())
				{
					Open.back().bAfterColon = false;
				}
				else if (Sign == ':' && !Open.empty())
				{
					Open.back().bAfterColon = true;
				}
				else if (std::isspace(NumberCutTo<unsigned char>(Sign)) == 0)
				{
					Item();
				}
			}

		private:
			struct FLevel
			{
				char Sign;
				bool bFirst;      // nothing read in it yet
				bool bAfterColon; // in { }: a key's value comes
				bool bUnderKey;   // inside what a context's key is given
				const FModelClass* Of;
				const FModelClass* LeadsTo; // by the last field named in it that leads to any
			};
			const FModelClass* Asked;
			std::vector<FLevel> Open{};

			void Item() noexcept
			{
				if (!Open.empty())
				{
					Open.back().bFirst = false;
				}
			}
		};

		// A quoted text as the browser reads it (client/src/views/pyexpr.js): a backslash makes the letter after it one of the
		// text, a quote too.
		struct FQuotedText
		{
			std::string Text{};   // without the backslashes
			size_t End = 0;       // the place after its closing quote
			bool bClosed = false; // or it goes to the end of the source, and nobody can read it
		};
		FQuotedText ReadQuotedText(std::string_view Source, size_t At)
		{
			const char Quote = Source.at(At);
			FQuotedText Out{.End = At + 1};
			while (Out.End < Source.size() && Source.at(Out.End) != Quote)
			{
				Out.End += static_cast<size_t>(Source.at(Out.End) == '\\' && Out.End + 1 < Source.size());
				Out.Text += Source.at(Out.End);
				++Out.End;
			}
			Out.bClosed = Out.End < Source.size();
			Out.End += static_cast<size_t>(Out.bClosed);
			return Out;
		}

		// Whether an element shows anything: a field or a text, however deep in it.
		bool SaysSomething(const pugi::xml_node& Node)
		{
			return !Node.find_node([](const pugi::xml_node& Inner)
			{ return std::string_view(Inner.name()) == "field" || (Inner.type() == pugi::node_pcdata && std::string_view(Inner.value()).find_first_not_of(" \t\r\n") != std::string_view::npos); })
			            .empty();
		}

		// Whether an element is part of a printed document.
		bool IsInDocument(pugi::xml_node Node)
		{
			while (!Node.empty() && std::string_view(Node.name()) != "document")
			{
				Node = Node.parent();
			}
			return !Node.empty();
		}

		// The part of a view that is of one model.
		class FHiding
		{
		public:
			// `InParent`: the model of the record a list inside a field belongs to, or null.
			// `bInOfRoles`: whether what is for other roles goes as well.
			FHiding(FEnv* InEnv, const FModelClass* InModel, const FModelClass* InParent, bool bInOfRoles) noexcept
				: Env(InEnv), Model(InModel), Parent(InParent), bOfRoles(bInOfRoles)
			{
			}

			void RemoveFrom(pugi::xml_node Root) const
			{
				HideNames(Root);
				RemoveHiddenParts(Root);
			}

			// Whether an element inside the outermost one is taken out for what it is of itself.
			[[nodiscard]] bool IsGone(const pugi::xml_node& Node) const
			{
				return IsHidden(Node, SlotOf(Node)) || IsFilterByHidden(Node) || IsHiddenLink(Node) || IsButtonToHidden(Node) || IsMadeOfHidden(Node);
			}

			// A domain or context of the model as the user gets it, and whether a text in it names a field that is not there for them.
			// `Asked`: as in ConditionFor.
			[[nodiscard]] std::pair<std::string, bool> Cleaned(std::string_view Text, const FModelClass* Asked = nullptr) const
			{
				bool bNames = false;
				std::string Out = WithoutHiddenNames(Text, bNames, Asked != nullptr ? Asked : Model);
				return {std::move(Out), bNames};
			}

		private:
			FEnv* Env;
			const FModelClass* Model;
			const FModelClass* Parent;
			bool bOfRoles;

			// Whether a word of a condition ("revenue", "partner_id.name") passes a field that is not there for the user: each
			// part of a dotted path on the model the part before leads to (S22). What follows ":" ("date:month") is no field.
			bool IsHiddenField(const FModelClass* Of, std::string_view Word) const
			{
				std::string_view Rest = Word.substr(0, Word.find(':'));
				while (Of != nullptr)
				{
					const size_t DotAt = Rest.find('.');
					const FField* const Field = Of->FieldNamed(FindPermanentName(Rest.substr(0, DotAt)));
					if (Field == nullptr)
					{
						return false;
					}
					if (!FieldShown(Env, Of, *Field))
					{
						return true;
					}
					if (DotAt == std::string_view::npos)
					{
						return false;
					}
					Of = Field->LinkedModel;
					Rest.remove_prefix(DotAt + 1);
				}
				return false;
			}

			// Whether a quoted text names a field that is not there for the user, where it stands (FWhereQuoted): the field of a
			// domain's condition, a key that gives or searches for one, or anything under a context's key, as which keys name
			// fields, and of which records, only every app knows. A value searched for ('revenue' in ('name', 'in', ['revenue']))
			// is no name (F48). `Asked`: the model the condition or context is for (AskedBy).
			[[nodiscard]] bool NamesHiddenField(std::string_view Quoted, const FWhereQuoted& Stands, const FModelClass* Asked) const
			{
				const EQuoted Where = Stands.Now();
				if (Where == EQuoted::Field || Where == EQuoted::UnderKey)
				{
					return IsHiddenField(Stands.Of(), Quoted) || (Where == EQuoted::UnderKey && (IsHiddenField(Asked, Quoted) || IsHiddenField(Model, Quoted)));
				}
				for (const std::string_view Key : {std::string_view("search_default_"), std::string_view("default_")})
				{
					if (Where == EQuoted::Key && Quoted.starts_with(Key))
					{
						return IsHiddenField(Asked, Quoted.substr(Key.size()));
					}
				}
				return false;
			}

			// A condition, domain or context as a user gets it: fields that are not there for them read as None, which is what a
			// name nobody knows counts as, and a text that names one ('revenue' to search or group by, 'default_revenue' as a
			// key) is left empty (S21). So is a text that is not closed: anything may stand in it, and nobody can read it.
			// `bNames`: set when a text in it names such a field. Quoted texts name fields of `Asked`, words those of the record
			// that is open: [('team_id', '=', team_id)].
			std::string WithoutHiddenNames(std::string_view Text, bool& bNames, const FModelClass* Asked) const
			{
				constexpr std::string_view OfParent = "parent.";
				const auto IsOfWord = [](char Letter) noexcept
				{ return std::isalnum(NumberCutTo<unsigned char>(Letter)) || Letter == '_' || Letter == '.'; };
				std::string Out;
				FWhereQuoted Where(Asked);
				for (size_t At = 0; At < Text.size();)
				{
					size_t End = At + 1;
					if (Text.at(At) == '\'' || Text.at(At) == '"')
					{
						const FQuotedText Quoted = ReadQuotedText(Text, At);
						End = Quoted.End;
						const bool bHidden = NamesHiddenField(Quoted.Text, Where, Asked);
						Where.ReadText(Quoted.Text);
						if (bHidden || !Quoted.bClosed)
						{
							bNames = bNames || bHidden;
							Out += std::string(2, Text.at(At));
							At = End;
							continue;
						}
					}
					else if (IsOfWord(Text.at(At)))
					{
						const std::string_view Rest = std::string_view(Text).substr(At);
						End = At + NumberAs<size_t>(std::ranges::distance(Rest.begin(), std::ranges::find_if_not(Rest, IsOfWord)));
						const std::string_view Word = Text.substr(At, End - At);
						Where.Read(Text.at(At));
						if (Word.starts_with(OfParent) ? IsHiddenField(Parent, Word.substr(OfParent.size())) : IsHiddenField(Model, Word))
						{
							Out += "None";
							At = End;
							continue;
						}
					}
					else
					{
						Where.Read(Text.at(At));
					}
					Out += Text.substr(At, End - At);
					At = End;
				}
				return Out;
			}

			static bool IsCondition(std::string_view Attribute)
			{
				static constexpr auto Conditions = FixedSet<std::string_view>({"invisible", "column_invisible", "readonly", "required", "domain", "and_domain", "context", "options", "filter_domain"});
				return Conditions.contains(Attribute) || Attribute.starts_with("decoration-");
			}

			// The model whose fields the `domain`, `and_domain`, `context` and `options` of an element name: the records a link offers, or a button opens,
			// are of another than the one the screen is of (1110). In a document a condition asks of the record that is printed.
			[[nodiscard]] const FModelClass* AskedBy(const pugi::xml_node& Node, std::string_view Attribute) const
			{
				const std::string_view Tag = Node.name();
				const FModelClass* Other = nullptr;
				if (Attribute != "domain" && Attribute != "and_domain" && Attribute != "context" && Attribute != "options")
				{
					return Model;
				}
				if (Tag == "field" && !IsInDocument(Node))
				{
					const int Slot = SlotOf(Node);
					Other = Slot >= 0 ? Model->Fields.at(static_cast<size_t>(Slot)).LinkedModel : nullptr;
				}
				else if (Tag == "button")
				{
					const char* const Name = Node.attribute("name").value();
					const std::string_view Type = Node.attribute("type").value();
					if (Type == "action")
					{
						Other = ModelOfWindow(Env, WholeNumber(Name).value_or(0));
					}
					else if (Type == "linked")
					{
						Other = LinkNamed(*Model->ModelRegistry, Model, Name).Owner;
					}
				}
				return Other != nullptr ? Other : Model;
			}

			// The same for every condition an element has. Two are left out whole: what a search field looks for besides itself
			// (filter_domain), which is then looked for in that field alone, and what limits a link beside what the app asks
			// (and_domain), as what is left of it would offer nothing at all.
			void HideNames(pugi::xml_node Node) const
			{
				for (pugi::xml_attribute Written = Node.first_attribute(); !Written.empty();)
				{
					const pugi::xml_attribute Next = Written.next_attribute();
					const std::string_view Name = Written.name();
					if (IsCondition(Name))
					{
						bool bNames = false;
						const std::string Kept = WithoutHiddenNames(Written.value(), bNames, AskedBy(Node, Name));
						const bool bGoes = (Name == "filter_domain" || Name == "and_domain") && bNames;
						RequireWritten(bGoes ? Node.remove_attribute(Written) : Written.set_value(Kept.c_str())); // or it would go on naming them
					}
					Written = Next;
				}
				LeaveOutHiddenNames(Node);
			}

			// The same for what names a field, or several with how to sort ("date desc, name"): the screen does without, as where it
			// was never written (1085).
			void LeaveOutHiddenNames(pugi::xml_node Node) const
			{
				static constexpr auto NamesField = FixedSet<std::string_view>({"all_day", "color", "date_delay", "date_start", "date_stop", "default_group_by", "default_order", "dependency_field", "dependency_inverted_field", "done_field", "first_date_start", "first_date_stop", "highlight_color", "progress", "sum_field", "whole_field"});
				for (pugi::xml_attribute Written = Node.first_attribute(); !Written.empty();)
				{
					const pugi::xml_attribute Next = Written.next_attribute();
					if (NamesField.contains(Written.name()))
					{
						std::string Kept;
						bool bLeftOut = false;
						for (const std::string& One : Split(Written.value(), ','))
						{
							const std::string_view Name = One;
							const bool bHidden = IsHiddenField(Model, Name.substr(0, Name.find(' ')));
							bLeftOut = bLeftOut || bHidden;
							Kept += bHidden ? std::string() : (Kept.empty() ? "" : ", ") + std::string(Name);
						}
						if (bLeftOut)
						{
							RequireWritten(Kept.empty() ? Node.remove_attribute(Written) : Written.set_value(Kept.c_str()));
						}
					}
					Written = Next;
				}
			}

			// Whether all it does is of a field that is not there for the user: the bar over a board's column, a button that prints the
			// records of one (without it, it would print others), or a tile, whose names are those of the records its window opens. A
			// tile of a window that is not there goes as a button to it does; one whose window has no number yet is still being written.
			[[nodiscard]] bool IsMadeOfHidden(const pugi::xml_node& Node) const
			{
				const std::string_view Tag = Node.name();
				if (Tag == "progressbar")
				{
					return IsHiddenField(Model, Node.attribute("field").value());
				}
				if (Tag == "button")
				{
					return IsHiddenField(Model, Node.attribute("records").value());
				}
				const std::optional<int64_t> Window = WholeNumber(Node.attribute("action").value());
				if (Tag != "tile" || Env->bAsSystem || (!Window && !bOfRoles))
				{
					return false;
				}
				const FModelClass* const Counted = ModelOfWindow(Env, Window.value_or(0));
				const FHiding OfCounted(Env, Counted, nullptr, bOfRoles);
				return Counted == nullptr || OfCounted.Cleaned(Node.attribute("domain").value()).second || OfCounted.Cleaned(Node.attribute("of").value()).second || OfCounted.IsHiddenField(Counted, Node.attribute("measure").value());
			}

			// Whether it is a filter by a field that is not there for the user.
			[[nodiscard]] bool IsFilterByHidden(const pugi::xml_node& Node) const
			{
				if (std::string_view(Node.name()) != "filter")
				{
					return false;
				}
				bool bNames = IsHiddenField(Model, Node.attribute("date").value());
				for (const pugi::xml_attribute& Written : Node.attributes())
				{
					if (IsCondition(Written.name()) && std::string_view(Written.name()) != "filter_domain")
					{
						std::ignore = WithoutHiddenNames(Written.value(), bNames, Model);
					}
				}
				return bNames;
			}

			// Whether it is a smart button to records the user may not know of. Where roles count, those are made anew
			// (PutLinkedButtons), without it.
			[[nodiscard]] bool IsHiddenLink(const pugi::xml_node& Node) const
			{
				if (bOfRoles || std::string_view(Node.name()) != "button" || std::string_view(Node.attribute("type").value()) != "linked")
				{
					return false;
				}
				const FLinkFrom Link = LinkNamed(*Model->ModelRegistry, Model, Node.attribute("name").value());
				return Link.Owner != nullptr && !IsLinkShown(Env, Link);
			}

			// Whether it is a button to a window, or of a server action, that is not there for the user: pressing it would only say so (789).
			[[nodiscard]] bool IsButtonToHidden(const pugi::xml_node& Node) const
			{
				if (const std::optional<std::string_view> Action = ServerActionIn(Node))
				{
					return IsHiddenServerAction(Env, *Model, *Action);
				}
				return std::string_view(Node.name()) == "button" && std::string_view(Node.attribute("type").value()) == "action" && IsHiddenWindow(Env, Node.attribute("name").value());
			}

			// Whether an element is not there for the user: its roles are not theirs, or it is of the field at `Slot` (below 0: of
			// none) and that is hidden.
			[[nodiscard]] bool IsHidden(const pugi::xml_node& Node, int Slot) const
			{
				const auto IsKept = [&](const std::string& Roles)
				{ return !HoldsNamed(Env, Split(Roles, ',')); };
				// A list a layer adds hides a part: with "!" before a role that is gone it hides it from everybody, not from nobody (1112).
				const auto IsKeptByLost = [&](const std::string& Roles)
				{ return KeepsOutUnknown(Env, Split(Roles, ',')); };
				return (bOfRoles && (std::ranges::any_of(RoleLists(Node), IsKept) || std::ranges::any_of(Split(Node.attribute("and_groups").value(), ';'), IsKeptByLost))) || (Slot >= 0 && !FieldShown(Env, Model, Model->Fields.at(static_cast<size_t>(Slot))));
			}

			void ForgetRolesOf(const pugi::xml_node& Node) const
			{
				if (bOfRoles)
				{
					ForgetRoles(Node);
				}
			}

			// Where the field a <field> or <label for> is of stands in the model; below 0 when it is of none.
			[[nodiscard]] int SlotOf(const pugi::xml_node& Node) const
			{
				const std::string_view Tag = Node.name();
				const char* Named = "";
				if (Tag == "field")
				{
					Named = Node.attribute("name").value();
				}
				else if (Tag == "label")
				{
					Named = Node.attribute("for").value();
				}
				return std::string_view(Named).empty() ? -1 : Model->Find(FindPermanentName(Named));
			}

			// Takes out of a view what is not there for the user: every element whose roles they do not
			// pass (Odoo's groups="sale.group_sale_manager,!base.group_system", and each list in and_groups), and every
			// <field> and <label for> of a field that is not there for them (Core::FieldShown). The roles themselves never
			// leave the server: which exist is not a user's to read off a screen.
			void RemoveHiddenParts(pugi::xml_node Node) const
			{
				for (pugi::xml_node Child = Node.first_child(); Child != nullptr;)
				{
					const pugi::xml_node Next = Child.next_sibling();
					if (Child.type() == pugi::node_element)
					{
						if (IsGone(Child))
						{
							RemoveElement(Child);
						}
						else
						{
							const int Slot = SlotOf(Child);
							if (std::string_view(Child.name()) != "tile") // its names are of other records, and were looked at (IsMadeOfHidden)
							{
								HideNames(Child);
							}
							ForgetRolesOf(Child);
							RemoveInside(Child, std::string_view(Child.name()) == "field" && Slot >= 0 ? Model->Fields.at(static_cast<size_t>(Slot)).LinkedModel : nullptr);
						}
					}
					Child = Next;
				}
			}

			// The same inside an element that stays. `Other`: what the field it is for links to, or null.
			void RemoveInside(pugi::xml_node Node, const FModelClass* Other) const
			{
				for (pugi::xml_node Inner = Node.first_child(); Inner != nullptr;)
				{ // a list or form written inside a field is of the other model, and has roles of its own
					const pugi::xml_node Next = Inner.next_sibling();
					if ((Other != nullptr) && Inner.type() == pugi::node_element)
					{ // anything else in there no screen draws, and nothing says whose fields it names: it is taken out
						if (!IsSubview(Inner.name()) || IsHidden(Inner, -1))
						{
							RemoveElement(Inner);
						}
						else
						{
							ForgetRolesOf(Inner);
							FHiding(Env, Other, Model, bOfRoles).RemoveFrom(Inner);
						}
					}
					Inner = Next;
				}
				if (Other == nullptr)
				{
					const std::string_view Tag = Node.name();
					const bool bHeld = !Node.first_child().empty();
					const bool bSpoke = Tag == "button" && !Node.attribute("string") && SaysSomething(Node);
					RemoveHiddenParts(Node);
					// a page, group or part of the Settings screen everything was taken out of
					const bool bEmptied = bHeld && Node.first_child().empty() && (Tag == "page" || Tag == "group" || Tag == "notebook" || Tag == "app" || Tag == "block" || Tag == "setting");
					if (bEmptied || (bSpoke && !SaysSomething(Node))) // or a button whose words were what is hidden
					{
						RemoveElement(Node);
					}
				}
			}
		};

	} // namespace

	void RemoveHidden(FEnv* Env, pugi::xml_node Root, const FModelClass* Model)
	{
		FHiding(Env, Model, nullptr, true).RemoveFrom(Root);
	}

	void RemoveHiddenFields(FEnv* Env, pugi::xml_node Root, const FModelClass* Model)
	{
		FHiding(Env, Model, nullptr, false).RemoveFrom(Root);
	}

	bool IsKeptFrom(FEnv* Env, const FModelClass* Model, const pugi::xml_node& Node)
	{
		std::vector<pugi::xml_node> Way; // from the element itself out
		for (pugi::xml_node At = Node; At.type() == pugi::node_element; At = At.parent())
		{
			Way.push_back(At);
		}
		for (const pugi::xml_node& At : Way | std::views::reverse)
		{
			if (Model == nullptr)
			{
				return false;
			}
			if (FHiding(Env, Model, nullptr, false).IsGone(At))
			{
				return true;
			}
			if (std::string_view(At.name()) == "field")
			{ // what is written in it is of the records it links to
				const FField* const Field = Model->FieldNamed(FindPermanentName(At.attribute("name").value()));
				Model = Field != nullptr ? Field->LinkedModel : nullptr;
			}
		}
		return false;
	}

	std::string ConditionFor(FEnv* Env, const FModelClass* Model, std::string_view Text, const FModelClass* Asked)
	{
		return FHiding(Env, Model, nullptr, false).Cleaned(Text, Asked).first;
	}

	const FModelClass* ModelOfWindow(FEnv* Env, st_id Id)
	{
		// access: read as the system: whether the window is there for the user is what is found out here
		const FRecordset Window = Strata::FEnv(RequirePointed(Env).Raw()).Sudo()["ir.actions.act_window"].Browse({Id}).Exists();
		const st_name Named = Window.IsEmpty() ? 0 : FindPermanentName(TextOf(Window, "res_model"));
		const FModelClass* const Model = Named != 0U ? RequirePointed(Env).ModelRegistry->Get(Named) : nullptr;
		const bool bShown = Model != nullptr && IsOperationAllowed(Env, Model, ST_PERM_READ) && !FHiding(Env, Model, nullptr, false).Cleaned(TextOf(Window, "domain")).second;
		return bShown ? Model : nullptr;
	}

	bool IsHiddenWindow(FEnv* Env, std::string_view Name)
	{
		const std::optional<int64_t> Id = WholeNumber(Name);
		return Id && !Env->bAsSystem && ModelOfWindow(Env, *Id) == nullptr;
	}

} // namespace Strata::Core

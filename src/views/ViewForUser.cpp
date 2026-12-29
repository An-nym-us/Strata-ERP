// Taking out of a view what is not there for a user (ViewForUser.h): nothing says that it was there.
#include "views/ViewForUser.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "views/ViewChanger.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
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

		// Follows the brackets of a condition, domain or context, one sign or word at a time, and tells what stands next.
		class FWhereQuoted
		{
		public:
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

			// `Sign`: a bracket, a comma or a colon; any other (the first letter of a word or quoted text) is an item.
			void Read(char Sign)
			{
				if (Sign == '(' || Sign == '[' || Sign == '{')
				{
					const bool bUnderKey = Now() == EQuoted::UnderKey;
					Open.push_back({.Sign = Sign, .bFirst = true, .bAfterColon = false, .bUnderKey = bUnderKey});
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
			};
			std::vector<FLevel> Open{};

			void Item() noexcept
			{
				if (!Open.empty())
				{
					Open.back().bFirst = false;
				}
			}
		};

		// Whether an element shows anything: a field or a text, however deep in it.
		bool SaysSomething(const pugi::xml_node& Node)
		{
			return !Node.find_node([](const pugi::xml_node& Inner)
			{ return std::string_view(Inner.name()) == "field" || (Inner.type() == pugi::node_pcdata && std::string_view(Inner.value()).find_first_not_of(" \t\r\n") != std::string_view::npos); })
			            .empty();
		}

		// The part of a view that is of one model.
		class FHiding
		{
		public:
			// `InParent`: the model of the record a list inside a field belongs to, or null.
			FHiding(FEnv* InEnv, const FModelClass* InModel, const FModelClass* InParent) noexcept
				: Env(InEnv), Model(InModel), Parent(InParent)
			{
			}

			void RemoveFrom(pugi::xml_node Root) const
			{
				HideNames(Root);
				RemoveHiddenParts(Root);
			}

		private:
			FEnv* Env;
			const FModelClass* Model;
			const FModelClass* Parent;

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
			// fields only every app knows. A value searched for ('revenue' in ('name', 'in', ['revenue'])) is no name (F48).
			[[nodiscard]] bool NamesHiddenField(std::string_view Quoted, EQuoted Where) const
			{
				if (Where == EQuoted::Field || Where == EQuoted::UnderKey)
				{
					return IsHiddenField(Model, Quoted);
				}
				for (const std::string_view Key : {std::string_view("search_default_"), std::string_view("default_")})
				{
					if (Where == EQuoted::Key && Quoted.starts_with(Key))
					{
						return IsHiddenField(Model, Quoted.substr(Key.size()));
					}
				}
				return false;
			}

			// A condition, domain or context as a user gets it: fields that are not there for them read as None, which is what a
			// name nobody knows counts as, and a text that names one ('revenue' to search or group by, 'default_revenue' as a
			// key) is left empty (S21).
			// `bNames`: set when a text in it names such a field.
			std::string WithoutHiddenNames(std::string_view Text, bool& bNames) const
			{
				constexpr std::string_view OfParent = "parent.";
				const auto IsOfWord = [](char Letter) noexcept
				{ return std::isalnum(NumberCutTo<unsigned char>(Letter)) || Letter == '_' || Letter == '.'; };
				std::string Out;
				FWhereQuoted Where;
				for (size_t At = 0; At < Text.size();)
				{
					size_t End = At + 1;
					if (Text.at(At) == '\'' || Text.at(At) == '"')
					{
						End = std::min(Text.find(Text.at(At), End), Text.size() - 1) + 1;
						const std::string_view Quoted = Text.substr(At + 1, End - At - 2);
						const bool bHidden = NamesHiddenField(Quoted, Where.Now());
						Where.Read(Text.at(At));
						if (bHidden)
						{
							bNames = true;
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

			// The same for every condition an element has. True when it is a filter by a field that is not there for the user. What
			// a search field looks for besides itself (filter_domain) is left out whole: it is then looked for in that field alone.
			bool HideNames(pugi::xml_node Node) const
			{
				bool bNames = IsHiddenField(Model, Node.attribute("date").value());
				bool bLooksInHidden = false;
				for (pugi::xml_attribute Written : Node.attributes())
				{
					static constexpr auto Conditions = FixedSet<std::string_view>({"invisible", "column_invisible", "readonly", "required", "domain", "context", "filter_domain"});
					const std::string_view Name = Written.name();
					if (Conditions.contains(Name) || Name.starts_with("decoration-"))
					{
						bool& bHidden = Name == "filter_domain" ? bLooksInHidden : bNames;
						RequireWritten(Written.set_value(WithoutHiddenNames(Written.value(), bHidden).c_str())); // or it would go on naming them
					}
				}
				if (bLooksInHidden)
				{
					RequireWritten(Node.remove_attribute("filter_domain"));
				}
				return bNames && std::string_view(Node.name()) == "filter";
			}

			// Whether an element is not there for the user: its roles are not theirs, or it is of the field at `Slot` (below 0: of
			// none) and that is hidden.
			[[nodiscard]] bool IsHidden(const pugi::xml_node& Node, int Slot) const
			{
				const auto IsKept = [&](const std::string& Roles)
				{ return !HoldsNamed(Env, Split(Roles, ',')); };
				return std::ranges::any_of(RoleLists(Node), IsKept) || (Slot >= 0 && !FieldShown(Env, Model, Model->Fields.at(static_cast<size_t>(Slot))));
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
						const std::string_view Tag = Child.name();
						std::string_view Named;
						if (Tag == "field")
						{
							Named = Child.attribute("name").value();
						}
						else if (Tag == "label")
						{
							Named = Child.attribute("for").value();
						}
						const int Slot = Named.empty() ? -1 : Model->Find(FindPermanentName(Named));
						if (IsHidden(Child, Slot) || HideNames(Child))
						{
							RemoveElement(Child);
						}
						else
						{
							ForgetRoles(Child);
							RemoveInside(Child, Tag == "field" && Slot >= 0 ? Model->Fields.at(static_cast<size_t>(Slot)).LinkedModel : nullptr);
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
							ForgetRoles(Inner);
							FHiding(Env, Other, Model).RemoveFrom(Inner);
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
		FHiding(Env, Model, nullptr).RemoveFrom(Root);
	}

} // namespace Strata::Core

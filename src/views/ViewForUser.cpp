// Taking out of a view what is not there for a user (ViewForUser.h): nothing says that it was there.
#include "views/ViewForUser.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "models/Registry.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cctype>
#include <set>
#include <vector>

namespace Strata::Core
{

	bool IsSubview(std::string_view Tag)
	{
		return Tag == "list" || Tag == "tree" || Tag == "form" || Tag == "kanban" || Tag == "graph" || Tag == "pivot" || Tag == "calendar" || Tag == "gantt" || Tag == "activity" || Tag == "search" || Tag == "document";
	}

	namespace
	{
		// What a quoted text in a condition, domain or context is, by where it stands.
		enum class EQuoted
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
			EQuoted Now() const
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
				const bool bLeaf = Top.Sign == '(' || (Open.size() > 1 && Open[Open.size() - 2].Sign == '[');
				return Top.bFirst && bLeaf ? EQuoted::Field : EQuoted::Value;
			}

			// `Sign`: a bracket, a comma or a colon; any other (the first letter of a word or quoted text) is an item.
			void Read(char Sign)
			{
				if (Sign == '(' || Sign == '[' || Sign == '{')
				{
					const bool bUnderKey = Now() == EQuoted::UnderKey;
					Open.push_back({Sign, true, false, bUnderKey});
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
				else if (!std::isspace(static_cast<unsigned char>(Sign)))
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
			std::vector<FLevel> Open;

			void Item()
			{
				if (!Open.empty())
				{
					Open.back().bFirst = false;
				}
			}
		};

		// The part of a view that is of one model.
		class FHiding
		{
		public:
			// `InParent`: the model of the record a list inside a field belongs to, or null.
			FHiding(FEnv* InEnv, const FModelClass* InModel, const FModelClass* InParent)
				: Env(InEnv), Model(InModel), Parent(InParent)
			{
			}

			void RemoveFrom(pugi::xml_node Root) const
			{
				HideNames(Root);
				RemoveHiddenParts(Root);
			}

		private:
			FEnv* const Env;
			const FModelClass* const Model;
			const FModelClass* const Parent;

			// Whether a word of a condition ("revenue", "partner_id.name") passes a field that is not there for the user: each
			// part of a dotted path on the model the part before leads to (S22). What follows ":" ("date:month") is no field.
			bool IsHiddenField(const FModelClass* Of, std::string_view Word) const
			{
				std::string_view Rest = Word.substr(0, Word.find(':'));
				while (Of)
				{
					const size_t DotAt = Rest.find('.');
					const int Slot = Of->Find(FindPermanentName(Rest.substr(0, DotAt)));
					if (Slot < 0)
					{
						return false;
					}
					const FField& Field = Of->Fields[static_cast<size_t>(Slot)];
					if (!FieldShown(Env, Of, Field))
					{
						return true;
					}
					if (DotAt == std::string_view::npos)
					{
						return false;
					}
					Of = Field.LinkedModel;
					Rest.remove_prefix(DotAt + 1);
				}
				return false;
			}

			// Whether a quoted text names a field that is not there for the user, where it stands (FWhereQuoted): the field of a
			// domain's condition, a key that gives or searches for one, or anything under a context's key, as which keys name
			// fields only every app knows. A value searched for ('revenue' in ('name', 'in', ['revenue'])) is no name (F48).
			bool NamesHiddenField(std::string_view Quoted, EQuoted Where) const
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
				const auto IsOfWord = [](char Letter)
				{ return std::isalnum(static_cast<unsigned char>(Letter)) || Letter == '_' || Letter == '.'; };
				std::string Out;
				FWhereQuoted Where;
				for (size_t At = 0; At < Text.size();)
				{
					size_t End = At + 1;
					if (Text[At] == '\'' || Text[At] == '"')
					{
						End = std::min(Text.find(Text[At], End), Text.size() - 1) + 1;
						const std::string_view Quoted = Text.substr(At + 1, End - At - 2);
						const bool bHidden = NamesHiddenField(Quoted, Where.Now());
						Where.Read(Text[At]);
						if (bHidden)
						{
							bNames = true;
							Out += std::string(2, Text[At]);
							At = End;
							continue;
						}
					}
					else if (IsOfWord(Text[At]))
					{
						End = static_cast<size_t>(std::find_if_not(Text.begin() + static_cast<std::ptrdiff_t>(At), Text.end(), IsOfWord) - Text.begin());
						const std::string_view Word = Text.substr(At, End - At);
						Where.Read(Text[At]);
						if (Word.starts_with(OfParent) ? IsHiddenField(Parent, Word.substr(OfParent.size())) : IsHiddenField(Model, Word))
						{
							Out += "None";
							At = End;
							continue;
						}
					}
					else
					{
						Where.Read(Text[At]);
					}
					Out += Text.substr(At, End - At);
					At = End;
				}
				return Out;
			}

			// The same for every condition an element has. True when it is a filter by a field that is not there for the user.
			bool HideNames(pugi::xml_node Node) const
			{
				bool bNames = false;
				for (pugi::xml_attribute Written : Node.attributes())
				{
					static const std::set<std::string_view> Conditions{"invisible", "column_invisible", "readonly", "required", "domain", "context", "filter_domain"};
					const std::string_view Name = Written.name();
					if (Conditions.contains(Name) || Name.starts_with("decoration-"))
					{
						Written.set_value(WithoutHiddenNames(Written.value(), bNames).c_str());
					}
				}
				return bNames && std::string_view(Node.name()) == "filter";
			}

			// Whether an element is not there for the user: its roles are not theirs, or it is of the field at `Slot` (below 0: of
			// none) and that is hidden.
			bool IsHidden(const pugi::xml_node& Node, int Slot) const
			{
				const pugi::xml_attribute Groups = Node.attribute("groups");
				return (Groups && !HoldsNamed(Env, Split(Groups.value(), ','))) || (Slot >= 0 && !FieldShown(Env, Model, Model->Fields[static_cast<size_t>(Slot)]));
			}

			// Takes out of a view what is not there for the user: every element whose roles they do not
			// pass (Odoo's groups="sale.group_sale_manager,!base.group_system"), and every <field> and <label for> of
			// a field that is not there for them (Core::FieldShown). The groups attribute itself never
			// leaves the server: which roles exist is not a user's to read off a screen.
			void RemoveHiddenParts(pugi::xml_node Node) const
			{
				for (pugi::xml_node Child = Node.first_child(); Child;)
				{
					const pugi::xml_node Next = Child.next_sibling();
					if (Child.type() == pugi::node_element)
					{
						const std::string_view Tag = Child.name();
						const char* Named = Tag == "field" ? Child.attribute("name").value() : (Tag == "label" ? Child.attribute("for").value() : "");
						const int Slot = *Named ? Model->Find(FindPermanentName(Named)) : -1;
						if (IsHidden(Child, Slot) || HideNames(Child))
						{
							Node.remove_child(Child);
						}
						else
						{
							Child.remove_attribute("groups");
							RemoveInside(Child, Tag == "field" && Slot >= 0 ? Model->Fields[static_cast<size_t>(Slot)].LinkedModel : nullptr);
						}
					}
					Child = Next;
				}
			}

			// The same inside an element that stays. `Other`: what the field it is for links to, or null.
			void RemoveInside(pugi::xml_node Node, const FModelClass* Other) const
			{
				for (pugi::xml_node Inner = Node.first_child(); Inner;)
				{ // a list or form written inside a field is of the other model, and has roles of its own
					const pugi::xml_node Next = Inner.next_sibling();
					if (Other && Inner.type() == pugi::node_element && IsSubview(Inner.name()))
					{
						if (IsHidden(Inner, -1))
						{
							Node.remove_child(Inner);
						}
						else
						{
							Inner.remove_attribute("groups");
							FHiding(Env, Other, Model).RemoveFrom(Inner);
						}
					}
					Inner = Next;
				}
				if (!Other)
				{
					const std::string_view Tag = Node.name();
					const bool bHeld = !Node.first_child().empty();
					RemoveHiddenParts(Node);
					if (bHeld && Node.first_child().empty() && (Tag == "page" || Tag == "group" || Tag == "notebook" || Tag == "app" || Tag == "block" || Tag == "setting"))
					{
						Node.parent().remove_child(Node); // a page, group or part of the Settings screen everything was taken out of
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

// What every check of a view works with: the view, whoever is changing it, and how what is wrong with it is told. For the files
// that check views alone (ViewChecks.cpp, AttributeChecks.cpp).
#pragma once

#include "Strata/Sdk.h"
#include "access/Access.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "views/InheritedViews.h"
#include "views/LinkedButtons.h"
#include "views/ViewForUser.h"
#include "views/ViewMarks.h"

#include <pugixml.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// The view an element stands in: the nearest one around it, as a list written inside a field is one of its own.
	inline pugi::xml_node ScreenOf(const pugi::xml_node& Node)
	{
		pugi::xml_node Screen = Node.parent();
		while (!Screen.empty() && !IsSubview(Screen.name())) // untested (without "!Screen.empty()"): the outermost element of every kind of view there is is one
		{
			Screen = Screen.parent();
		}
		return Screen;
	}

	// The view being checked, and for whom. What is wrong with it is told with the marks of the element that is (ViewMarks.h).
	class FChecking
	{
	public:
		// `InWhose`: whose attributes are checked (Wrote), empty for nobody's; the text outlives this.
		FChecking(const FRecordset& InView, FEnv* InAsker, std::string_view InWhose) noexcept
			: View(&InView), Asker(InAsker), Whose(InWhose)
		{
		}

		// Whether what is being saved or tried is what wrote this attribute. What a view says of how its screen behaves is looked at
		// then alone: a view kept before there was a check shows as it did, and nobody answers for, or is told, what another wrote.
		bool Wrote(const pugi::xml_node& Node, const char* Attribute) const
		{
			return !Whose.empty() && Node.attribute(Attribute) != nullptr && HasWritten(Node, Attribute, Whose);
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

		// Where the view is kept, and the kept records its buttons name.
		[[nodiscard]] Strata::FEnv Env() const
		{
			return View->Env();
		}

		// The field, or the link of another model, that an element names; none where there is none. For the changes being edited
		// one that is kept from whoever makes them is none either: every check asks here, so it is refused in the same words.
		const FField* FieldNamed(const FModelClass& Model, std::string_view Name, const pugi::xml_node& Node) const
		{
			return FieldFor(Model, Name, IsAsked(Node));
		}
		// The same for what an attribute of the outermost element names, which others may have written: one kept from whoever makes the
		// changes is none only where they wrote it themselves. They can change the rest of the view, and are not told of it.
		const FField* FieldInAttribute(const FModelClass& Model, const char* Attribute, const pugi::xml_node& Top) const
		{
			return FieldFor(Model, Top.attribute(Attribute).value(), Asker != nullptr && HasWritten(Top, Attribute, OwnMark));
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
		std::string_view Whose;

		// The field of this name; `bAsked`: none either where it is kept from whoever makes the changes.
		const FField* FieldFor(const FModelClass& Model, std::string_view Name, bool bAsked) const
		{
			const FField* const Field = Model.FieldNamed(FindPermanentName(Name)); // looked up, not added: a name nobody has is no field
			return Field != nullptr && bAsked && !FieldShown(Asker, &Model, *Field) ? nullptr : Field;
		}

		// Whether an element is of the changes somebody is making just now.
		bool IsAsked(const pugi::xml_node& Node) const
		{
			return Asker != nullptr && OwnLineIn(MarksOf(Node)) != 0;
		}
	};

} // namespace Strata::Core

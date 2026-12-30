// Finding the element of a view that a change names: by XPath or by writing the element itself, and no more work than one
// view may cost.
#pragma once

#include <Strata/Sdk.h>
#include <pugixml.hpp>

namespace Strata::Core
{
	struct FXmlShape;

	// The changes made to a view have cost all they may. Nothing more is tried of them: every further one would cost again.
	struct FWorkSpent : FError
	{
		FWorkSpent() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// What applying the changes to one view may cost in all (when it is saved, and for get_view).
	// Looking for the element a change names goes through the view once: its elements, their
	// attributes and the characters of those and of text. An XPath goes through it again for itself
	// and each of its conditions, or each attribute they ask for, each time it, the path before a
	// step or one in brackets is run, and once more where what it finds has to be put in order; a
	// condition that reads children may copy each element's whole text (FXmlShape::DeepText). Each
	// expression is bounded (FXPathCheck, FXPathRun), but many of them were not: 999 changes,
	// each within every bound, held one request for minutes on a deep view with long text.
	// Lists of words and roles are taken apart and put together again for each change of one, which
	// costs far more for a letter than reading it does: 990 changes of one long list took two minutes.
	// An element costs as much as NodeCost characters (a condition tested on each element, against
	// text copied), an attribute as AttributeCost. Measured with cl's /O2 on a computer busy with
	// other work: of fourteen kinds of expression, repeated until it was spent, none took over 4.3 s.
	class FViewWork
	{
	public:
		// Throws FWorkSpent once the changes have cost more than those of one view may.
		void CountWork(size_t Cost);
		// Counts going once through an XML document, or a part of one, of this shape.
		void CountLook(const FXmlShape& Shape);
		// Counts lists of words or of roles, this many characters long together, taken apart or put together.
		void CountWords(size_t Characters);
		// Counts one copy of an element: all its nodes and characters, as looking for its place counts them.
		void CountCopy(const pugi::xml_node& Node);

	private:
		size_t Spent = 0;
	};

	// Whether a change may be left out when what it names is not there: optional="1". A list's column says optional="show" or
	// "hide", which is an attribute like any other.
	bool IsOptional(const pugi::xml_node& Change);
	// Whether an attribute of a change says something of the change ("position", "version", optional="1"), not of the element
	// it names.
	bool IsAboutTheChange(const pugi::xml_attribute& Attribute);

	// The element of the view that a change names: by XPath, or by writing the
	// element itself (<field name="email" position="after">: the first <field>
	// whose name is "email"). `Shape` is how large the document is now.
	pugi::xml_node FindElement(const pugi::xml_document& Document, const FXmlShape& Shape, const pugi::xml_node& Spec, FViewWork& Work);

} // namespace Strata::Core

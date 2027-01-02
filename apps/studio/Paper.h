// Printed documents people arrange: what Studio asks of one as a whole, beside its changes (PaperChanges.cpp). A part in the wrong
// place vanishes from the paper without a word, and a condition nobody can ask stops the printing, so both are refused here.
#pragma once

#include "Changes.h"

#include <Strata/BaseModels.h>
#include <Strata/Sdk.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// What a document made in Studio is found by, and never by its name. Such a view holds the title alone, or all of the document it is
	// a copy of (CopiedDocuments.h); what is arranged is a layer on it, as on a shipped one. It is active, and so in the Print menu, from
	// when it is first published, unless its arrangement says that it is not offered there (IsOffered).
	inline constexpr std::string_view DocumentKey = "studio.document";

	inline bool IsPaper(const Strata::FRecordset& View)
	{
		return View.Get("type").AsStr() == PaperKind;
	}

	// Whether people have had this document: an app brings it, or it was made in Studio and published. Not whether the Print menu
	// offers it now. `Document`: under Sudo.
	bool HasBeenPublished(const Strata::FRecordset& Document);

	// Whether the Print menu offers a document that is arranged so. One that is not can still be printed by a button.
	bool IsOffered(const FDocument& Changes);

	// What people know a document by, as the Print menu says it; one that does not open goes by the name its view has. `Document`:
	// under Sudo.
	std::string TitleOfDocument(const Strata::FRecordset& Document);

	// Refuses a document with something in it that would not be printed as it is meant: a part in the wrong place, a condition that is
	// not looked at, a way of writing that does not suit the field, on a sheet of labels what no label has room for, and a letter that is to
	// be such a sheet or the other way round. What was so in `Shipped`, the XML without the changes, is the
	// app's and is let be. That it is written to a contact, the engine asks itself. `Holder`: any records of the model, or none.
	void RequirePrinted(const Strata::FRecordset& Holder, const std::string& Shipped, const std::string& Arch);

	// Refuses the first condition of these changes that the records cannot be asked. `Records`: any of the model, under Sudo.
	void RequirePrintRules(const Strata::FRecordset& Records, const FDocument& Changes);

	// Refuses a field of a linked record that whoever arranges may not see, or that is not there, in the same words for both: nobody is
	// to learn from it what there is. What one of the documents `Known` has already is let be. `AsPerson`: any records of the model, as
	// whoever arranges and never as the system.
	void RequireLinkedFields(const Strata::FRecordset& AsPerson, const std::vector<std::string>& Known, const std::string& Arch);

	// What `Look` gives, the XML of a document with this layer. Where the engine refuses a field of a linked record the layer names, that is
	// said in the words above: the engine's own would tell one that is not there from one that is kept from whoever asks.
	std::string WithLinkedFields(const std::function<std::string()>& Look, const std::string& Layer);

	// Whether a change puts other words in the place of an app's.
	bool SaysWords(const FDocument& Change);

	// Refuses other words for a part of which some are only for a role: they would be for everybody then. `Look`: the document with its
	// roles, by the changes to it.
	void RequireRolesInWords(const std::function<std::string(const FDocument& Changes)>& Look, const FDocument& Changes);
} // namespace Studio

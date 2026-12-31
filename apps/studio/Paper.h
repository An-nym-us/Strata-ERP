// Printed documents people arrange: what Studio asks of one as a whole, beside its changes (PaperChanges.cpp). A part in the wrong
// place vanishes from the paper without a word, and a condition nobody can ask stops the printing, so both are refused here.
#pragma once

#include "Changes.h"

#include <Strata/BaseModels.h>
#include <Strata/Sdk.h>

#include <string>
#include <string_view>

namespace Studio
{
	// What a document made in Studio is found by, and never by its name. Such a view holds the title alone; all else is a layer on
	// it, as on a shipped one. It is active, and so in the Print menu, from when it is first published.
	inline constexpr std::string_view DocumentKey = "studio.document";

	inline bool IsPaper(const Strata::FRecordset& View)
	{
		return View.Get("type").AsStr() == PaperKind;
	}

	// Whether people have had this document: an app brings it, or it was made in Studio and published. Not whether the Print menu
	// offers it now. `Document`: under Sudo.
	bool HasBeenPublished(const Strata::FRecordset& Document);

	// What people know a document by, as the Print menu says it; one that does not open goes by the name its view has. `Document`:
	// under Sudo.
	std::string TitleOfDocument(const Strata::FRecordset& Document);

	// Refuses a document with something in it that would not be printed as it is meant: a part in the wrong place, a condition that is
	// not looked at, a way of writing that does not suit the field. What was so in `Shipped`, the XML without the changes, is the
	// app's and is let be. That it is written to a contact, the engine asks itself. `Holder`: any records of the model, or none.
	void RequirePrinted(const Strata::FRecordset& Holder, const std::string& Shipped, const std::string& Arch);

	// Refuses the first condition of these changes that the records cannot be asked. `Records`: any of the model, under Sudo.
	void RequirePrintRules(const Strata::FRecordset& Records, const FDocument& Changes);
} // namespace Studio

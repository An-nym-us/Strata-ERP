// Going through the steps of an automation for one record.
#pragma once

#include "Documents.h"

namespace Studio
{
	// Goes through a flow (RequireDoable) for a record, as whoever the record is read for, and takes back all of it: a field is
	// changed and changed back, and whoever would be told or written to hears nothing. Gives what came of it:
	//   {"starts": whether "only when" holds for the record,
	//    "path": {"k3f9": {"yes": 1, "no": 0}, "p2aa": {"done": 1}, "w7c1": {"left": 1}},   what was gone through; "left": nobody to tell
	//    "said": [{"step": "z0q4", "fields": [{"name": "priority", "value": "High"}]},
	//             {"step": "p2aa", "people": [{"name": "Eva", "told": true}], "text": "Call Anna today."},
	//             {"step": "w7c1", "to": "Anna", "address": "anna@example.com", "subject": "...", "text": "..."}],
	//    "trouble": null, or {"step": "z0q4", "why": "..."} where the flow would end at a step that is refused}
	// Values are in words, as the person themselves is shown them, and a name is empty where they see none.
	FDocument TriedOn(const Strata::FRecordset& Record, const FDocument& Flow);
} // namespace Studio

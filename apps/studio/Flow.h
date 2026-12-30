// What an automation is made of, "flow" in the code: what it starts with, then its steps, one after the other and within the two
// answers of a question. Read here without the database; what of it somebody may do is asked in FlowCheck.h.
#pragma once

#include "Documents.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	inline constexpr size_t LongestFlow = 100000;  // characters
	inline constexpr size_t MostSteps = 40;        // of one flow, those within its questions counted
	inline constexpr int DeepestQuestion = 4;      // questions within questions
	inline constexpr size_t MostFlowRules = 50;    // conditions of one question
	inline constexpr size_t MostSetFields = 20;    // fields one step changes
	inline constexpr size_t MostPeopleTold = 5;    // by one step
	inline constexpr int64_t MostDaysAway = 36500; // before or after today

	// Reads a flow; anything but these members is refused, and nothing is asked of the database:
	//   {"version": 1,
	//    "start": {"on": "changed", "model": "sale.order", "field": "state", "from": null, "to": "sale", "only": []},
	//    "steps": [
	//      {"id": "k3f9", "do": "ask", "name": "Is it a large order?", "if": [["total_amount", ">", 10000]],
	//       "yes": [{"id": "p2aa", "do": "tell", "who": [{"field": "user_id"}, {"user": 7}], "text": "Call {{partner_id.name}} today."}],
	//       "no": [{"id": "w7c1", "do": "email", "to": {"field": "partner_id"}, "template": 12}, {"id": "s001", "do": "stop"}]},
	//      {"id": "z0q4", "do": "set", "fields": [{"name": "priority", "value": {"is": "1"}}]}]}
	// A start that is "made" has no "field", "from" and "to". What stands after a question is done for both answers. A value is one
	// of {"is": a fixed one, null for empty}, {"field": "partner_id.email"}, {"today": days from now} and {"owner": true}. While it
	// is worked on a name may be empty, a template 0, and a list may have nothing in it.
	FDocument FlowIn(std::string_view Content);

	// What a step is called where something is said of it: "Step 3", as the cards are numbered. `Nth` counts from 0, in the order
	// they are read: a question, its yes, its no, what comes after it.
	std::string NameOfStep(size_t Nth);

	// Goes through all steps of a flow that was read, in that order.
	void ForEachStep(const FDocument& Flow, const std::function<void(const FDocument& Step, size_t Nth)>& Body);

	// Whether this names a field of a record, or one of the record a link of it leads to: "email", "partner_id.email".
	bool IsFieldPath(std::string_view Text);

	// A text with what `Worded` gives in place of each "{{partner_id.name}}" in it.
	std::string Filled(std::string_view Text, const std::function<std::string(const std::string& Path)>& Worded);
} // namespace Studio

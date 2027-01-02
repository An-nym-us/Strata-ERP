// The small part of Python that Odoo's data files and views use in eval="..." and domain="...": True,
// False, None, numbers, quoted texts, lists, dicts and calls such as ref('id').
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	struct FPythonValue
	{
		enum class EKind : std::uint8_t
		{
			None,
			Bool,
			Int,
			Float,
			Str,
			List,
			Dict,
			Call
		};
		using enum EKind;
		EKind Kind = None;
		int64_t Number = 0;
		double Real = 0;
		std::string Text{};                // Str: the text; Call: the function's name
		std::vector<FPythonValue> Items{}; // List: its items; Dict: key, value, key, value; Call: what it is given
	};

	// What a text says; an FError says where it is not the Python that is understood. ref('app.id') is the number
	// `RecordId` gives for it, or refused without one. `Attribute`: where the text stood, for what is wrong with it.
	FPythonValue ReadPython(std::string_view Source, const std::function<int64_t(std::string_view)>& RecordId = {}, std::string_view Attribute = "eval");
	// The same for a view's options="...", where `true` and `false` count as well: views written for Odoo have both ways.
	FPythonValue ReadViewOptions(std::string_view Source);
	// A value written as Python in a view or an action ("[('state', '=', 'draft')]",
	// "{'default_type': 'out'}") as JSON text; false when it is more than plain values.
	bool PythonToJson(std::string_view Source, std::string& Json);
} // namespace Strata::Core

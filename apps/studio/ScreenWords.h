// What people call a screen and what is on it, for whatever they are told about either.
#pragma once

#include "Documents.h"

#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// A field's name as words: "delivery_address_id" is "Delivery address". What a field is called is not known to an app.
	std::string WordsOf(std::string_view Name);

	// The first characters of what somebody wrote, whole ones, as many as a person is told of one thing.
	std::string Shortened(std::string Words);

	// These names behind each other, "phone, City": ten at the most, and "..." where there are more.
	std::string Listed(const std::vector<std::string>& Names);

	// A screen's XML as whoever asks reads it; empty where it does not open.
	std::string ShownOf(const Strata::FRecordset& Screen);

	// A screen and its kind, "Contact (form)": by its own title, else by the records it is of. `View`: under Sudo. The window that opens
	// it is not named: that can be a secret from some of those who look after the settings.
	std::string ScreenInWords(const Strata::FRecordset& View);

	// What some of these changes are about, each thing once: by the words somebody typed for it, else by the name an app gave it, else by
	// its kind, "a button". `Lost`: some of `Changes`.
	std::vector<std::string> PartsInWords(const FDocument& Changes, const FDocument& Lost);

	// The words of the button Studio gave this name, which is among `Lost`: all that is about it is taken out of there.
	std::string TakeLostButton(const FDocument& Changes, const std::string& Name, FDocument& Lost);
} // namespace Studio

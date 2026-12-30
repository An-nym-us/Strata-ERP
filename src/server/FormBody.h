// What a browser sends of a <form>, read into its fields: for the public routes of apps that take forms (ServerAppRoutes.cpp).
#pragma once

#include "records/RouteCall.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	// How many fields a form has at the most, and how long the name of a field or a file is. A longer file name is cut.
	inline constexpr size_t MostFormFields = 200, LongestFieldName = 200;

	// Whether a Content-Type is one of the two a browser sends forms with: application/x-www-form-urlencoded, multipart/form-data.
	bool IsFormKind(std::string_view ContentType);

	// The fields of a form of that Content-Type, in the order they were sent. Names and texts are UTF-8 without a zero byte; a
	// file's name has no folder and no control character in it, and what it is said to be is one plain line. A place for a file
	// where none was chosen is left out. Refuses (400) what is no such form.
	std::vector<Core::FFormField> ReadForm(const std::string& ContentType, const std::string& Body);
} // namespace Strata::Server

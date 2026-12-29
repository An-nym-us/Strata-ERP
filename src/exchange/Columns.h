// The columns of a table that is exported or imported: each a path through the fields of a model, "partner_id/city".
#pragma once

#include "exchange/Exchange.h"

#include <chrono>

namespace Strata::Server::Exchange
{

	// A column of a table: the fields on the way to its value, and where it stands.
	struct FColumn
	{
		std::vector<std::string> Path;
		size_t At;

		[[nodiscard]] FColumn Rest() const
		{
			return FColumn{.Path = {Path.begin() + 1, Path.end()}, .At = At};
		}
	};

	// A field by its name, as the person asking knows the model: one kept from them is answered as one that does not exist.
	const Core::FField& FieldOf(Core::FEnv* Env, const Core::FModelClass* Model, const std::string& Name);
	// Whether a step of a path is the record itself: its external id, or its number.
	bool IsId(const std::string& Step) noexcept;
	// The refusal of a column for a field that holds a file.
	FError NoFiles(const Core::FField& Field);
	std::vector<std::string> StepsOfPath(const std::string& Path);
	// Checks the columns of an import and gives those that are used.
	std::vector<FColumn> ColumnsOf(Core::FEnv* Env, const Core::FModelClass* Model, const FJson& Fields);
	// The clock times are read and written on: the one of the work ("tz" in the context). None: UTC.
	const std::chrono::time_zone* ClockOf(const Core::FEnv* Env);

} // namespace Strata::Server::Exchange

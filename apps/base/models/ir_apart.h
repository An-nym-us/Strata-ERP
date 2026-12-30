// Work that is saved whatever becomes of the request it is done in: a count of tries that a failed request must not take
// back, for one. It runs in a transaction of its own, as the system, and is saved at once.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// Not a table: the method is the host's, and nobody calls it from outside.
	struct FIrApart : TModel<FIrApart>
	{
		STRATA_MODEL_CLASS(FIrApart)
		static constexpr auto _name = "ir.apart";
		static constexpr auto _description = "Work Saved Apart";
		static constexpr bool _abstract = true;

		STRATA_METHOD("_run", Run)
		std::string Run_Implementation(std::string_view Model, std::string_view Method, std::string_view Text);
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view(std::string_view, std::string_view, std::string_view)> ApartRun{"_run"};
		// Has a method of a model, which takes a text and gives one, do its work apart from this request: saved when it returns,
		// and not taken back with the rest. It sees only what is saved already, not what this request changed, and must not
		// wait for what this request holds (a row it wrote, a key it locked): the two would wait for each other.
		inline std::string RunApart(const FEnv& Env, std::string_view Model, std::string_view Method, std::string_view Text)
		{
			return std::string(ApartRun(Env["ir.apart"], Model, Method, Text));
		}
	} // namespace Base

} // namespace Strata

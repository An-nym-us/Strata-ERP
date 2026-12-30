// The values the records that are there get for the fields an app brings, when it is installed or upgraded.
#pragma once

#include <set>
#include <string>
#include <utility>

namespace Strata::Core
{

	struct FEnv;
	struct FField;
	struct FModelClass;
	class FRegistry;

	// What is filled while apps are brought in line with their code, one after the other.
	struct FFilling
	{
		// Fields filled already. When several apps with a part in one model are upgraded together, the later ones leave alone
		// what the steps and data files of the earlier ones put in its new fields.
		std::set<const FField*> Filled{};
		// The columns kept from an earlier version (PlacesKept): a field that is back finds in its own what it held, and none of
		// it is written over.
		std::set<std::pair<std::string, std::string>> Kept{};

		[[nodiscard]] bool IsBack(const FModelClass& Model, const FField& Field) const;
	};

	// The fields with a default that an app brings to a model that was there already: the records it has get that
	// default too, as in Odoo. A field is new when the classes until now (`Before`) did not have it; where those are
	// not known (a newer library found at a start), when no record has a value in it.
	void FillDefaults(FEnv& Env, const std::string& App, const FRegistry* Before, FFilling& Filling);
	// The stored computed fields of the models an app has a part in, where the records that are there need them worked
	// out: none has a value, or (`Before`, the classes until now) the field is new or had another rule. That
	// happens when they are read or the transaction ends, so after the app's migration steps, which still find the old values.
	// A table of more records than are held in memory at once (RecordsAtOnce) is gone through right here, a batch at a time.
	// `Filling` one of its own: a field may get a default first and be worked out after that.
	void FillComputed(FEnv& Env, const std::string& App, const FRegistry* Before, FFilling& Filling);

} // namespace Strata::Core

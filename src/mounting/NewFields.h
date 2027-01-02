// The values the records that are there get for the fields an app brings, when it is installed or upgraded.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <utility>

namespace Strata::Core
{

	struct FEnv;
	struct FField;
	struct FModelClass;
	struct IStore;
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
		// Every column the database had for a field before (PlacesKnown), those of `Kept` as well: whoever left one empty meant it.
		std::set<std::pair<std::string, std::string>> Known{};

		[[nodiscard]] bool IsBack(const FModelClass& Model, const FField& Field) const;
		// Whether the database had the field before, under this name or an earlier one.
		[[nodiscard]] bool WasThere(const FModelClass& Model, const FField& Field) const;
	};

	// The fields with a default that an app brings to a model that was there already: the records it has get that
	// default too, as in Odoo. A field is new when no record has a value in it and the database did not have it before; one
	// that is required is filled in any case, as no record could be saved without it.
	void FillDefaults(FEnv& Env, const std::string& App, FFilling& Filling);
	// The stored computed fields of the models an app has a part in, where the records that are there need them worked
	// out: none has a value (unless people may have emptied it), or (`Before`, the classes until now) the field is new or had another rule. That
	// happens when they are read or the transaction ends, so after the app's migration steps, which still find the old values.
	// A table of more records than are held in memory at once (RecordsAtOnce) is gone through right here, a batch at a time.
	// `Filling` one of its own: a field may get a default first and be worked out after that.
	void FillComputed(FEnv& Env, const std::string& App, const FRegistry* Before, FFilling& Filling);

	// The same as FillDefaults for the fields declared in records of the database (models/Declared.h), of every app at once,
	// and as FillComputed for those a method of the app works out. What was there is told by the notes of fields, so it comes before those are renewed. A
	// new one gets its fixed value where a record has none; one that is back, or was there, only where it has to have one now.
	// `Before`: the classes until now, where they are known.
	void FillDeclared(FEnv& Env, const FRegistry* Before);
	// How many values that would write, were `Next` the classes in place of `Before`, counted no further than one past `Most`. Asked
	// before the columns of `Next` are there, or after.
	int64_t ValuesToFill(IStore& Store, const FRegistry& Next, const FRegistry& Before, int64_t Most);

} // namespace Strata::Core

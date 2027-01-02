// What earlier versions of the apps kept and the versions set up now know nothing of: it stays in the database until an
// administrator deletes it, or its app is uninstalled. The notes of it are FieldNotes.h's.
#pragma once

#include "storage/Store.h"

#include <string>
#include <vector>

namespace Strata::Host
{
	struct FKeptData;
} // namespace Strata::Host

namespace Strata::Core
{

	struct FEnv;
	class FRegistry;

	// Of these notes those that go when `App` leaves and these tables are deleted: what its earlier versions left, and what
	// is left anywhere of links into the tables, whose records are gone.
	std::vector<FFieldNote> KeptThatGo(const std::vector<FFieldNote>& Notes, const std::string& App, const std::vector<std::string>& Tables);
	// The models whose records are among these notes as a whole, and of which there is no class now.
	std::vector<std::string> ModelsKept(const FRegistry& Today, const std::vector<FFieldNote>& Kept);
	// What each of these notes stands for, in words, with how many records hold something of it; those with none are left out,
	// and those whose place is in use, where the records counted would be another's. `App`: it goes, and these tables with it; "": none does.
	std::vector<Host::FKeptData> CountKept(FEnv& Env, const std::vector<FFieldNote>& Notes, const std::string& App, const std::vector<std::string>& Tables);
	// Deletes the places of these notes with all they hold, together with `Parts`, and the notes of all of it, in the
	// environment's transaction. The files in the fields go too. A place that is in use (FPlacesInUse) is never deleted: the
	// note of one is left as it is, and who uses it is given back, in words; `Parts` with one is refused.
	std::string DeletePlaces(FEnv& Env, FStoredParts Parts, const std::vector<FFieldNote>& Going);

} // namespace Strata::Core

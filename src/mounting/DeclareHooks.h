// What the apps of a database declare out of its records (FAppDef::FromRecords): asked of each of them as the classes are
// made, and put into the classes where it fits.
#pragma once

#include "models/Declared.h"
#include "models/Registry.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{
	class FAppsTurn;
	struct IStore;
	struct FAppDef;
	struct FDatabase;
	struct FEnv;

	// Asks every app of `Plain` that declares something, each in an environment of its own whose writing is taken back. `Plain`:
	// the apps' classes with nothing declared, whose columns are there. One that fails is told in the server's log and stands
	// in `Unread`; what it declared when it was asked before goes on.
	// `Around`: they are asked within its transaction, and see what it has written and not saved.
	FGiven AskForDeclared(FDatabase& Database, const std::shared_ptr<FRegistry>& Plain, FEnv* Around = nullptr);
	// Of what was declared, what these apps did, and of the others the names, which nobody else gets while their records are
	// still in the database: their app is about to go.
	FGiven DeclaredOf(const FGiven& Given, const std::set<std::string>& Apps);
	bool DeclaresAnything(const FGiven& Given) noexcept;
	// `Plain`'s classes with all that fits, together and with what the database holds in their places. What does not is noted
	// in `Given` and told in the server's log.
	std::shared_ptr<FRegistry> AddFitting(IStore& Store, const FRegistry& Plain, FGiven& Given);
	// Tells the operator what of `Given` is left out, model by model, and takes that back once it fits: with every sync of the
	// apps and every change of what they declare.
	void NoteLeftOutDeclared(FEnv& Env, const FGiven& Given);
	// Asks anew once an app is gone, as every other server of the database does when it hears of it. What went with the app was
	// decided by what was known before; a failure here is told in the server's log, for the app is gone all the same.
	void AskAnew(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order);
	// The same once apps were set up: their steps, data files and hooks may have written what they declare. Nothing is made
	// anew where that is what is in use.
	void AskAfterSetUp(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order);
	// The classes of these apps with what was declared, set up and not in use yet, to be compared with others.
	std::shared_ptr<FRegistry> ClassesWith(const std::set<std::string>& Apps, const FGiven& Given);
} // namespace Strata::Core

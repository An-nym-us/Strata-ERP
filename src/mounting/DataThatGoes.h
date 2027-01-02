// What else goes when a model, or a field, goes with all it holds: what other models keep about it. For uninstalling an app
// and for deleting what an earlier version of one left (KeptData.h).
#pragma once

#include <Strata/Sdk.h>

#include <string>
#include <vector>

namespace Strata::Core
{

	struct FEnv;
	struct IStore;
	class FRegistry;

	// Deletes every record that meets the conditions, a part of them at a time, however many there are.
	void UnlinkAll(const FRecordset& Model, const FDomain& Conditions);
	// Some models are about another model, which they name: its own row in ir.model, screens and jobs people
	// made for it, external ids and the entries of people's inboxes, which name a record of it too. What is
	// about a model that goes is deleted: it would be of no use, or, when the app is installed again and the
	// numbers of its records start again, be about other records.
	void DeleteWhatIsAbout(const Strata::FEnv& AppEnv, const FRegistry& Staying, const std::vector<std::string>& Gone);
	// References of models that stay to records of the models that go are emptied: the numbers of those records start
	// again when the app is installed again, and would be other ones. Nothing is told of it, as of a column that goes. So are
	// those in a column that is only noted (FieldNotes.h): of an app that is switched off, or of a field that waits or was left.
	void EmptyReferences(FEnv& Env, const FRegistry& Staying, const std::vector<std::string>& Gone);
	// The files in a field, which has this column in the table of its model, also those a server of another build of the app
	// wrote its own name of it into.
	FDomain FilesIn(IStore& Store, const std::string& Model, const std::string& Table, const std::string& Column);

} // namespace Strata::Core

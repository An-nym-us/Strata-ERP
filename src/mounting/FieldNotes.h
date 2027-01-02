// What the database knows of the places that keep the fields' values (IStore::LoadFieldNotes), held against the classes of the
// apps as they are now. By it an upgrade finds a field that has another type, whose values are carried over only where every one
// of them fits, and a field the app no longer has, whose values stay until an administrator deletes them (KeptData.h).
#pragma once

#include "models/Declared.h"
#include "storage/Store.h"

#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FRegistry;

	// The column that a note of a whole table is under: the records themselves, whatever fields they have.
	inline constexpr const char* RecordsColumn = "id";

	// The places that are in use, whatever a note of something gone says of them: what the classes of today keep their records,
	// links and values in, and all that is noted of an app that is switched off, whose classes are not there to be asked.
	class FPlacesInUse
	{
	public:
		// `Given`: what apps declare in records. What is noted of an app that could not say it counts as in use, and so does the note
		// of a part that is left out for now: it has it again as soon as it fits. The places of such a part do not, for what it
		// leads to may go.
		FPlacesInUse(const FRegistry& InToday, const std::vector<FFieldNote>& Notes, const std::set<std::string>& Off, const FGiven& Given);
		// These tables go: a link into them waits for nothing any more.
		void StopWaitingFor(const std::vector<std::string>& Going);
		// Who uses a table (`Column` "" or RecordsColumn) or a column, in words; "" when nobody does.
		[[nodiscard]] std::string UsedBy(const std::string& Table, const std::string& Column) const;
		// The same of the place of a note. Every one counts as used while an app is switched off of which nothing was ever
		// noted: what it keeps is not known.
		[[nodiscard]] std::string UsedBy(const FFieldNote& Note) const;
		// Whether there is such a field now, or such a model (`Field` ""), in whatever place.
		[[nodiscard]] bool HasField(const std::string& Model, const std::string& Field) const;

	private:
		std::reference_wrapper<const FRegistry> Today;
		std::set<std::string> Tables{};
		std::set<std::pair<std::string, std::string>> Columns{};
		std::vector<FFieldNote> OfOff{};   // what is noted of apps that are switched off
		std::vector<FFieldNote> Waiting{}; // of parts that are left out now
		std::set<std::string> Unread;
		std::string Unknown{}; // a switched-off app of which nothing is noted
	};

	// Whether the values noted of a declared field were worked out by the rule it has now.
	bool IsWorkedOutBy(const FFieldNote& Note, const FField& Field);

	// The columns that have to hold values of another sort for these classes: a whole number that is to be a number with
	// decimals or a text, and any column none of whose values is to be carried over. Changes nothing. Throws, with the app, the
	// field, how many records and the id of one, but no value of it, when some record holds a value that does not fit.
	std::vector<FColumnChange> WorkOutColumnChanges(IStore& Store, const FRegistry& Next);
	// Throws where an app's own field or model would take a place that keeps what another app declared in records, whether that
	// is there now, waits or is left over: its values would become those of the other field.
	void RequirePlacesFree(IStore& Store, const FRegistry& Shipped);
	// The fields declared in records whose places hold values they do not take, or of another sort: such a field is left out, and
	// what is there is never changed for it. An app's own field may change its sort, by a step of its app.
	std::vector<FLeftOut> DeclaredThatDoNotFit(IStore& Store, const FRegistry& Registry);
	// Makes them, in the transaction that is open: the values are looked at once more, now that nobody else can write any.
	void MakeColumnChanges(IStore& Store, const FRegistry& Next, const std::vector<FColumnChange>& Changes);
	// Fields that keep their sort of column and take fewer values than before (a choice that is gone, a shorter text, links to
	// other records): throws as WorkOutColumnChanges when some record holds one that is not taken any more. Asked after the
	// apps' own steps, which may have changed those values. A renamed field (`Moved`) is held against what it was under its
	// name of before. Nothing is asked while an app is switched off (`Off`): what is missing may be its part.
	void RequireValuesFit(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off);
	// The places, table and column, of the fields that an earlier version had and the one last set up had not.
	std::set<std::pair<std::string, std::string>> PlacesKept(IStore& Store);
	// All the places that are noted, and those that values were moved to just now.
	std::set<std::pair<std::string, std::string>> PlacesKnown(IStore& Store, const std::vector<FMovedColumn>& Moved);
	// Where nothing was ever noted (a database last opened by a version from before these notes), notes which columns there are
	// before any is added, each as a place of which nothing more is known: a field that people left empty is told from a new one by
	// it. In a transaction of its own, so that it is there still when the upgrade fails and is tried again.
	void NoteColumnsOfBefore(IStore& Store);
	// Notes, in the transaction that is open, the fields these classes have. One they no longer have is noted as gone, unless
	// it is a switched-off app's or its column goes under another name (`Moved`). So is a column nothing is known of, as from
	// before these notes: it counts as left by the app its table is from.
	void RenewFieldNotes(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off);

} // namespace Strata::Core

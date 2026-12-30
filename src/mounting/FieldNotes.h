// What the database knows of the places that keep the fields' values (IStore::LoadFieldNotes), held against the classes of the
// apps as they are now. By it an upgrade finds a field that has another type, whose values are carried over only where every one
// of them fits, and a field the app no longer has, whose values stay until an administrator deletes them (KeptData.h).
#pragma once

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
		FPlacesInUse(const FRegistry& InToday, const std::vector<FFieldNote>& Notes, const std::set<std::string>& Off);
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
		std::vector<FFieldNote> OfOff{}; // what is noted of apps that are switched off
		std::string Unknown{};           // a switched-off app of which nothing is noted
	};

	// The columns that have to hold values of another sort for these classes: a whole number that is to be a number with
	// decimals or a text, and any column none of whose values is to be carried over. Changes nothing. Throws, with the app, the
	// field, how many records and the id of one, but no value of it, when some record holds a value that does not fit.
	std::vector<FColumnChange> WorkOutColumnChanges(IStore& Store, const FRegistry& Next);
	// Makes them, in the transaction that is open: the values are looked at once more, now that nobody else can write any.
	void MakeColumnChanges(IStore& Store, const FRegistry& Next, const std::vector<FColumnChange>& Changes);
	// Fields that keep their sort of column and take fewer values than before (a choice that is gone, a shorter text, links to
	// other records): throws as WorkOutColumnChanges when some record holds one that is not taken any more. Asked after the
	// apps' own steps, which may have changed those values. A renamed field (`Moved`) is held against what it was under its
	// name of before. Nothing is asked while an app is switched off (`Off`): what is missing may be its part.
	void RequireValuesFit(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off);
	// The places, table and column, of the fields that an earlier version had and the one last set up had not.
	std::set<std::pair<std::string, std::string>> PlacesKept(IStore& Store);
	// Notes, in the transaction that is open, the fields these classes have. One they no longer have is noted as gone, unless
	// it is a switched-off app's or its column goes under another name (`Moved`). So is a column nothing is known of, as from
	// before these notes: it counts as left by the app its table is from.
	void RenewFieldNotes(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off);

} // namespace Strata::Core

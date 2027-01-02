// Loading the data files of one app: the records they give, each made or updated under its external id.
#pragma once

#include "models/Registry.h"

#include <Strata/Base.h>

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FEnv;

	// The most bytes a file has that a data file names with file="...". The build refuses a larger one, too (cmake/StrataApp.cmake).
	inline constexpr size_t LargestPackedFile = size_t{1024} * 1024;

	// What the files of one app gave so far, in one environment. Reading a file is its format's work (DataFormats.h).
	class FDataLoad
	{
	public:
		FDataLoad(FEnv& LoadingEnv, std::string LoadedApp);
		FDataLoad(const FDataLoad&) = delete;
		FDataLoad& operator=(const FDataLoad&) = delete;
		FDataLoad(FDataLoad&&) = delete;
		FDataLoad& operator=(FDataLoad&&) = delete;
		~FDataLoad() = default;

		// One file; what goes wrong is thrown with the app's and the file's name.
		void LoadFile(const FAppDef::FFile& File);
		// Where in the app's files it is from now on ("data/res.partner.csv line 3"), which Fail() says.
		void NowAt(const std::string& NewPlace)
		{
			Place = NewPlace;
		}
		[[nodiscard]] const std::string& WhereNow() const noexcept
		{
			return Place;
		}
		[[noreturn]] void Fail(const std::string& Why) const;

		// The model of this name; `Where` names it, for when records cannot be given for it.
		const FModelClass* ModelOf(const std::string& Name, const std::string& Where) const;
		// The bytes of a file packed into the app's own library, written as Odoo does with the app before it
		// ("sale/static/terms.html"). Only its name is compared with those of the packed files: nothing is opened, so no
		// path leads to a file of the server or of another app. Fails when there is none, or it is larger than LargestPackedFile.
		[[nodiscard]] std::string_view PackedFile(std::string_view Path) const;
		// The record an external id names; fails when there is none.
		const FReferred& RecordOf(std::string_view Id);
		// From now on the records that are there already are those of an upgrade: what is somebody's own by now (IsKept) stays as
		// it is but for its new fields, and records a file adds to a list (Command.create) are not added once more. `KnownPlaces`: the table
		// and column of every field the database had before (FFilling::Known).
		void KeepWhatIsThere(const std::set<std::pair<std::string, std::string>>& KnownPlaces) noexcept
		{
			PlacesBefore = &KnownPlaces;
		}
		// The external ids of the records the apps' files make in this turn, of every app: such a record is given all that the files after
		// it say, as at an install.
		void NoteMadeIn(std::set<std::string>& Made) noexcept
		{
			MadeNow = &Made;
		}
		// Makes the record an external id names, or updates it when it is there already.
		void MakeOrUpdateRecord(const FModelClass* Model, const std::string& Id, const FVals& Given);
		// Gives a record that another app's files gave until now, or this app's under another id, the id it has from now on, so that
		// it is updated instead of made anew: what leads to it, and what a sequence counted, stays. Nothing when there is none, or
		// when the new id has its record already.
		void TakeOver(const FModelClass* Model, const std::string& Id, const std::string& Formerly);
		// Deletes the record an external id names, with the id; nothing when there is none.
		void DeleteRecord(std::string_view Id);
		// The records an app's files gave before and give no more go away, newest
		// first, with their ids. One that something still needs stays. When the app
		// itself is leaving (`bLeaving`), its own models have gone with their records (DeleteAppData);
		// an id of one that is met here belongs to an app whose library is gone as well, and stays.
		void DropUnseen(bool bLeaving);

		// The external ids of the records that somebody had deleted and this upgrade has made again, with commas between: a method the
		// files call finds them in the context, as "records_made_again".
		[[nodiscard]] const std::string& MadeAgain() const noexcept
		{
			return Again;
		}
		// The roles the files gave that the database did not have.
		[[nodiscard]] const std::vector<st_id>& NewRoles() const noexcept
		{
			return MadeRoles;
		}
		[[nodiscard]] const std::string& AppName() const noexcept
		{
			return App;
		}
		// The environment the records are made in: the host's own, and as apps use it.
		[[nodiscard]] FEnv& HostEnv() const noexcept
		{
			return Env;
		}
		[[nodiscard]] const Strata::FEnv& AppEnv() const noexcept
		{
			return EnvForApps;
		}

	private:
		// The row of ir.model.data for an external id; empty when there is none.
		[[nodiscard]] FRecordset DataRow(const std::string& Full) const;
		// Whether the record a row of ir.model.data names is gone now; false when something still needs it. One deleted here
		// is said in the server's log, as the files of `App` no longer have it (`Why`).
		bool DeleteUnlessNeeded(const FRecordset& Row, const std::string& ModelName, const char* Why) const;
		void NoteMade(const std::string& Full);
		// A record of a file that somebody has deleted, made anew; 0 when an upgrade cannot, for what people put in its place, and
		// for a record of another app, to which the file only adds.
		st_id MakeAgain(const FModelClass& Model, const std::string& Full, const FVals& Values);
		// Whether the database had nothing of a field before this upgrade: no column of its own, no table of links or of lines. Of an
		// inherited one, what it is where it is kept; never so of one that is kept nowhere.
		[[nodiscard]] bool IsNewHere(const FModelClass& Model, const FField& Field) const;
		// What a file gives a role, `bThere` already, without the first login among who holds it, when that is no administrator any
		// more, or an upgrade gives it a role it could have by now: who holds a role is for people to say (549).
		[[nodiscard]] FVals WithoutFirstLogin(const FVals& Values, bool bThere) const;
		// The part of what a file gives that an upgrade writes to a record that is there: see KeepWhatIsThere.
		[[nodiscard]] FVals ForUpgrade(const FModelClass& Model, const FRecordset& Record, const FVals& Values, bool bKept) const;

		FEnv& Env;
		const Strata::FEnv EnvForApps;
		const std::string App;
		std::string Place{};
		std::set<std::string> Seen{};                       // "app.id" of every record the files gave
		std::unordered_map<std::string, FReferred> Known{}; // by external id
		std::set<std::string> NotMade{};                    // those of MakeAgain that could not be made
		std::string Again{};                                // those that were, with commas between
		std::vector<st_id> MadeRoles{};
		std::set<std::string>* MadeNow = nullptr;
		const std::set<std::pair<std::string, std::string>>* PlacesBefore = nullptr; // null: the app is being installed
	};

	// Marks the records of data files that a person was the last to write (FIrModelData::Changed), so that upgrades leave them as
	// they are, as Odoo does with noupdate="1". Asked before any app is upgraded, as the steps and functions of apps write to such
	// records too. What belongs to the program (IsOfProgram: screens, menus, actions, roles, jobs) always follows it.
	void MarkChangedByPeople(FEnv& Env);

} // namespace Strata::Core

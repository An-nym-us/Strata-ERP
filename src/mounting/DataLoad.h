// Loading the data files of one app: the records they give, each made or updated under its external id.
#pragma once

#include "models/Registry.h"

#include <Strata/Base.h>

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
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
		// Makes the record an external id names, or updates it when it is there already.
		void MakeOrUpdateRecord(const FModelClass* Model, const std::string& Id, const FVals& Values);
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

		FEnv& Env;
		const Strata::FEnv EnvForApps;
		const std::string App;
		std::string Place{};
		std::set<std::string> Seen{};                       // "app.id" of every record the files gave
		std::unordered_map<std::string, FReferred> Known{}; // by external id
		std::vector<st_id> MadeRoles{};
	};

} // namespace Strata::Core

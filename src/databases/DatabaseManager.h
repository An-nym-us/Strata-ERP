// The database manager, as Odoo has one: what its screen asks of the server (client/src/databases). Whoever knows the master password
// may do everything here, and nobody else anything, not even see which databases there are. What it keeps between requests is in
// PostgreSQL (ManagerState.h), so that any of several servers answers any of them.
#pragma once

#include "Strata/Server.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabaseWork.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace Strata::Databases
{

	// The fewest characters of a master password: it opens every database there is.
	inline constexpr size_t MinMasterPassword = 12;
	// The settings file cannot be read or written: the words name it and say why.
	struct FSettingsFileClosed : FError
	{
		FSettingsFileClosed() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Writes a new master password, sealed, into the settings file, and gives it as it is written there. Throws when it is too short
	// or the file cannot be read or written (FSettingsFileClosed); `BeforeKept` runs once it is known to be taken, just before it is written.
	std::string KeepMasterPassword(const std::string& File, const std::string& New, const std::function<void()>& BeforeKept = {});

	// What takes the master password again each time, under Server::DatabasesPath.
	inline constexpr auto ManagerChanges = std::to_array<const char*>({"create", "duplicate", "backup", "restore", "remove", "password"});

	class FDatabaseManager
	{
	public:
		FDatabaseManager(FWorkSetup Setup, std::shared_ptr<FDatabaseServers> Servers);
		~FDatabaseManager(); // ends the work this server does; what was sent and made stays for the others
		FDatabaseManager(const FDatabaseManager&) = delete;
		FDatabaseManager& operator=(const FDatabaseManager&) = delete;
		FDatabaseManager(FDatabaseManager&&) = delete;
		FDatabaseManager& operator=(FDatabaseManager&&) = delete;

		// The path and query that open the manager on this computer: with the key in it, another for each start, unless the
		// settings let everybody.
		[[nodiscard]] std::string Address() const;
		// Who opens that address on this computer is given the key as a cookie, until their browser is closed, and led on to the
		// manager's page without it. Nothing for anybody else, and for any other address.
		[[nodiscard]] std::optional<Server::FReply> LetIn(const std::string& Path, const Server::FHeaders& In) const;
		// Whether this request may know that there is a manager: from this computer and with the key, unless the settings let others.
		[[nodiscard]] bool IsFor(const Server::FHeaders& In) const;
		// Whether it comes from somebody who gave the master password a while ago.
		bool IsKnown(const Server::FHeaders& In);
		// Answers what is under Server::DatabasesPath. The caller asked IsFor() first.
		//   POST /enter {password}: a pass, which the rest takes as "Authorization: Bearer"; GET /: the databases and the work under way;
		//   POST /upload {size}, /upload/<id>/<at>: a backup, in pieces; POST /word: a word that fetches the backup made last,
		//   once, and POST /fetch with it in a form: that backup.
		//   POST /create, /duplicate, /backup, /restore, /remove, /password: each takes the master password itself.
		Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In);
		// For the tests: what lasts a while (a pass, a backup, an upload) is let go as if `By` had gone by.
		void MoveClockForTests(std::chrono::minutes By) noexcept;

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;
	};

} // namespace Strata::Databases

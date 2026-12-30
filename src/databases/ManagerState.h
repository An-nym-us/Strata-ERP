// What the database manager keeps between requests, in PostgreSQL, so that any of several servers answers any of them: the
// passes given for the master password, backups being sent in pieces, backups made and waiting to be fetched, and the piece
// of work under way (DatabasesTurn.h). It is in a database of the manager's own, one for each PostgreSQL user, as the
// databases the manager lists are that user's; its name has a space, which no address opens. The bytes of backups are kept
// where the files of databases are: in a folder of data_dir, or in the bucket.
#pragma once

#include "databases/DatabaseFiles.h"
#include "records/Files.h"
#include "server/ServerSettings.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	class FPostgresConnection;
	class FSql;
	class FSqlView;
	struct FParams;
} // namespace Strata::Core

namespace Strata::Databases
{

	// How long a pass lasts after it was last used, a backup made waits to be fetched, and a backup being sent waits for its
	// next piece.
	inline constexpr std::chrono::hours PassLasts{1}, BackupLasts{1}, UploadLasts{6};
	// How long a word that fetches a backup may wait to be used: the browser uses it at once.
	inline constexpr std::chrono::minutes WordLasts{1};
	// How long the guesses of somebody at the master password count after the last.
	inline constexpr std::chrono::minutes GuessesKept{15};
	// The most passes kept at once: a new one ends the one used longest ago.
	inline constexpr int MostPasses = 100;
	// The longest a pass lasts, however often it is used: a working day.
	inline constexpr std::chrono::hours PassLastDay{24};
	// The most backups being sent at once.
	inline constexpr int MostUploads = 16;
	// How many connections to the manager's database a server keeps for its next requests: a request, the work under way and
	// its turn need one each.
	inline constexpr size_t MostKeptConnections = 4;
	// What a piece of a backup that is not being sent is answered.
	inline constexpr const char* UploadGone = "this backup is not being sent any more: begin again";

	// The name of the manager's own database for a PostgreSQL user.
	std::string ManagerDatabaseOf(const std::string& User);

	// A backup made, as it is kept: its file among the manager's, the name it is fetched under, and its size.
	struct FKeptBackup
	{
		std::string File, Name;
		uint64_t Size = 0;
	};

	class FManagerState
	{
	public:
		explicit FManagerState(const Server::FServerSettings& Options);
		~FManagerState();
		FManagerState(const FManagerState&) = delete;
		FManagerState& operator=(const FManagerState&) = delete;
		FManagerState(FManagerState&&) = delete;
		FManagerState& operator=(FManagerState&&) = delete;

		// For the tests: the clock everything here is measured by goes ahead by `By`.
		void MoveClockForTests(std::chrono::minutes By) noexcept;
		// A connection to the manager's database, made with its tables the first time. Let go of, it is kept for the next
		// Connect() unless it is in the middle of something: on Windows each new one starts a process of PostgreSQL's.
		// Throws Core::FNoConnection when the database cannot be reached, made, or is refused (RefuseOthers).
		using FConnection = std::unique_ptr<Core::FPostgresConnection, std::function<void(Core::FPostgresConnection*)>>;
		FConnection Connect();
		// Parameters whose first ($1) is how far the tests moved the clock: TimeNow is the time with it.
		[[nodiscard]] Core::FParams ParamsWithTestClock() const;

		// ---- passes, kept by what SHA-256 makes of them, each under the sealed master password it was given for ----

		// `Under` is what SHA-256 makes of the sealed master password (SealedKey): a pass and a word are used only under the
		// same one, so that changing it ends them on every server that was started with the new one, whenever they were given.
		void KeepPass(const std::string& Key, const std::string& Under);
		// Whether it is there under `Under`, and has not ended; it then lasts PassLasts from now, PassLastDay at the most.
		bool UsePass(const std::string& Key, const std::string& Under);
		// Ends them all, and every word for a backup they were given.
		void EndPasses();
		// The same where the manager's database is there, making nothing: false when it is not, which then holds no pass.
		bool EndPassesIfKept();

		// ---- guesses at the master password, counted here for every server ----

		// Counts a guess of `Who` (any text that tells the asker apart) as a wrong one, before it is looked at, and gives how
		// long it has to wait before that. `bStranger`: it also counts among those of all strangers.
		std::chrono::milliseconds CountGuess(const std::string& Who, bool bStranger);
		// It was right: what `Who` guessed before is forgotten, and of what strangers did this one.
		void TakeBackGuess(const std::string& Who, bool bStranger);

		// ---- backups being sent: each a file of the manager's, named by what SHA-256 makes of the id given out ----

		// False when MostUploads are being sent already.
		bool BeginUpload(const std::string& File, uint64_t Size);
		// Keeps the next piece, which begins at byte `At` (as it was written in the address): one piece of a backup at a time,
		// whichever server takes it. Gives how many bytes have arrived; refuses as the request is to be answered.
		uint64_t TakePiece(const std::string& File, const std::string& At, std::string_view Bytes);
		// Its size, when it is there and has arrived whole. Asking changes nothing about how long it is kept.
		std::optional<uint64_t> SizeOfUpload(const std::string& File);
		// Writes its bytes to a file of this computer; it is kept UploadLasts from now, so that it can be tried again.
		void CopyUpload(const std::string& File, uint64_t Size, const std::filesystem::path& To, const FTellProgress& Tell);

		// ---- backups made ----

		// Keeps the backup in the file `From` for BackupLasts under the name `Name`, for whoever came in under the master
		// password `Under`, and gives its file.
		std::string KeepBackup(const std::filesystem::path& From, const std::string& Name, const std::string& Under, const FTellProgress& Tell);
		// Lets a backup of `Under`'s be fetched once with the word whose SHA-256 is `Key`, within WordLasts.
		void GiveWord(const std::string& Key, const std::string& File, const std::string& Under);
		// The backup that word fetches, while it is kept and the master password is the one it was given under. The word is
		// used up by it.
		std::optional<FKeptBackup> UseWord(const std::string& Key, const std::string& Under);
		// A backup by its file, while it is kept, for whoever came in under the master password it was made under.
		std::optional<FKeptBackup> BackupOf(const std::string& File, const std::string& Under);
		// A backup is being fetched: it is kept BackupLasts from now. When that cannot be written the log says so.
		void HoldBackup(const std::string& File);
		// The master password was changed: the work and the backups under the old one go on under the new one.
		void TakeAlong(const std::string& Old, const std::string& New);
		// Where the bytes of uploads and backups are; opened, and its folder made, when it is first asked for.
		[[nodiscard]] std::shared_ptr<Core::IFileStore> Files() const;

		// Lets go of the passes, the backups and the uploads whose time is up.
		void ForgetOld();

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;
	};

	// The time now in SQL, as the tests see it: with the parameter $1 of FManagerState::ParamsWithTestClock().
	inline constexpr const char* TimeNowSql = "(pg_catalog.clock_timestamp() + pg_catalog.make_interval(mins => $1::int))";
	// When a span of `Seconds` (the SQL of a parameter, such as $3) from TimeNowSql on ends.
	Core::FSql TimeFromNowSql(Core::FSqlView Seconds);

} // namespace Strata::Databases

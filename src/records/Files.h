// Files people add to records: where their bytes are kept (the file store), and the rows of ir.attachment that
// say what they are and whose. The rows are the truth: a file no row speaks of is nobody's and is cleared away.
#pragma once

#include "records/Database.h"
#include "records/Environment.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	class FFilePlace; // src/records/FilePlace.h: whose the files are, and who may delete them
	inline constexpr int LotsOfCleanUp = 50;

	// Where the bytes of files are. A key is a name made up for one file, never one a person gave. noexcept(false): what is
	// no work here is some for a store that has such places, and that may fail.
	class IFileStore
	{
	public:
		IFileStore() = default;
		virtual ~IFileStore();
		IFileStore(const IFileStore&) = delete;
		IFileStore& operator=(const IFileStore&) = delete;
		IFileStore(IFileStore&&) = delete;
		IFileStore& operator=(IFileStore&&) = delete;
		// Puts bytes at a place in a file, making it when there is none; they are on the disk when this returns.
		// Throws FStoreFull, or an FError when the store cannot be reached.
		virtual void Put(const std::string& Key, uint64_t At, std::string_view Bytes) = 0;
		// Up to `Most` bytes from a place on: fewer only at the end of the file.
		[[nodiscard]] virtual std::string Read(const std::string& Key, uint64_t At, size_t Most) const = 0;
		// Deletes a file; one that is gone already is no error. Only bytes just put for a row that is not saved after all, and
		// those Place() lets go.
		virtual void Remove(const std::string& Key) = 0;
		// How long a file is in all; nothing when there is none, or the store does not say.
		[[nodiscard]] virtual std::optional<uint64_t> SizeOf(const std::string& /*unused*/) const noexcept(false)
		{
			return std::nullopt;
		}
		// Brings a file that is kept where it was before to this database's own place. Whether it is there now: false when
		// this server does not find it, which another one may.
		virtual bool TakeHome(const std::string& /*unused*/) noexcept(false)
		{
			return true;
		}
		// Whether a place the database used before still has the file, or cannot be asked: the folder all files were in at first
		// too, and this server's folder of a database that is in a bucket now. One that is in none of them is lost,
		// or in another server's folder: nobody has to hold it there.
		[[nodiscard]] virtual bool IsLeftBehind(const std::string& /*unused*/) const noexcept(false)
		{
			return false;
		}
		// Up to `Most` keys of files that are still in this server's own folder, where no other server finds them, while the
		// store is another.
		[[nodiscard]] virtual std::vector<std::string> KeysOnThisServer(size_t /*Most*/) const noexcept(false)
		{
			return {};
		}
		// Up to `Most` keys of files in this database's own folder last written from `After` to before `Before`; none for a
		// store that cannot tell its files from another database's.
		using FTime = std::chrono::system_clock::time_point;
		[[nodiscard]] virtual std::vector<std::string> KeysWritten(FTime /*After*/, FTime /*Before*/, size_t /*Most*/) const noexcept(false)
		{
			return {};
		}
		// Takes away what a server that stopped while it copied a file left in this database's own folder before that moment. No
		// record ever named it.
		virtual void ClearHalfCopies(FTime /*Before*/) noexcept(false)
		{
		}
		// What the place is called in the database (database.files_place).
		[[nodiscard]] virtual std::string PlaceName() const
		{
			return "yes"; // as it was written when there were only folders
		}
		// What the database says once all its files are where this store keeps them (database.files_home).
		[[nodiscard]] virtual std::string HomeName() const
		{
			return PlaceName();
		}
		// The place the store works in; none for a store of no database.
		[[nodiscard]] const FFilePlace* Place() const noexcept
		{
			return StandsIn.get();
		}
		void StandIn(std::shared_ptr<const FFilePlace> InPlace) noexcept
		{
			StandsIn = std::move(InPlace);
		}

	private:
		std::shared_ptr<const FFilePlace> StandsIn{};
	};
	// Whether a text is a key a store takes: 64 hex digits.
	constexpr bool IsFileKey(std::string_view Key) noexcept
	{
		return Key.size() == 64 && Key.find_first_not_of("0123456789abcdef") == std::string_view::npos;
	}
	// Whether a text is a database's id, which names its folder: what a person or another app could have written there is never
	// a path.
	constexpr bool IsDatabaseId(std::string_view Id) noexcept
	{
		return Id.size() == 36 && Id.find_first_not_of("0123456789abcdef-") == std::string_view::npos;
	}
	// Throws unless it is one. Asked where a place is made of the name, however often the name was read and checked before.
	void RequireDatabaseId(std::string_view Id);

	// There is no room left for the file.
	struct FStoreFull : FError
	{
		explicit FStoreFull(const char* Said = "There is no room left for files on the server. The file was not added.") noexcept(false)
			: FError(Said)
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
	};
	// How much of the computer files may take, as whoever runs it says (files_most_mb, files_free_mb), in bytes: the most that
	// those of one database may have together (0: as many as there is room for), and what is always left free of the disk
	// their folder is on, which others need too: the other databases, the backups, often PostgreSQL.
	void SetRoomForFiles(uint64_t MostOfDatabase, uint64_t AlwaysFree) noexcept;
	uint64_t MostBytesOfFiles() noexcept;
	uint64_t AlwaysFreeOnDisk() noexcept;
	// How many bytes all files of the database have together, by their rows; small copies are not in it.
	int64_t BytesOfFiles(const FRecordset& AnyFiles);
	// Throws an FStoreFull when the database's files may not have `More` bytes more.
	void RequireRoomForFiles(const FRecordset& AnyFiles, uint64_t More);

	// Files in a folder of this computer, or one several servers share: in its folder `Own` when given, reading also from the
	// folders `Before` (src/records/FileFolder.cpp). `LetsGo`: asked before each file is deleted from its own folder, which is
	// left as it is when it says no; none where whoever deletes has asked (IFileStore::Place).
	std::shared_ptr<IFileStore> OpenFolderStore(const std::string& Folder, const std::string& Own = {}, const std::vector<std::string>& Before = {}, const std::function<bool()>& LetsGo = {});
	// The store of the database the host serves, in its own folder inside `Folder`: made and marked the first time; a copy of
	// a database takes a folder of its own and only reads the one it came from.
	std::shared_ptr<IFileStore> OpenDatabaseFiles(const std::string& Folder);

	// The store in use; none until one is set: files are then refused, and all else works.
	void SetFileStore(std::shared_ptr<IFileStore> Given);
	std::shared_ptr<IFileStore> FileStore();

	// What a file is, told from its first bytes and never from what its sender calls it.
	struct FFileKind
	{
		std::string Mime;
		bool bShown = false; // a browser may show it inside Strata: it holds nothing that runs there
		bool bPicture = false;
	};
	FFileKind KindOfBytes(std::string_view Start);

	inline constexpr uint64_t MostFileBytes = uint64_t{2} * 1024 * 1024 * 1024;
	inline constexpr size_t FilePieceBytes = size_t{8} * 1024 * 1024; // one request of an upload, at the most
	inline constexpr size_t LeastPieceBytes = size_t{256} * 1024;     // and at the least, but for the last: in a bucket each is an object (551)
	inline constexpr size_t MostSmallBytes = size_t{400} * 1024;      // the small copy of a picture
	inline constexpr size_t MostFileNameBytes = 1024;                 // a name is sent back with every read of the file

	// Bytes were just put in the store under this key for a row this environment has not saved yet: they go again if it is
	// taken back.
	void NoteBytesStored(FEnv* Env, const std::string& Key);
	// Gives the file a small copy of its picture, unless it has one: then false, and no bytes are stored, or they go again.
	// The bytes are in the store before the file's row is held, so that of two at once only one is kept, and a slow store
	// holds up nobody (415).
	bool AddSmallCopy(const FRecordset& File, std::string_view Bytes);
	// The keys of bytes in the store that values for a file's row name (store_key, small_key).
	std::vector<std::string> KeysInValues(const FVals& Values);
	// Throws that a file may not be given to a record: in the same words whether it is another's or there is none (496).
	[[noreturn]] void RefuseFile();
	// Holds the bytes these keys name to the end of the transaction: a row made to name them and the deletion of the last row
	// that does wait for each other (413). Keys are held in BytesLockGroups groups, so that a deletion of many files holds
	// that many locks at the most (PostgreSQL keeps them in a shared table of fixed size), each once and in their order across
	// the transaction: a group below one held already is taken only if it is free, else this throws a clash ("try again").
	void HoldBytes(FEnv* Env, const std::vector<std::string>& Keys);
	inline constexpr int BytesLockGroups = 256;
	// The keys of bytes these files name, each once.
	std::vector<std::string> KeysOf(const FRecordset& Files);
	// The files `Naming` are to be made or changed to name the bytes of these keys: refused unless another file still names
	// them, which is asked with the bytes held (HoldBytes), or this transaction stored them and has not written them down to
	// go. Bytes nobody names are gone, or going (413). Bytes this transaction stored are not held: nobody else knows them.
	void RequireBytesStillNamed(FEnv* Env, std::vector<std::string> Keys, const std::vector<st_id>& Naming);
	// Holds the rows of these files to the transaction, in the order of their ids, then the bytes they name (HoldBytes): a
	// deletion and a row made or changed to name the same bytes wait for each other, so that bytes are counted when a file
	// goes, or the row is refused (413). Gives those keys, as the rows hold them once held. Throws when a file is gone.
	std::vector<std::string> HoldFiles(FEnv* Env, const std::vector<st_id>& Ids);

	// After records were written or made: the files their file fields name now belong to them, and the ones they named
	// before are deleted. Refuses a file that is another record's, or that somebody else is adding. `Slots`: the fields written; none:
	// all, of records made just now.
	void SettleFiles(FEnv* Env, FModelClass* Model, const std::vector<uint32_t>* Slots, const std::vector<st_id>& Ids);
	// The field that a file's row names (res_field), as this server's classes call it: a server that runs another build of the
	// app writes there what the field is called in that one. None when the model has no such field.
	const FField* FieldNamedInFile(FEnv* Env, const FModelClass* Model, const std::string& Name);
	// The records are deleted: their files go with them.
	void DeleteFilesOf(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids);
	// These rows of ir.attachment are being deleted: writes down that their bytes go, in the same transaction.
	void NoteFilesGoing(FEnv* Env, const std::vector<st_id>& Ids);
	// Deletes the bytes of files whose rows are gone for good, which were written down to go, when the store's place lets
	// them go (src/records/FilePlace.h) and no row names them after all. What cannot be deleted now stays written down for the
	// next time. `MostLots`: of 200 files each. Whoever deletes waits for one lot at the most, and the clean-up of the hour does
	// the rest (551).
	void RemoveNotedFiles(FDatabase* Database, int MostLots = LotsOfCleanUp) noexcept;

	// src/records/FileRounds.cpp, what is done with the files now and then:
	// Which of these keys rows of `Files` (ir.attachment, or ir.attachment.going) name.
	std::set<std::string> NamedKeys(const FRecordset& Files, const std::vector<std::string>& Keys);
	// What every server does with its file store each hour: it changes the word of the place's mark, and brings files home that
	// are still elsewhere. Moving many takes hours: no job or request waits for it.
	class FFileRounds
	{
	public:
		// Does one short piece of the work, which uses the database, and says whether to go on: a server that stops leaves the
		// rest for the next time.
		using FStep = std::function<bool(const std::function<void()>&)>;
		void LookAfterFiles(const FStep& Step);

	private:
		std::chrono::steady_clock::time_point NextWhole{}; // when all files are looked at again, after some were not found
	};
	// Tells the operator of files that no row names, and of deleted ones whose bytes are still kept after a day.
	void TellWhatStays(const Strata::FEnv& System, const IFileStore& Store);

} // namespace Strata::Core

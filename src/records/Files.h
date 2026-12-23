// Files people add to records: where their bytes are kept (the file store), and the rows of ir.attachment that
// say what they are and whose. The rows are the truth: a file no row speaks of is nobody's and is cleared away.
#pragma once

#include "records/Database.h"
#include "records/Environment.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	// Where the bytes of files are. A key is a name made up for one file, never one a person gave.
	class IFileStore
	{
	public:
		virtual ~IFileStore() = default;
		// Puts bytes at a place in a file, making it when there is none; they are on the disk when this returns.
		// Throws FStoreFull, or an FError when the store cannot be reached.
		virtual void Put(const std::string& Key, uint64_t At, std::string_view Bytes) = 0;
		// Up to `Most` bytes from a place on: fewer only at the end of the file.
		virtual std::string Read(const std::string& Key, uint64_t At, size_t Most) const = 0;
		// Deletes a file; one that is gone already is no error.
		virtual void Remove(const std::string& Key) = 0;
		// A file kept where all databases kept theirs before each had a folder of its own is moved to this database's.
		virtual void TakeHome(const std::string&)
		{
		}
		// Up to `Most` keys of files in this database's own folder last written from `After` to before `Before`; none for a
		// store that cannot tell its files from another database's.
		using FTime = std::chrono::system_clock::time_point;
		virtual std::vector<std::string> KeysWritten(FTime /*After*/, FTime /*Before*/, size_t /*Most*/) const
		{
			return {};
		}
		// What the place is called in the database (database.files_place).
		virtual std::string PlaceName() const
		{
			return "yes"; // as it was written when there were only folders
		}
		// What the database says once all its files are where this store keeps them (database.files_home).
		virtual std::string HomeName() const
		{
			return PlaceName();
		}
	};
	// Whether a text is a key a store takes: 64 hex digits.
	bool IsFileKey(std::string_view Key);
	// Whether a text is a database's id, which names its folder: what a person or another app could have written there is never
	// a path.
	bool IsDatabaseId(std::string_view Id);

	// There is no room left for the file.
	struct FStoreFull : FError
	{
		using FError::FError;
	};

	// Files in a folder of this computer, or one several servers share: in its folder `Own` when given, reading also from the
	// folders `Before` (src/records/FileFolder.cpp).
	std::shared_ptr<IFileStore> OpenFolderStore(const std::string& Folder, const std::string& Own = {}, const std::vector<std::string>& Before = {});
	// The store of the database the host serves, in its own folder inside `Folder`: made and marked the first time; a copy of
	// a database takes a folder of its own and only reads the one it came from.
	std::shared_ptr<IFileStore> OpenDatabaseFiles(const std::string& Folder);
	// The same wherever the files are. `Mark` says whether the place called by the first text is this database's, which the
	// second text tells apart from all others, and marks it when it is new. `Open` makes the store: the place's name, and those
	// of the places this database used before.
	std::shared_ptr<IFileStore> OpenMarkedFiles(const std::function<bool(const std::string&, const std::string&)>& Mark,
	                                            const std::function<std::shared_ptr<IFileStore>(const std::string&, const std::vector<std::string>&)>& Open);

	// The store in use; none until one is set: files are then refused, and all else works.
	void SetFileStore(std::shared_ptr<IFileStore> Store);
	std::shared_ptr<IFileStore> FileStore();

	// What a file is, told from its first bytes and never from what its sender calls it.
	struct FFileKind
	{
		std::string Mime;
		bool bShown = false; // a browser may show it inside Strata: it holds nothing that runs there
		bool bPicture = false;
	};
	FFileKind KindOfBytes(std::string_view Start);

	constexpr uint64_t MostFileBytes = uint64_t(2) * 1024 * 1024 * 1024;
	constexpr size_t FilePieceBytes = size_t(8) * 1024 * 1024; // one request of an upload
	constexpr size_t MostSmallBytes = size_t(400) * 1024;      // the small copy of a picture
	constexpr size_t MostFileNameBytes = 1024;                 // a name is sent back with every read of the file

	// Bytes were just put in the store under this key for a row this environment has not saved yet: they go again if it is
	// taken back.
	void NoteBytesStored(FEnv* Env, const std::string& Key);
	// Gives the file a small copy of its picture, unless it has one: then false. Holds the file's row first, so that of two
	// at once only one is kept.
	bool AddSmallCopy(const FRecordset& File, std::string_view Bytes);

	// After records were written or made: the files their file fields name now belong to them, and the ones they named
	// before are deleted. Refuses a file that is another record's, or that somebody else is adding. `Slots`: the fields written; none: all.
	void SettleFiles(FEnv* Env, FModelClass* Model, const std::vector<uint32_t>* Slots, const std::vector<st_id>& Ids);
	// The records are deleted: their files go with them.
	void DeleteFilesOf(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids);
	// These rows of ir.attachment are being deleted: writes down that their bytes go, in the same transaction.
	void NoteFilesGoing(FEnv* Env, const std::vector<st_id>& Ids);
	// Deletes the bytes of files whose rows are gone for good, which were written down to go. What cannot be
	// deleted now stays written down for the next time.
	void RemoveNotedFiles(FDatabase* Database) noexcept;

} // namespace Strata::Core

// Whose the bytes of files are, and who may delete them. That is settled here, once: whatever marks a place for files, reads
// another's or deletes from one asks it here.
//
// A place is a folder, or a name in a bucket, and is called by a database's id (database.uuid).
//
// 1. A place belongs to the one database its mark names (a note beside the files). The mark says what tells the database apart
//    (IStore::Fingerprint) and a word, which the database knows (database.files_claim) and its servers change at every start
//    and every hour. A copy that PostgreSQL made of a database has another fingerprint. A copy of the whole PostgreSQL server
//    has the same, and is known by the word: only the database that changed it last knows it. Either copy takes a place of its
//    own, and only reads the one it came from.
// 2. Only the owner deletes in a place, once it is certain that it is the owner (see WhyFilesStay), and only what it wrote
//    down itself to go (ir.attachment.going). That no row names a file is no reason: a row of another database may. Such files
//    are counted and told to the operator.
// 3. While a copy still reads a place nothing is deleted there. The copy leaves a note beside the mark, writes it again every
//    hour, and takes it away once it has at home all that is there. What was to go waits for that, but not for a copy that has
//    not been seen for a month: that one is gone, and nobody else could take its note away.
// 4. The database manager puts files beside a copy it makes, in the folders they had: places of before that are the copy's
//    alone, which it says there (CopiedNote). In those the copy deletes too.
// 5. Where any of this cannot be told, the bytes stay. It is tried again every hour, and what stays is told.
#pragma once

#include "records/Files.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	// The notes beside the files of places: whose a place is, and who else reads it. In a folder they are files, in a bucket objects.
	// Each throws when it cannot be done or told, which is never taken for "there is none".
	class IPlaceNotes
	{
	public:
		IPlaceNotes() = default;
		virtual ~IPlaceNotes();
		IPlaceNotes(const IPlaceNotes&) = delete;
		IPlaceNotes& operator=(const IPlaceNotes&) = delete;
		IPlaceNotes(IPlaceNotes&&) = delete;
		IPlaceNotes& operator=(IPlaceNotes&&) = delete;
		// What a note says; nothing when there is none.
		[[nodiscard]] virtual std::optional<std::string> Read(const std::string& Place, const std::string& Note) const = 0;
		// Writes a note that is not there yet, making the place. False: it is there, and stays as it is.
		virtual bool Make(const std::string& Place, const std::string& Note, const std::string& Text) = 0;
		// Writes a note in place of the one that is there.
		virtual void Write(const std::string& Place, const std::string& Note, const std::string& Text) = 0;
		// Takes a note away; one that is gone already is no error.
		virtual void Remove(const std::string& Place, const std::string& Note) = 0;
		// The notes of a place whose names begin so.
		[[nodiscard]] virtual std::vector<std::string> NotesOf(const std::string& Place, const std::string& Beginning) const = 0;
	};
	// Of the places in a folder of this computer, or one several servers share (src/records/FileFolder.cpp).
	std::shared_ptr<IPlaceNotes> NotesInFolder(const std::string& Folder);

	// A database's claim to its place, as it keeps it itself (database.files_claim).
	struct FPlaceClaim
	{
		std::string Word{}; // the mark's
		std::string Next{}; // the one a server is about to write there: when it stopped in between, either may be in the mark
		std::string Run{};  // which run of PostgreSQL the claim was made under (IStore::RunningSince)
		int64_t Since = 0;  // while it is not certain yet: since when it stands, in seconds; 0 once it is
		int64_t Taken = 0;  // when a copy took this place of its own, in seconds; 0: it had no other before

		static FPlaceClaim Read(const std::string& Text);
		[[nodiscard]] std::string Text() const;
		[[nodiscard]] bool Knows(std::string_view Said) const noexcept;
	};

	// What a place is asked with: whose it should be.
	struct FPlaceOwner
	{
		std::string Own{}, Fingerprint{}, Running{}; // the place's name, IStore::Fingerprint and IStore::RunningSince
		FPlaceClaim Claim{};
	};
	// Whether the place's mark has this fingerprint: it is this database's, or that of a copy of the whole server it is on.
	bool IsMarkedLike(const IPlaceNotes& Notes, const FPlaceOwner& Owner);
	// Why nothing may be deleted in the place, for a person to read; empty: it may be. It may be once the mark is this database's
	// and it is certain that no copy of the whole server wrote it, and while nobody else reads files there.
	std::string WhyFilesStay(const IPlaceNotes& Notes, const FPlaceOwner& Owner);
	// Who may still read files in a place, for a person to read; empty: nobody but the database `But`.
	std::string WhoStillReads(const IPlaceNotes& Notes, const std::string& Place, const std::string& But = {});
	// Why one of the places in the folder of a database that was removed stays; empty: it was that database's alone. `Before`:
	// the places it used before. Of a database that cannot be asked any more (an owner without a name) none can be told.
	std::string WhyPlaceStays(const IPlaceNotes& Notes, const std::string& Place, const FPlaceOwner& Owner, const std::vector<std::string>& Before);
	// The note in a place of before whose files the database manager brought beside a copy: nobody else has them there.
	inline constexpr const char* CopiedNote = "copied";
	inline constexpr const char* ReaderNote = "reading-"; // and the id of a copy that still reads files there
	// Whether a place says anything of whose it is: by its mark, or by the note above. One that a copy read in and that says
	// nothing cannot be asked now: its folder is away, or an empty one stands where the shared one was.
	bool SaysWhose(const IPlaceNotes& Notes, const std::string& Place);
	// The database `Own` is gone, or has all its files at home: it does not read any of the places `Before` any more.
	void ForgetReader(IPlaceNotes& Notes, const std::string& Own, const std::vector<std::string>& Before);

	// The folder a database had its files in before it had a bucket. A copy of the whole PostgreSQL server that was given a
	// bucket of its own may find the folder of the first here: what is there is copied by whoever names it, but goes only once
	// the folder's own mark says that it is this database's (database.files_folder_claim), as in any other place.
	class FFolderOfBefore
	{
	public:
		explicit FFolderOfBefore(std::shared_ptr<IPlaceNotes> InNotes) noexcept
			: Notes(std::move(InNotes))
		{
		}
		FFolderOfBefore(const FFolderOfBefore&) = delete;
		FFolderOfBefore& operator=(const FFolderOfBefore&) = delete;
		FFolderOfBefore(FFolderOfBefore&&) = delete;
		FFolderOfBefore& operator=(FFolderOfBefore&&) = delete;
		~FFolderOfBefore() = default;
		// What the database says of itself and of its claim to the folder at this moment.
		void Learn(const FPlaceOwner& Now)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Owner = Now;
		}
		// Whether the folder's mark is this database's, though it may not be certain yet that no copy has the same.
		bool IsMarkKnown() const;
		// Whether files may be deleted there at this moment.
		bool LetsGo() const;
		IPlaceNotes& Marks() const noexcept
		{
			return *Notes;
		}

	private:
		FPlaceOwner Learned() const
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Owner;
		}

		std::shared_ptr<IPlaceNotes> Notes;
		mutable std::mutex Mutex{};
		FPlaceOwner Owner{};
	};

	// The place of the database the host serves, which a file store works in (IFileStore::Place).
	class FFilePlace
	{
	public:
		using FOpen = std::function<std::shared_ptr<IFileStore>()>;

		FFilePlace(std::shared_ptr<IPlaceNotes> InNotes, std::string InOwn, std::vector<std::string> InBefore, FOpen InAgain, std::shared_ptr<FFolderOfBefore> InFolder = nullptr) noexcept
			: Notes(std::move(InNotes)), Own(std::move(InOwn)), Before(std::move(InBefore)), Again(std::move(InAgain)), Folder(std::move(InFolder))
		{
		}
		// Why nothing may be deleted here at this moment; empty: it may be. Asked with the environment that knows what goes.
		std::string WhyNothingGoes(FEnv* Env) const;
		// Changes the word of the mark, as every hour, and gives the store to use from now on: it is in another place when this
		// one turned out to be another database's.
		[[nodiscard]] std::shared_ptr<IFileStore> LookAgain() const
		{
			return Again();
		}
		// Whether every server of the database keeps files here by now: one of a copy may have used the place of before for up to
		// an hour after another took this one.
		static bool IsEveryServerHere(FEnv* Env);
		// The database has at home all that was in the places of before.
		void ReadsNoOther() const
		{
			ForgetReader(*Notes, Own, Before);
		}
		// Whether files may be taken away from the folder they were in before there was a bucket.
		[[nodiscard]] bool LetsFolderGo() const
		{
			return Folder && Folder->LetsGo();
		}
		// Whether nothing says that the folder of before is this database's: what is in it is copied, and never deleted.
		[[nodiscard]] bool IsFolderPassedOver() const
		{
			return Folder && !Folder->IsMarkKnown();
		}
		[[nodiscard]] const std::string& Name() const noexcept
		{
			return Own;
		}

	private:
		std::shared_ptr<IPlaceNotes> Notes;
		std::string Own;
		std::vector<std::string> Before; // the places it used before it was found to be a copy
		FOpen Again;
		std::shared_ptr<FFolderOfBefore> Folder; // none: they are in a folder still, or this server has none of before
	};

	// Opens the store of the database the host serves, in the place that is its own: marked now, or by it before. `Open` makes
	// the store: the place's name, and those of the places this database used before. `Folder`: where the files were before
	// this place was in a bucket, when this server has it.
	using FOpenPlace = std::function<std::shared_ptr<IFileStore>(const std::string& Own, const std::vector<std::string>& Before)>;
	std::shared_ptr<IFileStore> OpenMarkedFiles(const std::shared_ptr<IPlaceNotes>& Notes, const FOpenPlace& Open, const std::shared_ptr<FFolderOfBefore>& Folder = nullptr);

} // namespace Strata::Core

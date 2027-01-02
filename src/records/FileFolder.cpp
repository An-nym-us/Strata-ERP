// The file store in a folder of this computer, or one several servers share. Each database keeps its files in a folder of its
// own there, and a copy only reads the one it came from (the owner, 2026-12-15); whose a folder is, says FilePlace.h.
#include "records/Files.h"
#include "Strata/Sdk.h"
#include "basics/OpenFile.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "records/FilePlace.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace FileSystem = std::filesystem;

	namespace
	{

		// Two letters of the key make a folder: no folder then holds millions of files.
		FileSystem::path PathOfFile(const FileSystem::path& Folder, const std::string& Key)
		{
			if (!IsFileKey(Key))
			{
				throw FError("not the key of a file");
			}
			return Folder / Key.substr(0, 2) / Key;
		}

		// The notes of places in a folder. Another server may be reading or writing one at that moment, which Windows refuses:
		// it is tried for a second.
		class FFolderNotes : public IPlaceNotes
		{
		public:
			FFolderNotes(const FFolderNotes&) = delete;
			FFolderNotes& operator=(const FFolderNotes&) = delete;
			FFolderNotes(FFolderNotes&&) = delete;
			FFolderNotes& operator=(FFolderNotes&&) = delete;
			~FFolderNotes() override = default;
			explicit FFolderNotes(const std::string& Folder)
				: Root(OfAnyLength(PathFrom(Folder)))
			{
			}
			[[nodiscard]] std::optional<std::string> Read(const std::string& Place, const std::string& Note) const override
			{
				const FileSystem::path Path = PathOf(Place, Note);
				std::string Said;
				bool bThere = true;
				Try("read", Path, [&]
				{
					std::error_code Problem;
					Said.assign(MostNoteBytes, '\0');
					bThere = FileSystem::status(Path, Problem).type() != FileSystem::file_type::not_found;
					const FOpenFile Kept = bThere ? OpenFile(Path, "rb") : FOpenFile(nullptr, &std::fclose);
					const std::optional<size_t> Read = Kept ? ReadBytes(Kept.get(), TListView<char>(Said)) : std::nullopt;
					Said.resize(Read.value_or(0));
					return !bThere || Read.has_value();
				});
				return bThere ? std::optional(Said) : std::nullopt;
			}
			bool Make(const std::string& Place, const std::string& Note, const std::string& Text) override
			{
				const FileSystem::path Path = PathOf(Place, Note);
				std::error_code Problem;
				FileSystem::create_directories(Path.parent_path(), Problem);
				if (!FileSystem::exists(Path, Problem))
				{
					if (FOpenFile const Made = OpenFile(Path, "wbx"))
					{ // the first: nobody else can have made it in between
						Fill(Path, Made.get(), Text);
						return true;
					}
				}
				if (!FileSystem::exists(Path, Problem))
				{
					throw FError("the folder for files cannot be written to: " + Utf8Of(Path));
				}
				return false;
			}
			void Write(const std::string& Place, const std::string& Note, const std::string& Text) override
			{
				const FileSystem::path Path = PathOf(Place, Note);
				const FileSystem::path Beside = PathOf(Place, "new-" + Note); // no name NotesOf() is asked for
				Try("written", Path, [&]
				{
					FOpenFile Made = OpenFile(Beside, "wb");
					if (!Made)
					{
						return false; // untested: as above, and the server's user may not write there
					}
					Fill(Beside, Made.get(), Text);
					Made.reset();
					std::error_code Problem;
					FileSystem::rename(Beside, Path, Problem);
					return !Problem;
				});
			}
			void Remove(const std::string& Place, const std::string& Note) override
			{
				const FileSystem::path Path = PathOf(Place, Note);
				Try("removed", Path, [&]() noexcept
				{
					std::error_code Problem;
					FileSystem::remove(Path, Problem);
					return !Problem || Problem == std::errc::no_such_file_or_directory; // untested: as above
				});
			}
			[[nodiscard]] std::vector<std::string> NotesOf(const std::string& Place, const std::string& Beginning) const override
			{
				std::vector<std::string> Out;
				for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(PathOf(Place, ""))) // throws when it cannot be told
				{
					if (const std::string Name = Utf8Of(One.path().filename()); Name.starts_with(Beginning))
					{
						Out.push_back(Name);
					}
				}
				return Out;
			}

		private:
			static constexpr size_t MostNoteBytes = 1000;

			// A place is a database's id and never a path, whoever wrote it wherever it was read from (467).
			[[nodiscard]] FileSystem::path PathOf(const std::string& Place, const std::string& Note) const
			{
				RequireDatabaseId(Place);
				return Root / Place / Note;
			}
			static void Fill(const FileSystem::path& Path, std::FILE* Into, const std::string& Text)
			{
				if (!WriteBytes(Into, Text) || !OnDisk(Into) || !NamedOnDisk(Path.parent_path()))
				{
					throw FError("the folder for files cannot be written to: " + Utf8Of(Path)); // untested: a full disk
				}
			}
			static void Try(const char* What, const FileSystem::path& Path, const std::function<bool()>& Work)
			{
				for (int Left = 20; !Work(); --Left)
				{
					if (Left == 0) // untested (another number): it is only given up sooner or later
					{
						throw FError(std::string("the note that says whose the files are cannot be ") + What + ": " + Utf8Of(Path));
					}
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
				}
			}

			FileSystem::path Root;
		};

		// Writes one piece of a file and closes it; what the system says is wrong when it could not.
		std::optional<int> WhyNotWritten(const FileSystem::path& Path, bool bNew, uint64_t At, std::string_view Bytes)
		{
			errno = 0; // untested: what an earlier call left there would only be read after a full disk
			FOpenFile const File = OpenFile(Path, bNew ? "wb" : "r+b");
			if (File && GoTo(File.get(), At) && WriteBytes(File.get(), Bytes) && OnDisk(File.get()) && (!bNew || NamedOnDisk(Path.parent_path()))) // untested (without "OnDisk(File.get())"): as OnDisk
			{
				return std::nullopt;
			}
			return errno;
		}

		// Files in a folder that several servers may share. What is put is on the disk itself before anybody is told so, a full
		// disk is said as what it is, and nothing outside its own folder is changed but what lies where all files were before.
		class FFolderStore : public IFileStore
		{
		public:
			FFolderStore(const FFolderStore&) = delete;
			FFolderStore& operator=(const FFolderStore&) = delete;
			FFolderStore(FFolderStore&&) = delete;
			FFolderStore& operator=(FFolderStore&&) = delete;
			~FFolderStore() override = default;

		private:
			FileSystem::path Root;                          // the folder as given: before folders per database, every file was here
			FileSystem::path Home;                          // this database's own folder in it; Root itself for a store of no database
			std::vector<FileSystem::path> EarlierFolders{}; // folders this database used before it was found to be a copy: read, never changed
			bool bSharedIsOurs = true;                      // false: it is a copy, and what lies in Root itself is the first's
			std::function<bool()> LetsGo;                   // whether files may go from its own folder; none: whoever deletes has asked

			// Where the bytes of a key are: at home, where a file of the shared layout is moved first; else in a folder of before.
			// To a copy the shared layout is such a folder too: the first may not have brought its files home yet (566).
			// review: of two copies that both never ran since there are folders of their own neither has a name yet, so that none can
			// be told to be the copy: whichever comes first moves the files. Such copies need a data_dir each
			[[nodiscard]] FileSystem::path Found(const std::string& Key) const
			{
				FileSystem::path Path = PathOfFile(Home, Key);
				std::error_code Problem;
				if (Home == Root || FileSystem::exists(Path, Problem))
				{
					return Path;
				}
				const FileSystem::path Shared = PathOfFile(Root, Key);
				if (FileSystem::exists(Shared, Problem))
				{
					if (!bSharedIsOurs)
					{
						Path = Shared;
						return Path;
					}
					FileSystem::create_directories(Path.parent_path(), Problem);
					FileSystem::rename(Shared, Path, Problem); // another server may have moved it already; one being read stays for now
					if (!FileSystem::exists(Path, Problem))
					{
						Path = Shared;
					}
					return Path;
				}
				for (const FileSystem::path& Folder : EarlierFolders)
				{
					if (FileSystem::exists(PathOfFile(Folder, Key), Problem))
					{
						Path = PathOfFile(Folder, Key);
						break;
					}
				}
				return Path;
			}

			// Whether the files in a folder of before are this database's alone: the database manager brought them beside the copy
			// it made, and says so there. A copy of the whole server may use the same folder, and has a note of its own there while
			// it reads it.
			[[nodiscard]] bool IsForThisAlone(const FileSystem::path& Folder) const
			{
				if (!FileSystem::exists(Folder / CopiedNote))
				{
					return false;
				}
				return WhoStillReads(FFolderNotes(Utf8Of(Root)), Utf8Of(Folder.filename()), Utf8Of(Home.filename())).empty();
			}

			// Whether the folders of before are there to be asked for a file. One that is away looks like one without the file: the
			// system says "there is none" of all in it, and on Linux an empty folder stands where it was mounted. They stand side by
			// side, so one that can be read shows that all are there: another beside it that says nothing went with its database, or
			// is from before there were marks, and holds nothing back.
			// review: beside a bucket (LetsGo) a server may never have had a folder of before, so there only the folder as a whole
			// is asked for; a server started without its shared folder, with an empty one in its place, is not told from that
			[[nodiscard]] bool AreEarlierThere() const
			{
				std::error_code Problem;
				if (!FileSystem::is_directory(Home, Problem)) // made when this store was opened
				{
					return false;
				}
				const FFolderNotes Notes(Utf8Of(Root));
				return LetsGo || EarlierFolders.empty() || std::ranges::any_of(EarlierFolders, [&](const FileSystem::path& Folder)
				{ return SaysWhose(Notes, Utf8Of(Folder.filename())); });
			}

			// Where bytes are written: at home, in a file of its own. One found in a folder of before is copied first, and so is
			// one that has another name as well (a copy of the database, a backup being made): that one stays as it is.
			[[nodiscard]] FileSystem::path ForWriting(const std::string& Key) const
			{
				const FileSystem::path Where = Found(Key);
				FileSystem::path Path = PathOfFile(Home, Key);
				std::error_code Problem;
				if (FileSystem::exists(Where, Problem) && (Where != Path || FileSystem::hard_link_count(Where, Problem) > 1))
				{
					FileSystem::create_directories(Path.parent_path(), Problem);
					CopyToDisk(Where, Path);
				}
				return Path;
			}

		public:
			FFolderStore(const std::string& Folder, const std::string& Own, const std::vector<std::string>& Earlier, std::function<bool()> InLetsGo)
				: Root(OfAnyLength(PathFrom(Folder))), Home(Own.empty() ? Root : Root / Own), LetsGo(std::move(InLetsGo))
			{
				if (!Own.empty())
				{
					RequireDatabaseId(Own);
				}
				std::error_code Problem;
				MakePrivateFolder(Root); // what the files hold is for the server alone (247)
				FileSystem::create_directories(Home, Problem);
				if (!FileSystem::is_directory(Home, Problem))
				{
					throw FError("the folder for files cannot be used: " + Folder);
				}
				for (const std::string& One : Earlier)
				{
					EarlierFolders.push_back(Root / One);
				}
				bSharedIsOurs = Earlier.empty();
			}
			void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
			{
				std::error_code Problem;
				if (FileSystem::space(Home, Problem).available < AlwaysFreeOnDisk() + Bytes.size()) // as much as a number goes where it cannot be told
				{
					throw FStoreFull();
				}
				const FileSystem::path Path = ForWriting(Key);
				FileSystem::create_directories(Path.parent_path(), Problem);
				const bool bNew = !FileSystem::exists(Path, Problem);
				if (bNew && At > 0)
				{ // its first piece was written, and it has gone since: a new file would start with zeros
					throw FError("The file is not there any more. Add it again.");
				}
				const std::optional<int> Failed = WhyNotWritten(Path, bNew, At, Bytes);
				if (!Failed)
				{
					return;
				}
				if (bNew)
				{                                      // nothing names it, so nothing would ever take the part that was written away
					FileSystem::remove(Path, Problem); // untested: no test fills a disk
				}
				if (*Failed == ENOSPC || FileSystem::space(Home, Problem).available < Bytes.size()) // untested: as above
				{
					throw FStoreFull(); // untested: as above
				}
				throw FError("Files cannot be kept right now. The file was not added.");
			}
			[[nodiscard]] std::string Read(const std::string& Key, uint64_t At, size_t Most) const override
			{
				std::string Out(Most, '\0');
				const FOpenFile File = OpenFile(Found(Key), "rb");
				if (!File || !GoTo(File.get(), At))
				{
					throw FError("The file cannot be read right now.");
				}
				const std::optional<size_t> Read = ReadBytes(File.get(), TListView<char>(Out));
				if (!Read) // untested: a disk that fails, or a share that is gone in the middle of it
				{
					throw FError("The file cannot be read right now."); // untested: as above; fewer bytes would pass for the end of the file
				}
				Out.resize(*Read);
				return Out;
			}
			[[nodiscard]] std::optional<uint64_t> SizeOf(const std::string& Key) const override
			{
				std::error_code Problem;
				const FileSystem::path Where = Found(Key);
				const uint64_t Size = FileSystem::file_size(Where, Problem);
				return Problem ? std::nullopt : std::optional(Size);
			}
			// A folder of before is left as it is, and for a copy the shared layout: the database it was found to be a copy of may
			// still name the file. But not one whose files were only brought here for this database.
			void Remove(const std::string& Key) override
			{
				// review: whether one earlier folder brought here for this database is reason enough to delete from the shared one, for a copy above all
				const bool bShared = bSharedIsOurs || std::ranges::any_of(EarlierFolders, [&](const FileSystem::path& Folder)
				{ return IsForThisAlone(Folder); }); // all of it was brought here for this one
				const FileSystem::path Own = PathOfFile(Home, Key);
				const FileSystem::path Shared = bShared ? PathOfFile(Root, Key) : Own;
				if (!LetsGo || ((FileSystem::exists(Own) || FileSystem::exists(Shared)) && LetsGo())) // untested (without "exists"): only asked for nothing
				{
					FileSystem::remove(Own); // throws when it is there and cannot go
					FileSystem::remove(Shared);
				}
				for (const FileSystem::path& Folder : EarlierFolders)
				{
					if (IsForThisAlone(Folder))
					{
						FileSystem::remove(PathOfFile(Folder, Key));
					}
				}
			}
			// review: the shared layout is one of the places a file may still be, for a copy above all (Found): one that is there and
			// was not said to be would let the copy take its note away, and the first delete the bytes. It is asked before the
			// folders, as the first moves its files from there into its own: one moved meanwhile is found in the one or the other.
			// Whether they are there is asked last: a folder that goes away in between has then said nothing
			[[nodiscard]] bool IsLeftBehind(const std::string& Key) const override
			{
				const auto MayBeIn = [&](const FileSystem::path& Folder)
				{
					std::error_code Problem; // another than "there is none" is no answer
					return FileSystem::status(PathOfFile(Folder, Key), Problem).type() != FileSystem::file_type::not_found;
				};
				return MayBeIn(Root) || std::ranges::any_of(EarlierFolders, MayBeIn) || !AreEarlierThere();
			}
			// From a folder of before it gets a second name here, or a copy where a disk has no second names.
			bool TakeHome(const std::string& Key) override
			{
				const FileSystem::path Where = Found(Key);
				const FileSystem::path Path = PathOfFile(Home, Key);
				std::error_code Problem;
				if (Where == Path || (bSharedIsOurs && Where == PathOfFile(Root, Key))) // the latter: somebody reads it, and it is moved the next time
				{
					return FileSystem::exists(Path, Problem);
				}
				FileSystem::create_directories(Path.parent_path(), Problem);
				FileSystem::create_hard_link(Where, Path, Problem);
				if (Problem) // untested (always so): a copy only takes more room
				{
					CopyToDisk(Where, Path); // untested: a disk whose files have one name each
				}
				return true;
			}
			[[nodiscard]] std::string HomeName() const override
			{ // a copy says whose files are here: it inherits from the database it came from that they are all home
				return EarlierFolders.empty() ? PlaceName() : PlaceName() + " " + Home.filename().string();
			}
			[[nodiscard]] std::vector<std::string> KeysWritten(FTime After, FTime Before, size_t Most) const override;
			void ClearHalfCopies(FTime Before) override;

		private:
			// Goes through the files in this database's own folder, until `Look` says that it is enough. The shared folder of
			// before is never gone through: what is there may be another database's.
			void EachOfOwn(const std::function<bool(const FileSystem::directory_entry& File, const std::string& Name)>& Look) const;
		};

		// When a file was written last, by the clock of the computer.
		IFileStore::FTime LastWritten(const FileSystem::directory_entry& File)
		{
			std::error_code Problem;
			return std::chrono::time_point_cast<IFileStore::FTime::duration>(std::chrono::clock_cast<std::chrono::system_clock>(File.last_write_time(Problem)));
		}

		void FFolderStore::EachOfOwn(const std::function<bool(const FileSystem::directory_entry&, const std::string&)>& Look) const
		{
			std::error_code Problem;
			if (Home == Root)
			{
				return;
			}
			for (FileSystem::recursive_directory_iterator One(Home, FileSystem::directory_options::skip_permission_denied, Problem), End; One != End; One.increment(Problem))
			{
				if (One->is_regular_file(Problem) && !Look(*One, Utf8Of(One->path().filename())))
				{
					return;
				}
			}
		}

		// Files of this database's own folder last written in that time.
		std::vector<std::string> FFolderStore::KeysWritten(FTime After, FTime Before, size_t Most) const
		{
			std::vector<std::string> Out;
			EachOfOwn([&](const FileSystem::directory_entry& File, const std::string& Name)
			{
				if (IsFileKey(Name) && LastWritten(File) >= After && LastWritten(File) < Before)
				{
					Out.push_back(Name);
				}
				return Out.size() < Most;
			});
			return Out;
		}

		// speed: all names in the folder are read once more a day
		void FFolderStore::ClearHalfCopies(FTime Before)
		{
			std::vector<FileSystem::path> Old;
			EachOfOwn([&](const FileSystem::directory_entry& File, const std::string& Name)
			{
				if (IsHalfCopy(Name) && LastWritten(File) < Before)
				{
					Old.push_back(File.path());
				}
				return true;
			});
			for (const FileSystem::path& One : Old)
			{
				std::error_code Ignored; // one still open stays until the next time
				FileSystem::remove(One, Ignored);
			}
		}

	} // namespace

	std::shared_ptr<IPlaceNotes> NotesInFolder(const std::string& Folder)
	{
		return std::make_shared<FFolderNotes>(Folder);
	}

	std::shared_ptr<IFileStore> OpenFolderStore(const std::string& Folder, const std::string& Own, const std::vector<std::string>& Before, const std::function<bool()>& LetsGo)
	{
		return std::make_shared<FFolderStore>(Folder, Own, Before, LetsGo);
	}

	std::shared_ptr<IFileStore> OpenDatabaseFiles(const std::string& Folder)
	{
		return OpenMarkedFiles(NotesInFolder(Folder), [Around = std::string(Folder)](const std::string& Own, const std::vector<std::string>& Before)
		{ return OpenFolderStore(Around, Own, Before); });
	}

} // namespace Strata::Core

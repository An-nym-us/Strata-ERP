// Files beside databases, and backups (DatabaseFiles.h). miniz reads and writes the zip.
#include "Strata/Sdk.h"
#include "databases/DatabaseFiles.h"

#include "basics/OpenFile.h"
#include "basics/OutsideJson.h"
#include "basics/Text.h"
#include "records/Files.h"
#include "server/ServerReply.h"

#include <miniz.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Databases
{

	namespace
	{
		namespace FileSystem = std::filesystem;

		constexpr const char* ManifestName = "manifest.json";
		constexpr const char* DumpName = "records.dump";
		constexpr const char* FilesName = "filestore/";
		constexpr const char* MarkName = "database"; // the file in a database's folder that says whose it is (FileFolder.cpp)
		constexpr int Layout = 1;                    // of a backup; one with a higher number is of a later Strata

		// The files below a folder, as "filestore/" names them; none when there is no such folder.
		std::vector<std::string> NamesBelow(const FileSystem::path& Folder)
		{
			std::vector<std::string> Out;
			std::error_code None;
			if (!FileSystem::is_directory(Folder, None))
			{
				return Out;
			}
			for (const FileSystem::directory_entry& One : FileSystem::recursive_directory_iterator(Folder))
			{
				const std::string Name = Core::Utf8Of(One.path().lexically_relative(Folder).generic_wstring());
				// A link is none of Strata's: followed, it would bring a file from anywhere on the computer into a backup.
				if (FileSystem::is_regular_file(One.symlink_status()) && IsFilePlace(Name))
				{
					Out.push_back(Name);
				}
			}
			std::ranges::stable_sort(Out); // untested (always so): Windows lists a folder in this order already; Linux does not
			return Out;
		}

		class FZipWriter
		{
		public:
			explicit FZipWriter(const FileSystem::path& To)
				: File(Core::OpenFile(To, "wb"))
			{
				Check(File && mz_zip_writer_init_cfile(&Zip, File.get(), MZ_ZIP_FLAG_WRITE_ZIP64) == MZ_TRUE);
			}
			~FZipWriter()
			{
				mz_zip_writer_end(&Zip); // untested (always so): frees memory only
			}
			FZipWriter(const FZipWriter&) = delete;
			FZipWriter& operator=(const FZipWriter&) = delete;
			FZipWriter(FZipWriter&&) = delete;
			FZipWriter& operator=(FZipWriter&&) = delete;

			void AddText(const std::string& Name, const std::string& Text)
			{
				Check(mz_zip_writer_add_mem(&Zip, Name.c_str(), Text.data(), Text.size(), MZ_BEST_SPEED) == MZ_TRUE);
			}
			// As it is: what is in it is compressed already, or a picture. miniz refuses a file that is longer than `Size` by now,
			// but never looks into one that was empty, and takes a disk that fails, and a file cut short, for its end: a backup with
			// that in it would look whole.
			void AddFile(const std::string& Name, const FileSystem::path& Path, uint64_t Size)
			{
				const Core::FOpenFile From = Core::OpenFile(Path, "rb");
				Check(From && mz_zip_writer_add_cfile(&Zip, Name.c_str(), From.get(), Size, nullptr, nullptr, 0, MZ_NO_COMPRESSION, nullptr, 0, nullptr, 0) == MZ_TRUE);
				mz_zip_archive_file_stat Written{};
				Check(mz_zip_reader_file_stat(&Zip, mz_zip_reader_get_num_files(&Zip) - 1, &Written) == MZ_TRUE); // untested: what was just added is there
				const bool bGrewFromNothing = Size == 0 && std::fgetc(From.get()) != EOF;
				if (bGrewFromNothing || std::ferror(From.get()) != 0 || Written.m_uncomp_size != Size) // untested (without ferror): a disk that fails cannot be brought about, and gives fewer bytes as well
				{
					throw FError("the backup was not made: " + Name + " could not be read to its end (" + std::to_string(Written.m_uncomp_size) + " of " + std::to_string(Size) + " bytes)");
				}
			}
			void Finish()
			{
				Check(mz_zip_writer_finalize_archive(&Zip) == MZ_TRUE && Core::OnDisk(File.get()));
			}

		private:
			void Check(bool bWent)
			{
				if (!bWent)
				{
					throw FError(std::string("the backup could not be written (is the disk full?): ") + mz_zip_get_error_string(mz_zip_peek_last_error(&Zip)));
				}
			}
			mz_zip_archive Zip{};
			Core::FOpenFile File;
		};

		class FZipReader
		{
		public:
			struct FOne
			{
				mz_uint Index = 0;
				std::string Name;
				uint64_t Size = 0;
			};

			explicit FZipReader(const FileSystem::path& From)
				: File(Core::OpenFile(From, "rb"))
			{
				if (!File || (mz_zip_reader_init_cfile(&Zip, File.get(), FileSystem::file_size(From), 0) == 0))
				{
					throw FError("this file is no backup of a database: it is not a zip, or not all of it arrived");
				}
				for (mz_uint Index = 0; Index < mz_zip_reader_get_num_files(&Zip); ++Index)
				{
					mz_zip_archive_file_stat Stat;
					if (mz_zip_reader_file_stat(&Zip, Index, &Stat) == 0) // untested: miniz reads the whole list when it opens the zip
					{
						throw FError("this backup is damaged: its list of contents cannot be read");
					}
					Held.push_back({.Index = Index, .Name = &Stat.m_filename[0], .Size = Stat.m_uncomp_size});
				}
			}
			~FZipReader()
			{
				mz_zip_reader_end(&Zip); // untested (always so): frees memory only
			}
			FZipReader(const FZipReader&) = delete;
			FZipReader& operator=(const FZipReader&) = delete;
			FZipReader(FZipReader&&) = delete;
			FZipReader& operator=(FZipReader&&) = delete;

			[[nodiscard]] const std::vector<FOne>& All() const noexcept
			{
				return Held;
			}
			[[nodiscard]] const FOne& Named(const std::string& Name) const
			{
				const auto Found = std::ranges::find(Held, Name, &FOne::Name);
				if (Found == Held.end())
				{
					throw FError("this file is no backup of a Strata database: there is no " + Name + " in it");
				}
				return *Found;
			}
			std::string Text(const FOne& One)
			{
				constexpr uint64_t Most = uint64_t{64} * 1024;
				std::string Out(static_cast<size_t>(std::min(One.Size, Most)), '\0');
				// untested (without "One.Size > Most"): miniz refuses too small a buffer as well
				if (One.Size > Most || (mz_zip_reader_extract_to_mem(&Zip, One.Index, Out.data(), Out.size(), 0) == 0))
				{
					throw FError("this backup is damaged: " + One.Name + " cannot be read");
				}
				return Out;
			}
			// miniz checks the sum the list says, and the length of what was compressed. Asked here again, of what is on the disk:
			// nothing that is short may pass for whole.
			void Extract(const FOne& One, const FileSystem::path& To)
			{
				const Core::FOpenFile Into = Core::OpenFile(To, "wb");
				if (!Into || (mz_zip_reader_extract_to_cfile(&Zip, One.Index, Into.get(), 0) == 0) || !Core::OnDisk(Into.get())) // untested (OnDisk): a full disk
				{
					throw FError("this backup is damaged, or the disk is full: " + One.Name + " could not be taken out of it");
				}
				if (std::ferror(File.get()) != 0 || FileSystem::file_size(To) != One.Size) // untested (always so): miniz refuses each it is known to come from
				{
					throw FError("this backup is damaged: " + One.Name + " is not all in it");
				}
			}

		private:
			mz_zip_archive Zip{};
			Core::FOpenFile File;
			std::vector<FOne> Held{};
		};

		// That the backup is one this Strata can read.
		void CheckManifest(const std::string& Text)
		{
			// fuzzed: Request (ReadOutsideJson, as for every request: no deeper than it allows, read in time that grows with the length)
			const Server::FJson Said = Core::ReadOutsideJson(Text); // not a body: the backup's own list
			const bool bRead = Said.contains("strata_backup") && Said["strata_backup"].is_number_integer();
			if (!bRead || Said["strata_backup"] != Layout)
			{
				throw FError(bRead ? "this backup was made by a later Strata than this one" : "this file is no backup of a Strata database");
			}
		}
	} // namespace

	std::string PasswordFileLine(const std::string& Password)
	{
		std::string Line = "*:*:*:*:";
		for (const char Letter : Password)
		{
			if (Letter == '\n' || Letter == '\r')
			{
				throw FError("a database password with a line break cannot be given to pg_dump and pg_restore");
			}
			Line += Letter == ':' || Letter == '\\' ? std::string{'\\', Letter} : std::string{Letter};
		}
		return Line + "\n";
	}

	bool IsFilePlace(const std::string& Name)
	{
		if (Name.starts_with('/') || Name.ends_with('/') || Strata::HasPart(Name, "//") || std::ranges::any_of(Name, Ascii::IsSpace))
		{ // Split() passes over parts with nothing in them, and takes away the spaces around them
			return false;
		}
		std::vector<std::string> Parts = Core::Split(Name, '/');
		if (!Parts.empty() && Core::IsDatabaseId(Parts.front()))
		{
			Parts.erase(Parts.begin());
			if (Parts.size() == 1 && Parts.front() == MarkName)
			{
				return true;
			}
		}
		return Parts.size() == 2 && Core::IsFileKey(Parts.at(1)) && Parts.at(1).starts_with(Parts.at(0)) && Parts.at(0).size() == 2;
	}

	bool LinkFile(const FileSystem::path& File, const FileSystem::path& Name) noexcept
	{
		std::error_code Problem;
		FileSystem::create_hard_link(File, Name, Problem);
		return !Problem;
	}

	void BringFiles(const FileSystem::path& From, const FileSystem::path& To, const FTellProgress& Tell, const FLinkFile& Link)
	{
		for (const std::string& Name : NamesBelow(From))
		{
			Tell(0, 0);
			const FileSystem::path Old = From / Core::PathFrom(Name);
			const FileSystem::path New = To / Core::PathFrom(Name);
			std::error_code Problem;
			FileSystem::create_directories(New.parent_path());
			const bool bDone = Link(Old, New) || (FileSystem::exists(New) && (FileSystem::equivalent(Old, New, Problem) || FileSystem::file_size(Old, Problem) == FileSystem::file_size(New)));
			if (!bDone && FileSystem::exists(Old)) // untested (without "FileSystem::exists(Old)"): one that went meanwhile belonged to a record that was deleted
			{
				Core::CopyToDisk(Old, New);
			}
		}
	}

	void FoldersToDisk(const FileSystem::path& Folder)
	{
		bool bDone = Core::NamedOnDisk(Folder);
		for (const FileSystem::directory_entry& One : FileSystem::recursive_directory_iterator(Folder))
		{
			bDone = bDone && (!One.is_directory() || Core::NamedOnDisk(One.path())); // untested: only a power cut on Linux shows what was not on the disk yet
		}
		if (!bDone)
		{
			// Which folder of this computer it is, is for the log alone (463).
			std::cerr << "strata: not all files in " << Core::Utf8Of(Folder) << " could be written to the disk\n"; // untested: as above
			throw FError("the files of the new database could not all be written to the disk of the server");      // untested: as above
		}
	}

	namespace
	{
		// The files that go into a backup, each once: a copy of a database may have one both in its own folder and in that of the
		// database it came from. The larger is taken: the other may be half brought over.
		std::vector<std::string> NamesOnce(const FileSystem::path& Folder)
		{
			std::map<std::string, std::string> Kept; // by the key; a mark by its whole name
			for (const std::string& Name : NamesBelow(Folder))
			{
				const std::string Key = Name.substr(Name.rfind('/') + 1);
				const auto [Found, bNew] = Kept.emplace(Key == MarkName ? Name : Key, Name);
				if (!bNew && FileSystem::file_size(Folder / Core::PathFrom(Name)) > FileSystem::file_size(Folder / Core::PathFrom(Found->second)))
				{
					Found->second = Name;
				}
			}
			std::vector<std::string> Out;
			Out.reserve(Kept.size());
			for (const auto& [Key, Name] : Kept)
			{
				Out.push_back(Name);
			}
			return Out;
		}
	} // namespace

	void WriteBackup(const FileSystem::path& To, const FBackupOf& What, const FTellProgress& Tell)
	{
		struct FHeldFile
		{
			std::string Name;
			FileSystem::path Path;
			uint64_t Size = 0;
		};
		std::vector<FHeldFile> All = {{.Name = DumpName, .Path = What.Dump}};
		for (const std::string& Name : What.Files.empty() ? std::vector<std::string>() : NamesOnce(What.Files))
		{
			All.push_back({.Name = FilesName + Name, .Path = What.Files / Core::PathFrom(Name)});
		}
		uint64_t Of = 0;
		uint64_t Done = 0;
		for (FHeldFile& One : All)
		{
			One.Size = FileSystem::file_size(One.Path);
			Of += One.Size;
		}
		FZipWriter Zip(To);
		Zip.AddText(ManifestName, Server::FJson{{"strata_backup", Layout}, {"database", What.Database}, {"made", What.Made}, {"files", !What.Files.empty()}}.dump(2));
		for (const FHeldFile& One : All)
		{
			Tell(Done, Of);
			Zip.AddFile(One.Name, One.Path, One.Size);
			Done += One.Size;
		}
		Zip.Finish();
	}

	void RefuseWithoutRoom(const FileSystem::path& Folder, uint64_t Wanted, double Share)
	{
		const FileSystem::space_info Disk = FileSystem::space(Folder);
		if (static_cast<double>(Disk.available) < static_cast<double>(Wanted) + (Share * static_cast<double>(Disk.capacity))) // untested (< as <=): a disk with exactly that room
		{
			throw FError("there is no room on the server for what is in this backup: some of the disk has to stay free");
		}
	}

	// A backup can be anybody's file. Only the names IsFilePlace() knows are written, and only below `Files`.
	void ReadBackup(const FileSystem::path& From, const FileSystem::path& Dump, const FileSystem::path& Files, bool bCopy, const FTellProgress& Tell, double Share)
	{
		FZipReader Zip(From);
		CheckManifest(Zip.Text(Zip.Named(ManifestName)));
		std::vector<std::pair<const FZipReader::FOne*, FileSystem::path>> Wanted = {{&Zip.Named(DumpName), Dump}};
		uint64_t Of = 0;
		uint64_t Done = 0;
		const std::string Before = FilesName;
		for (const FZipReader::FOne& One : Zip.All())
		{
			const std::string Name = One.Name.starts_with(Before) ? One.Name.substr(Before.size()) : "";
			const bool bMark = Name.ends_with(std::string("/") + MarkName);
			// review: that this one test of a name from a backup made outside is enough on Windows and Linux: odd names, the same twice, marks
			if (IsFilePlace(Name) && (bCopy || !bMark))
			{
				Wanted.emplace_back(&One, Files / Core::PathFrom(Name));
			}
		}
		// The sizes the zip says: an entry that turns out longer or shorter is refused (Extract). Added so that
		// sizes made up to wrap round past 2^64 count as more than any disk holds (S18). How many entries there are is bounded
		// by the file itself: each takes 46 bytes and its name in the zip's list, which miniz reads whole.
		for (const auto& [One, Path] : Wanted)
		{
			Of = One->Size > std::numeric_limits<uint64_t>::max() - Of ? std::numeric_limits<uint64_t>::max() : Of + One->Size;
		}
		RefuseWithoutRoom(Dump.parent_path(), Of, Share);
		for (const auto& [One, Path] : Wanted)
		{
			Tell(Done, Of);
			FileSystem::create_directories(Path.parent_path());
			Zip.Extract(*One, Path);
			Done += One->Size;
		}
	}

} // namespace Strata::Databases

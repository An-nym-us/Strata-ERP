// Files beside databases, and backups (DatabaseFiles.h). miniz reads and writes the zip.
#include "databases/DatabaseFiles.h"

#include "basics/OpenFile.h"
#include "basics/OutsideJson.h"
#include "basics/Text.h"
#include "records/Files.h"
#include "server/ServerReply.h"
#include "Strata/Sdk.h"

#include <miniz.h>

#include <algorithm>
#include <limits>
#include <memory>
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
				if (One.is_regular_file() && IsFilePlace(Name))
				{
					Out.push_back(Name);
				}
			}
			std::ranges::sort(Out); // untested (always so): Windows lists a folder in this order already; Linux does not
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

			void AddText(const std::string& Name, const std::string& Text)
			{
				Check(mz_zip_writer_add_mem(&Zip, Name.c_str(), Text.data(), Text.size(), MZ_BEST_SPEED) == MZ_TRUE);
			}
			// As it is: what is in it is compressed already, or a picture.
			void AddFile(const std::string& Name, const FileSystem::path& Path, uint64_t Size)
			{
				const Core::FOpenFile From = Core::OpenFile(Path, "rb");
				Check(From && mz_zip_writer_add_cfile(&Zip, Name.c_str(), From.get(), Size, nullptr, nullptr, 0, MZ_NO_COMPRESSION, nullptr, 0, nullptr, 0) == MZ_TRUE);
			}
			void Finish()
			{
				Check(mz_zip_writer_finalize_archive(&Zip) == MZ_TRUE && std::fflush(File.get()) == 0);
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
				if (!File || !mz_zip_reader_init_cfile(&Zip, File.get(), FileSystem::file_size(From), 0))
				{
					throw FError("this file is no backup of a database: it is not a zip, or not all of it arrived");
				}
				for (mz_uint Index = 0; Index < mz_zip_reader_get_num_files(&Zip); ++Index)
				{
					mz_zip_archive_file_stat Stat;
					if (!mz_zip_reader_file_stat(&Zip, Index, &Stat)) // untested: miniz reads the whole list when it opens the zip
					{
						throw FError("this backup is damaged: its list of contents cannot be read");
					}
					Held.push_back({Index, Stat.m_filename, Stat.m_uncomp_size});
				}
			}
			~FZipReader()
			{
				mz_zip_reader_end(&Zip); // untested (always so): frees memory only
			}
			FZipReader(const FZipReader&) = delete;
			FZipReader& operator=(const FZipReader&) = delete;

			const std::vector<FOne>& All() const
			{
				return Held;
			}
			const FOne& Named(const std::string& Name) const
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
				constexpr uint64_t Most = uint64_t(64) * 1024;
				std::string Out(static_cast<size_t>(std::min(One.Size, Most)), '\0');
				// untested (without "One.Size > Most"): miniz refuses too small a buffer as well
				if (One.Size > Most || !mz_zip_reader_extract_to_mem(&Zip, One.Index, Out.data(), Out.size(), 0))
				{
					throw FError("this backup is damaged: " + One.Name + " cannot be read");
				}
				return Out;
			}
			// miniz checks that a file is as long and has the sum the list says.
			void Extract(const FOne& One, const FileSystem::path& To)
			{
				const Core::FOpenFile Into = Core::OpenFile(To, "wb");
				if (!Into || !mz_zip_reader_extract_to_cfile(&Zip, One.Index, Into.get(), 0) || std::fflush(Into.get()) != 0) // untested (fflush): a full disk
				{
					throw FError("this backup is damaged, or the disk is full: " + One.Name + " could not be taken out of it");
				}
			}

		private:
			mz_zip_archive Zip{};
			Core::FOpenFile File;
			std::vector<FOne> Held;
		};

		// That the backup is one this Strata can read.
		void CheckManifest(const std::string& Text)
		{
			// fuzzed: Request (ReadOutsideJson, as for every request: no deeper than it allows, read in time that grows with the length)
			const Server::FJson Said = Core::ReadOutsideJson(Text);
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
		if (Name.starts_with('/') || Name.ends_with('/') || Name.find("//") != std::string::npos || std::ranges::any_of(Name, [](unsigned char Letter)
		{ return std::isspace(Letter); }))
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
		return Parts.size() == 2 && Core::IsFileKey(Parts[1]) && Parts[1].starts_with(Parts[0]) && Parts[0].size() == 2;
	}

	void BringFiles(const FileSystem::path& From, const FileSystem::path& To, const FTellProgress& Tell)
	{
		for (const std::string& Name : NamesBelow(From))
		{
			Tell(0, 0);
			const FileSystem::path Old = From / Core::PathFrom(Name), New = To / Core::PathFrom(Name);
			std::error_code Problem;
			FileSystem::create_directories(New.parent_path());
			FileSystem::create_hard_link(Old, New, Problem);
			// untested: one that went meanwhile belonged to a record that was deleted; a disk whose files have one name each
			if (Problem && FileSystem::exists(Old) && !FileSystem::exists(New))
			{
				FileSystem::copy_file(Old, New); // untested: as above
			}
		}
	}

	void WriteBackup(const FileSystem::path& To, const FBackupOf& What, const FTellProgress& Tell)
	{
		std::vector<std::pair<std::string, FileSystem::path>> All = {{DumpName, What.Dump}};
		for (const std::string& Name : What.Files.empty() ? std::vector<std::string>() : NamesBelow(What.Files))
		{
			All.emplace_back(FilesName + Name, What.Files / Core::PathFrom(Name));
		}
		std::vector<uint64_t> Sizes;
		uint64_t Of = 0, Done = 0;
		for (const auto& [Name, Path] : All)
		{
			Sizes.push_back(FileSystem::file_size(Path));
			Of += Sizes.back();
		}
		FZipWriter Zip(To);
		Zip.AddText(ManifestName, Server::FJson{{"strata_backup", Layout}, {"database", What.Database}, {"made", What.Made}, {"files", !What.Files.empty()}}.dump(2));
		for (size_t Index = 0; Index < All.size(); ++Index)
		{
			Tell(Done, Of);
			Zip.AddFile(All[Index].first, All[Index].second, Sizes[Index]);
			Done += Sizes[Index];
		}
		Zip.Finish();
	}

	// review: a backup can be anybody's file. Only the names IsFilePlace() knows are written, and only below `Files`.
	void ReadBackup(const FileSystem::path& From, const FileSystem::path& Dump, const FileSystem::path& Files, bool bCopy, const FTellProgress& Tell)
	{
		FZipReader Zip(From);
		CheckManifest(Zip.Text(Zip.Named(ManifestName)));
		std::vector<std::pair<const FZipReader::FOne*, FileSystem::path>> Wanted = {{&Zip.Named(DumpName), Dump}};
		uint64_t Of = 0, Done = 0;
		const std::string Before = FilesName;
		for (const FZipReader::FOne& One : Zip.All())
		{
			const std::string Name = One.Name.starts_with(Before) ? One.Name.substr(Before.size()) : "";
			const bool bMark = Name.ends_with(std::string("/") + MarkName);
			if (IsFilePlace(Name) && (bCopy || !bMark))
			{
				Wanted.emplace_back(&One, Files / Core::PathFrom(Name));
			}
		}
		// The sizes the zip says: miniz writes no more of an entry than its size, so they are what will be written. Added so that
		// sizes made up to wrap round past 2^64 count as more than any disk holds (S18). How many entries there are is bounded
		// by the file itself: each takes 46 bytes and its name in the zip's list, which miniz reads whole.
		for (const auto& [One, Path] : Wanted)
		{
			// untested: sizes that add up past 2^64 need ZIP64 entries made by hand
			Of = One->Size > std::numeric_limits<uint64_t>::max() - Of ? std::numeric_limits<uint64_t>::max() : Of + One->Size;
		}
		if (Of > FileSystem::space(Dump.parent_path()).available) // untested: a backup bigger than the room left on the server
		{
			throw FError("there is no room on the server for what is in this backup");
		}
		for (const auto& [One, Path] : Wanted)
		{
			Tell(Done, Of);
			FileSystem::create_directories(Path.parent_path());
			Zip.Extract(*One, Path);
			Done += One->Size;
		}
	}

} // namespace Strata::Databases

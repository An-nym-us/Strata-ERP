// A folder of app libraries of its own for one test, empty at first and looked through by the runtime: a library put there is
// mounted when the runtime looks again (Host::LookAgain).
#pragma once

#include "Harness.h"

#include <filesystem>
#include <string>

struct FFolder
{
	std::filesystem::path Path;
	FFolder() noexcept(false)
		: Path(OwnTempPath("live"))
	{
		std::filesystem::create_directories(Path);
		FStrings Errors;
		Strata::Host::MountDir(Path.string(), Errors);
	}
	~FFolder()
	{ // what is loaded cannot be deleted on Windows: the rest goes
		TakeDown("removing a folder of apps", [this]
		{
			std::error_code FileError;
			for (const std::filesystem::directory_entry& Entry : std::filesystem::directory_iterator(Path, FileError))
			{
				std::filesystem::remove(Entry.path(), FileError);
			}
			std::filesystem::remove(Path, FileError);
		});
	}
	FFolder(const FFolder&) = delete;
	FFolder& operator=(const FFolder&) = delete;
	FFolder(FFolder&&) = delete;
	FFolder& operator=(FFolder&&) = delete;
	void Put(const std::string& Name, const std::u8string& As = u8"") const
	{
		std::filesystem::path Into = As.empty() ? std::filesystem::path(Name) : std::filesystem::path(As);
		Into += STRATA_LIB_EXT;
		std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / (Name + STRATA_LIB_EXT), Path / Into);
	}
};

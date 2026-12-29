// A folder of its own for the key secrets are sealed with, for tests of what a server does with and without its key file.
#pragma once

#include <basics/Secrets.h>
#include <basics/WithoutThrowing.h>

#include <chrono>
#include <filesystem>
#include <string>

// A folder for the key file, gone with the test; the key is one of this process alone again after it.
struct FKeyFolder
{
	std::filesystem::path Path;
	explicit FKeyFolder(const char* Name)
		: Path(std::filesystem::temp_directory_path() / ("strata-key-" + std::string(Name) + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
	{
		Strata::Core::SetSecretsFolder(Path.string());
	}
	~FKeyFolder()
	{
		Strata::Core::WithoutThrowing("giving the key's folder back", []
		{ Strata::Core::SetSecretsFolder(""); });
		Strata::Core::WithoutThrowing("deleting the key's folder", [this]
		{
			std::error_code Ignored;
			std::filesystem::remove_all(Path, Ignored);
		});
	}
	FKeyFolder(const FKeyFolder&) = delete;
	FKeyFolder(FKeyFolder&&) = delete;
	FKeyFolder& operator=(const FKeyFolder&) = delete;
	FKeyFolder& operator=(FKeyFolder&&) = delete;
	[[nodiscard]] std::filesystem::path File() const
	{
		return Path / "secrets.key";
	}
};

// Files and folders others may write to, and links to folders, made for tests as each system has them.
#pragma once

#include "Harness.h"
#include "basics/ChildProcess.h"
#include "basics/Text.h"

#include <filesystem>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <sddl.h>

// Gives a file or folder this access list and no other, in Windows' own writing of one.
inline void SetAccessList(const std::filesystem::path& Path, const std::wstring& List)
{
	PSECURITY_DESCRIPTOR Descriptor = nullptr;
	CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(List.c_str(), SDDL_REVISION_1, &Descriptor, nullptr));
	CHECK(SetFileSecurityW(Path.c_str(), DACL_SECURITY_INFORMATION, Descriptor));
	LocalFree(Descriptor);
}

// Windows' own program for access rights; the words after it.
inline void RunIcacls(const FStrings& Words)
{
	const std::filesystem::path Icacls = Strata::Core::PathFrom(Strata::Core::EnvironmentValue("SystemRoot")) / "System32" / "icacls.exe";
	CHECK_EQ(Strata::Core::RunToEnd(Icacls, Words, {}, "", []() noexcept
	{ return true; })
	             .Code,
	         0);
}
#endif

// Lets everybody on the computer write to a file or folder, and not to what is in it.
inline void OpenToAll(const std::filesystem::path& Path)
{
#ifdef _WIN32
	RunIcacls({Strata::Core::Utf8Of(Path), "/grant", "*S-1-1-0:(M,DC)"});
#else
	std::filesystem::permissions(Path, std::filesystem::perms::others_write | std::filesystem::perms::group_write, std::filesystem::perm_options::add);
#endif
}

// Takes that away again.
inline void CloseToOthers(const std::filesystem::path& Path)
{
#ifdef _WIN32
	RunIcacls({Strata::Core::Utf8Of(Path), "/remove:g", "*S-1-1-0"});
#else
	std::filesystem::permissions(Path, std::filesystem::perms::others_write | std::filesystem::perms::group_write, std::filesystem::perm_options::remove);
#endif
}

// Makes links to folders, each {where it leads, the link}, in their order. On Windows junctions, which need no right of their own to make.
inline void LinkFolders(const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& Links)
{
#ifdef _WIN32
	std::string Lines;
	for (const auto& [To, Link] : Links)
	{
		Lines += "mklink /J \"" + Strata::Core::Utf8Of(Link) + "\" \"" + Strata::Core::Utf8Of(To) + "\"\r\n";
	}
	const std::filesystem::path Shell = Strata::Core::PathFrom(Strata::Core::EnvironmentValue("SystemRoot")) / "System32" / "cmd.exe";
	Strata::Core::RunToEnd(Shell, {}, {}, Lines + "exit\r\n", []() noexcept
	{ return true; });
	for (const auto& [To, Link] : Links)
	{
		CHECK(std::filesystem::symlink_status(Link).type() == std::filesystem::file_type::junction);
	}
#else
	for (const auto& [To, Link] : Links)
	{
		std::filesystem::create_directory_symlink(To, Link);
	}
#endif
}
inline void LinkFolder(const std::filesystem::path& To, const std::filesystem::path& Link)
{
	LinkFolders({{To, Link}});
}

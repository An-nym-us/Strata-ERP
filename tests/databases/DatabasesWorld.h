// What the tests of many databases share: the program they start servers with, and the words for it.
#pragma once

#include "Harness.h"
#include "basics/ChildProcess.h"
#include "basics/Text.h"

#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// The folder with strata itself and the apps, beside this program.
inline std::filesystem::path BuiltFolder()
{
	return Strata::Core::OwnProgram().parent_path();
}
inline std::filesystem::path StrataProgram()
{
	return BuiltFolder() / ("strata" + Strata::Core::OwnProgram().extension().string());
}

// The folder with PostgreSQL's own programs: the one the tests are told, or the first of PATH that has them.
inline std::string PostgresFolder()
{
	using namespace Strata::Core;
	if (const std::string Root = EnvironmentValue("STRATA_PG_ROOT"); !Root.empty())
	{
		return Utf8Of(PathFrom(Root) / "bin");
	}
	const std::filesystem::path Program = "pg_dump" + Utf8Of(OwnProgram().extension());
	const std::vector<std::string> Folders = Split(EnvironmentValue("PATH"), OwnProgram().has_extension() ? ';' : ':');
	const auto Found = std::ranges::find_if(Folders, [&](const std::string& One)
	{ return !One.empty() && std::filesystem::exists(PathFrom(One) / Program); });
	return Found == Folders.end() ? std::string() : *Found;
}

// The tests' PostgreSQL as settings: "host" and its value, and so on. The password stays in the environment.
inline std::vector<std::pair<std::string, std::string>> PostgresParts()
{
	std::vector<std::pair<std::string, std::string>> Out;
	std::istringstream Parts(Program().Postgres);
	for (std::string Part; Parts >> Part;)
	{
		Out.emplace_back(Part.substr(0, Part.find('=')), Part.substr(Part.find('=') + 1));
	}
	return Out;
}

// What strata is started with for one database, its files and keys below `Files`. `User`: in place of the tests' own.
inline FStrings WordsFor(const std::string& Command, const std::string& Database, const std::filesystem::path& Files, const std::string& User = "")
{
	using Strata::Core::Utf8Of;
	FStrings Words = {Command, Utf8Of(BuiltFolder() / "apps"), "--apps-trust-folder", "--allow-unsafe-start", "--jobs", "0", "--data-dir", Utf8Of(Files), "--secrets", Utf8Of(Files)};
	for (const auto& [Name, Value] : PostgresParts())
	{
		if (Name != "dbname" && Name != "password")
		{
			Words.insert(Words.end(), {"--db_" + Name, Name == "user" && !User.empty() ? User : Value});
		}
	}
	Words.insert(Words.end(), {"--database", Database});
	if (Command == "serve")
	{
		Words.emplace_back("--behind-front-door");
	}
	return Words;
}

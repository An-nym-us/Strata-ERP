// strata new: writes the files of a new app, ready to build.
#include "commands/Commands.h"
#include "Strata/Sdk.h"

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

namespace Strata::Commands
{

	namespace
	{
		std::string ReplaceAll(std::string Text, const std::string& From, const std::string& To)
		{
			for (size_t FoundAt = 0; (FoundAt = Text.find(From, FoundAt)) != std::string::npos; FoundAt += To.size())
			{
				Text.replace(FoundAt, From.size(), To);
			}
			return Text;
		}

		constexpr std::string_view AppJsonTemplate = R"({
  "name": "@NAME@",
  "version": "1.0",
  "summary": "What this app does",
  "depends": [],
  "data": []
}
)";

		constexpr std::string_view CMakeTemplate = R"(cmake_minimum_required(VERSION 3.20)
if(NOT COMMAND strata_add_app) # building this app on its own
  project(strata_app CXX)
  include("${STRATA_ROOT}/cmake/StrataApp.cmake")
endif()
strata_add_app()
)";

		constexpr std::string_view SourceTemplate = R"(#include <Strata/Model.h>

using namespace Strata;

// A model is a class, declared the way Odoo declares one:
//
//   class Item(models.Model):
//       _name = '@NAME@.item'
//       name = fields.Char(required=True)
//       done = fields.Boolean(default=False)
//
// To add fields and methods to a model another app owns, write _inherit instead
// of _name (and list that app in app.json).
struct F@PASCAL@Item : TModel<F@PASCAL@Item>
{
	STRATA_MODEL_CLASS(F@PASCAL@Item)

	static constexpr auto _name = "@NAME@.item";
	static constexpr auto _description = "Item";

	FChar Name = Char("name").Required();
	FBoolean Done = Boolean("done").Default(false);

	// Called as Item.Summary(). Another app can override it: there, an FSuper
	// parameter gives the body Super() to run this version.
	STRATA_METHOD("summary", Summary)
	std::string Summary_Implementation()
{
    return "Item: " + Name;
}
};

STRATA_APP()
{
	App.Register<F@PASCAL@Item>();
}
)";

		// Whether an app can be called this; "stock_levels" is one.
		bool IsAppName(const std::string& Name) noexcept
		{
			bool bOk = !Name.empty() && (std::islower(NumberCutTo<unsigned char>(Name.front())) != 0);
			for (const char Character : Name)
			{
				const auto Letter = NumberCutTo<unsigned char>(Character);
				bOk = bOk && ((std::islower(Letter) != 0) || (std::isdigit(Letter) != 0) || Character == '_');
			}
			return bOk;
		}

		// The app is "stock_levels"; its namespace and source file are "StockLevels".
		std::string PascalOf(const std::string& Name)
		{
			std::string Pascal;
			bool bStartOfWord = true;
			for (const char Character : Name)
			{
				if (Character == '_')
				{
					bStartOfWord = true;
					continue;
				}
				Pascal += bStartOfWord ? NumberCutTo<char>(std::toupper(NumberCutTo<unsigned char>(Character))) : Character;
				bStartOfWord = false;
			}
			return Pascal;
		}
	} // namespace

	int NewApp(const FArguments& Args)
	{
		if (Args.empty())
		{
			return Usage();
		}
		const std::string& Name = Args.front();
		if (!IsAppName(Name))
		{
			std::cerr << "app names use lowercase letters, digits and '_', and start with a letter\n";
			return 1;
		}
		FileSystem::path const FolderPath = Args.size() > 1 ? FileSystem::path(Args.at(1)) : FileSystem::path("apps") / Name;
		std::error_code FileError;
		if (FileSystem::exists(FolderPath, FileError) && !FileSystem::is_empty(FolderPath, FileError))
		{
			std::cerr << FolderPath.string() << " already exists and is not empty\n";
			return 1;
		}
		const std::string Pascal = PascalOf(Name);
		FileSystem::create_directories(FolderPath, FileError);
		const std::string Source = ReplaceAll(ReplaceAll(std::string(SourceTemplate), "@NAME@", Name), "@PASCAL@", Pascal);
		if (FileError || !WriteFile(FolderPath / "app.json", ReplaceAll(std::string(AppJsonTemplate), "@NAME@", Name)) || !WriteFile(FolderPath / "CMakeLists.txt", std::string(CMakeTemplate)) ||
		    !WriteFile(FolderPath / (Pascal + ".cpp"), Source))
		{
			std::cerr << "could not write to " << FolderPath.string() << "\n";
			return 1;
		}
		std::cout << "created app '" << Name << "' in " << FolderPath.string() << "\n"
				  << "  app.json        name, version, the apps it depends on, and its data files\n"
				  << "  " << Pascal << ".cpp   models, fields and methods\n"
				  << "Inside the Strata tree it is built with everything else. To build it on its own, with any compiler:\n"
				  << "  cmake -S " << FolderPath.string() << " -B <build folder> -DSTRATA_ROOT=<strata folder>\n";
		return 0;
	}

} // namespace Strata::Commands

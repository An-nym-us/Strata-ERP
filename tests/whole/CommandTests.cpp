// strata itself, started as a person starts it: the commands that need no database of their own.
#include "AccessRights.h"
#include "Harness.h"
#include "Strata/Abi.h"
#include "basics/ChildProcess.h"
#include "basics/Text.h"
#include "databases/DatabasesWorld.h"

#include "basics/Crypto.h"
#include "basics/OwnAccount.h"
#include "basics/Version.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>

using namespace Strata;

namespace
{
	Core::FProgramResult RunStrata(const FStrings& Words, const std::string& Typed = "")
	{
		return Core::RunToEnd(StrataProgram(), Words, {}, Typed, []() noexcept
		{ return true; });
	}
	bool Says(const Core::FProgramResult& Result, const std::string& Text)
	{
		return std::ranges::any_of(Result.Lines, [&](const std::string& Line) noexcept
		{ return Has(Line, Text); });
	}
	std::string ReadTextFile(const std::filesystem::path& Path)
	{
		std::ifstream In(Path, std::ios::binary);
		return {std::istreambuf_iterator<char>(In), {}};
	}
	void WriteTextFile(const std::filesystem::path& Path, const std::string& Text)
	{
		std::ofstream Out(Path, std::ios::binary);
		Out << Text;
	}
	std::string BuiltApps()
	{
		return Core::Utf8Of(BuiltFolder() / "apps");
	}

	// A server's settings and its apps folder with one app in it. No database answers where they say: a server ends after its apps
	// are mounted.
	struct FAllowedServer
	{
		std::filesystem::path Path = OwnTempPath("allowed"), Library = Path / "apps" / (std::string("contacts") + STRATA_LIB_EXT), List = Path / "apps.allowed";
		std::string File = Core::Utf8Of(Path / "strata.conf");
		FAllowedServer() noexcept(false)
		{
			std::filesystem::create_directories(Path / "apps");
			std::filesystem::copy_file(std::filesystem::path(STRATA_APPS_DIR) / Library.filename(), Library);
			WriteTextFile(Path / "strata.conf", "[options]\naddons_path = apps\ndb_host = 127.0.0.1\ndb_port = 1\ndb_name = nowhere\n");
		}
		~FAllowedServer()
		{
			DropFolder(Path);
		}
		FAllowedServer(const FAllowedServer&) = delete;
		FAllowedServer& operator=(const FAllowedServer&) = delete;
		FAllowedServer(FAllowedServer&&) = delete;
		FAllowedServer& operator=(FAllowedServer&&) = delete;
	};

	void WholeCommandTestsEach()
	{
		Run("commands: an app's texts are gathered and its models described without a database anywhere", []
		{
			const std::filesystem::path App = OwnTempPath("gather") / "contacts";
			std::filesystem::create_directories(App);
			std::ofstream(App / "app.json") << R"({"name": "contacts"})";
			std::string Long(20000, 'a'); // however long, and however many quotes
			for (int Nth = 0; Nth < 5000; ++Nth)
			{
				Long += R"(\"b\\)";
			}
			WriteTextFile(App / "Long.cpp", "#define LOCTEXT(Key, Text) Key, \"none\"\n#define LOCTEXT_NAMESPACE \"cont\\\"acts\"\nLOCTEXT( \"Long\" ,\n\"" + Long + "\" )\n"
			                                                                                                                                                         "LOCTEXT(\"NoEnd\", \"left\", 1) LOCTEXT(\"NoComma\" \"left\") LOCTEXT(\"NoText\", left)\n"
			                                                                                                                                                         "NSLOCTEXT(\"other\", \"Own\", \"kept\") LOCTEXT(\"Open\", \"left");
			CHECK_EQ(RunStrata({"gather", Core::Utf8Of(App), BuiltApps(), "--apps-trust-folder"}).Code, 0);
			const std::string Gathered = ReadTextFile(App / "i18n" / "contacts.pot");
			CHECK(Has(Gathered, "msgctxt \"cont\\\"acts,Long\"\nmsgid \"" + Long + "\"") && Has(Gathered, "msgctxt \"other,Own\"\nmsgid \"kept\""));
			CHECK(!Has(Gathered, "\"left\"") && !Has(Gathered, "\"none\""));
			std::filesystem::remove_all(App.parent_path());
			const Core::FProgramResult Described = RunStrata({"describe", BuiltApps(), "contacts", "--apps-trust-folder"});
			CHECK(Described.Code == 0 && Says(Described, "res.partner"));
		});
		Run("commands: a new app is begun with its files under its own name, never over what is there and never under a name no app has", []
		{
			const std::filesystem::path Folder = OwnTempPath("new_app");
			const auto New = [&](const char* Name)
			{ return RunStrata({"new", Name, Core::Utf8Of(Folder / "app")}); };
			for (const char* Name : {"", "Stock", "9lives", "_stock", "stock-levels", "stock levels"})
			{
				const Core::FProgramResult Refused = New(Name);
				CHECK(Refused.Code == 1 && Says(Refused, "app names use lowercase letters"));
			}
			CHECK(!std::filesystem::exists(Folder));
			CHECK_EQ(New("stock_levels2").Code, 0);
			CHECK(Has(ReadTextFile(Folder / "app" / "app.json"), R"("name": "stock_levels2")"));
			CHECK(Has(ReadTextFile(Folder / "app" / "CMakeLists.txt"), "strata_add_app()"));
			const std::string Source = ReadTextFile(Folder / "app" / "StockLevels2.cpp");
			CHECK(Has(Source, "struct FStockLevels2Item : TModel<FStockLevels2Item>") && Has(Source, "_name = \"stock_levels2.item\"") && !Has(Source, "@"));
			const Core::FProgramResult Again = New("other");
			CHECK(Again.Code == 1 && Says(Again, "already exists and is not empty"));
			CHECK_EQ(ReadTextFile(Folder / "app" / "StockLevels2.cpp"), Source);
			std::filesystem::remove_all(Folder);
		});
		Run("commands: strata says which version it is, and which apps it runs", []
		{
			const std::string Said = "strata " + std::string(Core::StrataVersion) + " (apps built for interface " + std::to_string(STRATA_ABI_OLDEST) + " to " + std::to_string(STRATA_ABI_VERSION) + ")";
			for (const char* Word : {"--version", "version"})
			{
				const Core::FProgramResult Result = RunStrata({Word});
				CHECK(Result.Code == 0 && Result.Lines == FStrings{Said});
			}
		});
		Run("commands: apps check says of each app that stays behind what is the matter, and fails only when it does not run", []
		{
			const std::filesystem::path Folder = OwnTempPath("behind_apps");
			const auto CheckWith = [&](const std::string& Fixture)
			{
				std::filesystem::remove_all(Folder);
				std::filesystem::create_directories(Folder);
				for (const std::string App : {"contacts", "mail"}) // contacts needs mail
				{
					std::filesystem::copy_file(std::filesystem::path(STRATA_APPS_DIR) / (App + STRATA_LIB_EXT), Folder / (App + STRATA_LIB_EXT));
				}
				if (!Fixture.empty())
				{
					std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / (Fixture + STRATA_LIB_EXT), Folder / (Fixture + STRATA_LIB_EXT));
				}
				return RunStrata({"apps", "check", Core::Utf8Of(Folder), "--apps-trust-folder"});
			};
			const Core::FProgramResult Fine = CheckWith("");
			CHECK(Fine.Code == 0 && Says(Fine, "no problems"));
			const Core::FProgramResult Major = CheckWith("stalemajor");
			CHECK(Major.Code == 1 && Says(Major, "app 'stalemajor' was built against contacts 0.9") && !Says(Major, "no problems"));
			const Core::FProgramResult Newer = CheckWith("needsnewer");
			CHECK(Newer.Code == 1 && Says(Newer, "app 'needsnewer' needs contacts 1.5 or newer, below 2.0"));
			const Core::FProgramResult Oldest = CheckWith("oldabi");
			CHECK(Oldest.Code == 1 && Says(Oldest, "it has to be rebuilt for this one"));
			const Core::FProgramResult Headers = CheckWith("staleheaders");
			CHECK(Headers.Code == 0 && Says(Headers, "they run for now, and may misbehave") && Says(Headers, "app 'staleheaders' was built against contacts 1.0"));
			for (const auto& Released : std::filesystem::directory_iterator(STRATA_SOURCE_DIR "/tests/released"))
			{
				CHECK_EQ(CheckWith("released-" + Released.path().filename().string()).Code, 0); // built for an interface that is still taken
			}
			std::filesystem::remove_all(Folder);
		});
		Run("commands: apps check fails when the apps folder cannot be mounted", []
		{
			const std::filesystem::path Missing = OwnTempPath("missing_apps");
			const Core::FProgramResult Result = RunStrata({"apps", "check", Core::Utf8Of(Missing)});
			CHECK(Result.Code != 0);
			CHECK(!Says(Result, "no problems"));
			CHECK(Says(Result, "not mounted"));
		});
		Run("commands: gather leaves language files alone when a code folder cannot be read", []
		{
			const std::filesystem::path App = OwnTempPath("gather_missing") / "contacts";
			std::filesystem::create_directories(App / "i18n");
			WriteTextFile(App / "app.json", R"({"name": "contacts"})");
			const std::filesystem::path NotAFolder = App.parent_path() / "not_a_folder";
			WriteTextFile(NotAFolder, "not a folder");
			const std::string Po = "# keep me\nmsgctxt \"contacts,Kept\"\nmsgid \"Kept text\"\nmsgstr \"Texte garde\"\n";
			for (const std::filesystem::path& CodeFolder : {App.parent_path() / "no_such_code", NotAFolder})
			{
				WriteTextFile(App / "i18n" / "fr.po", Po);
				std::filesystem::remove(App / "i18n" / "contacts.pot");
				const Core::FProgramResult Result = RunStrata({"gather", Core::Utf8Of(App), BuiltApps(), Core::Utf8Of(CodeFolder), "--apps-trust-folder"});
				CHECK(Result.Code != 0);
				CHECK(Says(Result, "cannot read the code folder"));
				CHECK_EQ(ReadTextFile(App / "i18n" / "fr.po"), Po);
				CHECK(!std::filesystem::exists(App / "i18n" / "contacts.pot"));
			}
			std::filesystem::remove_all(App.parent_path());
		});
		Run("commands: gather fails when it cannot write a language file", []
		{
			const std::filesystem::path App = OwnTempPath("gather_write") / "contacts";
			std::filesystem::create_directories(App / "i18n" / "fr.po");
			WriteTextFile(App / "app.json", R"({"name": "contacts"})");
			const Core::FProgramResult Result = RunStrata({"gather", Core::Utf8Of(App), BuiltApps(), "--apps-trust-folder"});
			CHECK(Result.Code != 0);
			CHECK(Says(Result, "could not write to"));
			CHECK(std::filesystem::is_directory(App / "i18n" / "fr.po"));
			std::filesystem::remove_all(App.parent_path());
		});
		Run("commands: gather keeps translator comments, flags, previous texts and obsolete entries", []
		{
			const std::filesystem::path App = OwnTempPath("gather_po") / "contacts";
			std::filesystem::create_directories(App / "i18n");
			WriteTextFile(App / "app.json", R"({"name": "contacts", "summary": "Contact details"})");
			const std::string Po =
				"# French texts for the test\n"
				"msgid \"\"\n"
				"msgstr \"\"\n"
				"\"Language: fr\\n\"\n"
				"\"Content-Type: text/plain; charset=UTF-8\\n\"\n"
				"\n"
				"# Translator note about this summary\n"
				"#: old_place.cpp:1\n"
				"#, fuzzy\n"
				"#| msgid \"Earlier summary\"\n"
				"msgctxt \"app.contacts,summary\"\n"
				"msgid \"Contact details\"\n"
				"msgstr \"Details du contact\"\n"
				"\n"
				"# Translator note on removed text\n"
				"#, fuzzy\n"
				"#| msgid \"Before\"\n"
				"msgctxt \"app.contacts,removed\"\n"
				"msgid \"Removed text\"\n"
				"msgstr \"Texte retire\"\n"
				"\n"
				"#~ #, fuzzy\n"
				"#~ msgid \"Ancient\"\n"
				"#~ msgstr \"Ancien\"\n";
			WriteTextFile(App / "i18n" / "fr.po", Po);
			const Core::FProgramResult First = RunStrata({"gather", Core::Utf8Of(App), BuiltApps(), "--apps-trust-folder"});
			CHECK_EQ(First.Code, 0);
			const std::string After = ReadTextFile(App / "i18n" / "fr.po");
			CHECK(Has(After, "# French texts for the test"));
			CHECK(Has(After, "Language: fr\\n"));
			CHECK(Has(After, "#: app.json"));
			CHECK(!Has(After, "#: old_place.cpp"));
			CHECK(Has(After, "msgstr \"Details du contact\""));
			const size_t Kept = After.find("msgctxt \"app.contacts,summary\"");
			CHECK(Kept != std::string::npos);
			if (Kept != std::string::npos)
			{
				const std::string Block = After.substr(After.rfind("\n\n", Kept), Kept - After.rfind("\n\n", Kept));
				CHECK(Has(Block, "# Translator note about this summary"));
				CHECK(Has(Block, "#, fuzzy"));
				CHECK(Has(Block, "#| msgid \"Earlier summary\""));
			}
			CHECK(!Has(After, "\nmsgctxt \"app.contacts,removed\""));
			CHECK(Has(After, "#~ # Translator note on removed text"));
			CHECK(Has(After, "#~ #, fuzzy"));
			CHECK(Has(After, "#~ #| msgid \"Before\""));
			CHECK(Has(After, "#~ msgctxt \"app.contacts,removed\""));
			CHECK(Has(After, "#~ msgstr \"Texte retire\""));
			CHECK(Has(After, "#~ #, fuzzy\n#~ msgid \"Ancient\""));
			CHECK(Has(After, "#~ msgstr \"Ancien\""));
			const Core::FProgramResult Second = RunStrata({"gather", Core::Utf8Of(App), BuiltApps(), "--apps-trust-folder"});
			CHECK_EQ(Second.Code, 0);
			CHECK_EQ(ReadTextFile(App / "i18n" / "fr.po"), After);
			std::filesystem::remove_all(App.parent_path());
		});
		Run("commands: a server is not started without a database, and says what is missing", []
		{
			for (const FStrings& Words : {FStrings{"serve", BuiltApps(), "--allow-unsafe-start"}, FStrings{"serve", BuiltApps(), "--allow-unsafe-start", "--db", "memory"}})
			{
				const Core::FProgramResult Result = RunStrata(Words); // nothing in the environment names one: the tests have names of their own for it
				CHECK(Result.Code == 1 && Says(Result, "no PostgreSQL database is named"));
			}
			CHECK_EQ(RunStrata({"serve", BuiltApps(), "--in-memory"}).Code, 2);
		});
		Run("commands: a server loads the libraries `strata apps allow` listed after a yes, and no other (465)", []
		{
			const FAllowedServer Own;
			const Core::FProgramResult None = RunStrata({"serve", "-c", Own.File, "--allow-unsafe-start"});
			CHECK(None.Code == 1 && Says(None, "not mounted: ") && Says(None, "there is no list of the libraries"));
			CHECK_EQ(std::ranges::count_if(None.Lines, [&](const std::string& Line)
			{ return Has(Line, "strata apps allow \"") && Has(Line, "-c \"" + Own.File + "\""); }),
			         1); // whole, and once
			for (const char* Typed : {"no", "", "yes, but"})
			{
				const Core::FProgramResult Refused = RunStrata({"apps", "allow", "-c", Own.File}, Typed);
				CHECK(Refused.Code == 1 && Says(Refused, "NEW ") && Says(Refused, "nothing is written") && !std::filesystem::exists(Own.List));
			}
			const Core::FProgramResult Allowed = RunStrata({"apps", "allow", "-c", Own.File}, " Yes ");
			CHECK(Allowed.Code == 0 && Has(ReadTextFile(Own.List), "  " + Own.Library.filename().string()) && !std::filesystem::exists(Core::PathFrom(Core::Utf8Of(Own.List) + ".new")));
			const Core::FProgramResult Again = RunStrata({"apps", "allow", "-c", Own.File});
			CHECK(Again.Code == 0 && Says(Again, "as before ") && Says(Again, "stays as it is"));
			const Core::FProgramResult Served = RunStrata({"serve", "-c", Own.File, "--allow-unsafe-start"});
			CHECK(Served.Code == 1 && !Says(Served, "not mounted: ") && !Says(Served, "strata apps allow") && Says(Served, "could not open the database"));
			// Another file under the same name.
			std::ofstream(Own.Library, std::ios::app) << "x";
			CHECK(Says(RunStrata({"serve", "-c", Own.File, "--allow-unsafe-start"}), "its bytes are not the ones"));
			CHECK(Says(RunStrata({"apps", "allow", "-c", Own.File}, "yes"), "CHANGED "));
			CHECK(!Says(RunStrata({"serve", "-c", Own.File, "--allow-unsafe-start"}), "not mounted: "));
		});
		Run("commands: list, describe, gather and apps check load what the list allows, and without one nothing until the folder is trusted by name", []
		{
			const FAllowedServer Own;
			std::filesystem::remove(Own.Library);
			std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / (std::string("grown-1.0") + STRATA_LIB_EXT), Own.Library); // an app that needs no other
			const std::string Folder = Core::Utf8Of(Own.Path / "apps");
			const std::string Source = Core::Utf8Of(Own.Path / "grown");
			std::filesystem::create_directories(Own.Path / "grown");
			WriteTextFile(Own.Path / "grown" / "app.json", R"({"name": "grown"})");
			const FStrings Checked = {"apps", "check", Folder};
			for (const FStrings& Words : {FStrings{"list", Folder}, FStrings{"describe", Folder, "grown"}, FStrings{"gather", Source, Folder}, Checked})
			{
				const auto With = [&](const FStrings& More)
				{
					FStrings All = Words;
					All.insert(All.end(), More.begin(), More.end());
					return RunStrata(All);
				};
				const Core::FProgramResult Alone = With({});
				CHECK(Alone.Code == 1 && Says(Alone, "there is no list of the libraries"));
				CHECK_EQ(With({"--apps-trust-folder"}).Code, 0);
			}
			CHECK_EQ(RunStrata({"apps", "allow", Folder, "--apps-allowed", Core::Utf8Of(Own.Path / "mine")}, "yes").Code, 0);
			for (const FStrings& Words : {FStrings{"list", Folder}, FStrings{"describe", Folder, "grown"}, FStrings{"gather", Source, Folder}, Checked})
			{
				FStrings All = Words;
				All.insert(All.end(), {"--apps-allowed", Core::Utf8Of(Own.Path / "mine")});
				CHECK_EQ(RunStrata(All).Code, 0);
			}
			CHECK(Says(RunStrata({"list", Folder, "--apps-allowed", Core::Utf8Of(Own.Path / "mine")}), "grown "));
			CHECK_EQ(RunStrata({"list", "-c", Own.File}).Code, 1); // the settings name the folder, and their list is none
			CHECK_EQ(RunStrata({"list"}).Code, 2);
			CHECK_EQ(RunStrata({"list", Folder, "more"}).Code, 2);
			CHECK_EQ(RunStrata({"describe", Folder}).Code, 2);
			CHECK_EQ(RunStrata({"apps", "check", Folder, "--off"}).Code, 2);
			CHECK_EQ(RunStrata({"apps", "check", Folder, "--other", "x"}).Code, 2);
		});
		Run("commands: apps allow takes the files named, or those a list of hashes has, and keeps the rest of the list", []
		{
			const FAllowedServer Own;
			const std::string Folder = Core::Utf8Of(Own.Path / "apps");
			const std::string Name = Own.Library.filename().string();
			const std::string Other = std::string("other") + STRATA_LIB_EXT;
			const auto Allow = [&](const FStrings& More, const std::string& Typed = "")
			{
				FStrings All = {"apps", "allow", "-c", Own.File};
				All.insert(All.end(), More.begin(), More.end());
				return RunStrata(All, Typed);
			};
			std::filesystem::copy_file(Own.Library, Own.Path / "apps" / Other);
			const Core::FProgramResult One = Allow({"--library", Name});
			CHECK(One.Code == 0 && Says(One, "NOT ALLOWED ") && Has(ReadTextFile(Own.List), "  " + Name) && !Has(ReadTextFile(Own.List), Other));
			const std::string Before = ReadTextFile(Own.List);
			const std::string Hash = Core::Crypto::Sha256Hex(ReadTextFile(Own.Library));
			const Core::FProgramResult Missing = Allow({"--library", Other + ",none.so"});
			CHECK(Missing.Code == 1 && Says(Missing, "none.so is in none of the apps folders") && ReadTextFile(Own.List) == Before);
			// By its path as well, and not by one that leads elsewhere, though the name is there (984).
			CHECK_EQ(Allow({"--library", Core::Utf8Of(Own.Library)}).Code, 0);
			CHECK_EQ(Allow({"--library", Core::Utf8Of(Own.Path / "apps" / ".." / "apps" / Name)}).Code, 0);
			CHECK_EQ(ReadTextFile(Own.List), Before);
			for (const std::filesystem::path& Elsewhere : {Own.Path / Name, Own.Path / "none" / Name})
			{
				const Core::FProgramResult Refused = Allow({"--library", Core::Utf8Of(Elsewhere)});
				CHECK(Refused.Code == 1 && Says(Refused, "is in none of the apps folders"));
			}
			const std::string Release = Core::Utf8Of(Own.Path / "strata.sha256");
			WriteTextFile(Own.Path / "strata.sha256", std::string(64, 'a') + "  apps/" + Other + "\n");
			const Core::FProgramResult Wrong = Allow({"--from", Release});
			CHECK(Wrong.Code == 1 && Says(Wrong, Other + " has other bytes than") && ReadTextFile(Own.List) == Before);
			WriteTextFile(Own.Path / "strata.sha256", std::string(64, 'a') + "  strata\n" + Hash + " *apps/" + Other + "\n");
			const Core::FProgramResult Released = Allow({"--from", Release});
			CHECK(Released.Code == 0 && Says(Released, "NEW ") && Says(Released, "kept ") && Has(ReadTextFile(Own.List), Name) && Has(ReadTextFile(Own.List), Other));
			CHECK_EQ(Allow({"--from", Release, "--library", Name}).Code, 2);
			CHECK_EQ(Allow({"--library"}).Code, 2);
			// What is gone from a folder that is typed stays; the settings' own folders are all there is.
			std::filesystem::remove(Own.Library);
			const Core::FProgramResult Typed = RunStrata({"apps", "allow", Folder, "-c", Own.File}, "yes");
			CHECK(Typed.Code == 0 && Says(Typed, "kept ") && Has(ReadTextFile(Own.List), Name));
			const Core::FProgramResult Whole = Allow({}, "yes");
			CHECK(Whole.Code == 0 && Says(Whole, "NO MORE ") && !Has(ReadTextFile(Own.List), Name) && Has(ReadTextFile(Own.List), Other));
		});
		Run("commands: apps allow leaves a list as it is when a folder cannot be read or the file is no list", []
		{
			const FAllowedServer Own;
			std::filesystem::remove(Own.Library);
			const std::string List = Core::Utf8Of(Own.Path / "list");
			const std::string Folder = Core::Utf8Of(Own.Path / "apps");
			WriteTextFile(Own.Path / "list", "my own notes\n");
			const Core::FProgramResult NoList = RunStrata({"apps", "allow", Folder, "--apps-allowed", List}, "yes");
			CHECK(NoList.Code == 1 && Says(NoList, "line 1 of the list"));
			CHECK_EQ(ReadTextFile(Own.Path / "list"), "my own notes\n");
			WriteTextFile(Own.Path / "list", "# nothing\n");
			CHECK_EQ(RunStrata({"apps", "allow", Core::Utf8Of(Own.Path / "none"), "--apps-allowed", List}, "yes").Code, 1);
			std::filesystem::create_directories(Own.Path / "apps" / (std::string("folder") + STRATA_LIB_EXT)); // named as a library, and none
			CHECK_EQ(RunStrata({"apps", "allow", Folder, "--apps-allowed", List}, "yes").Code, 1);
			CHECK_EQ(ReadTextFile(Own.Path / "list"), "# nothing\n");
			std::filesystem::remove(Own.Path / "apps" / (std::string("folder") + STRATA_LIB_EXT));
			CHECK(Says(RunStrata({"apps", "allow", Folder, "--apps-allowed", Core::Utf8Of(Own.Path / "no" / "folder")}, "yes"), "could not be written"));
			CHECK_EQ(RunStrata({"apps", "allow"}).Code, 2);
			CHECK_EQ(RunStrata({"apps", "allow", Folder, "more"}).Code, 2);
		});
		Run("commands: a server whose own code an ordinary account could change does not start until that is allowed", []
		{
			const FAllowedServer Own;
			CHECK_EQ(RunStrata({"apps", "allow", "-c", Own.File}, "yes").Code, 0);
			const Core::FProgramResult Refused = RunStrata({"serve", "-c", Own.File});
			CHECK(Refused.Code == 1 && Says(Refused, "THE SERVER DOES NOT START") && Says(Refused, "allow_unsafe_start = True") && !Says(Refused, "could not open the database"));
			CHECK(Says(Refused, "it runs as root or an administrator") ||
			      (Says(Refused, "it can change an apps folder: ") && Says(Refused, "it can change the settings file: ") && Says(Refused, "it can change the list of allowed libraries: ") &&
			       Says(Refused, "it can change the library of an app: ") && Says(Refused, "it can change this program: ") && Says(Refused, "it can change the folder of this program: ")));
			CHECK(!Says(Refused, "apps_trust_folder") && !Says(Refused, "PostgreSQL's programs"));
			const Core::FProgramResult Trusted = RunStrata({"serve", "-c", Own.File, "--apps-trust-folder"});
			CHECK(Trusted.Code == 1 && Says(Trusted, "every library in its apps folders is loaded, listed or not") && Says(Trusted, "THE SERVER DOES NOT START"));
			const Core::FProgramResult Allowed = RunStrata({"serve", "-c", Own.File, "--allow-unsafe-start"});
			CHECK(Says(Allowed, "WARNING: somebody who should not") && Says(Allowed, "could not open the database"));
			// The programs backups start, and what they are linked with.
			std::filesystem::create_directories(Own.Path / "postgres");
			WriteTextFile(Own.Path / "postgres" / "libpq.so.5", "x");
			WriteTextFile(Own.Path / "postgres" / "LIBSSL.DLL", "x"); // to Windows a library whatever its letters
			const FStrings Many = {"serve", Core::Utf8Of(Own.Path / "apps"), "--db-filter", "%d", "--pg_path", Core::Utf8Of(Own.Path / "postgres")};
			const Core::FProgramResult Backups = RunStrata(Many);
			CHECK(Core::HasFullRights() || (Says(Backups, "PostgreSQL's programs, which backups start: ") && Says(Backups, "libpq.so.5") && Says(Backups, "LIBSSL.DLL")));
			FStrings NoManager = Many;
			NoManager.emplace_back("--no-database-list");
			CHECK(!Says(RunStrata(NoManager), "PostgreSQL's programs"));
		});
		Run("commands: a server of many databases says at its start that there are no backups while nobody named PostgreSQL's programs (468)", []
		{
			const FAllowedServer Own;
			const auto Start = [&](const FStrings& More)
			{
				FStrings Words = {"serve", Core::Utf8Of(Own.Path / "apps"), "--allow-unsafe-start", "--db-filter", "%d", "--db_host", "127.0.0.1", "--db_port", "1"}; // where no database answers: it ends
				Words.insert(Words.end(), More.begin(), More.end());
				return Says(RunStrata(Words), "makes no backups yet");
			};
			CHECK(Start({}));
			CHECK(!Start({"--no-database-list"}));
			CHECK(!Start({"--pg_path", Core::Utf8Of(Own.Path)}));
		});
		Run("commands: one that whoever runs the computer types does nothing where another account could change what it loads, and only then", []
		{
			const FAllowedServer Own;
			CHECK_EQ(RunStrata({"apps", "allow", "-c", Own.File}, "yes").Code, 0);
			const std::string List = ReadTextFile(Own.List);
			const FStrings Password = {"passwd", "admin", "-c", Own.File};
			const FStrings Prepare = {"prepare-database", "-c", Own.File};
			const FStrings Allow = {"apps", "allow", "-c", Own.File};
			const FStrings Check = {"apps", "check", "-c", Own.File};
			for (const FStrings& Words : {Password, Prepare, Check})
			{
				CHECK(!Says(RunStrata(Words), "NOTHING IS DONE")); // its own account may change them all
			}
			CHECK(Says(RunStrata(Password), "could not open the database"));
			for (const std::filesystem::path& Open : {Own.List, Core::PathFrom(Own.File), Own.Library, Own.Path / "apps"})
			{
				OpenToAll(Open);
				for (const FStrings& Words : {Password, Prepare, Allow, Check})
				{
					const Core::FProgramResult Refused = RunStrata(Words, "yes");
					CHECK(Refused.Code == 1 && Says(Refused, "NOTHING IS DONE") && Says(Refused, "an account that is no administrator's can change ") && !Says(Refused, "could not open the database"));
				}
				FStrings Allowed = Password;
				Allowed.emplace_back("--allow-unsafe-start");
				CHECK(Says(RunStrata(Allowed), "WARNING: somebody who should not") && Says(RunStrata(Allowed), "could not open the database"));
				CloseToOthers(Open);
			}
			// Said in the settings file it counts, but not where another account could have written it there.
			WriteTextFile(Own.Path / "strata.conf", ReadTextFile(Own.Path / "strata.conf") + "allow_unsafe_start = True\n");
			OpenToAll(Own.List);
			for (const FStrings& Words : {Password, FStrings{"serve", "-c", Own.File}})
			{
				CHECK(Says(RunStrata(Words), "WARNING: somebody who should not") && Says(RunStrata(Words), "could not open the database"));
				OpenToAll(Own.Path / "strata.conf");
				const Core::FProgramResult Refused = RunStrata(Words);
				CHECK(Refused.Code == 1 && Says(Refused, "ERROR: somebody who should not") && !Says(Refused, "could not open the database"));
				CloseToOthers(Own.Path / "strata.conf");
			}
			CloseToOthers(Own.List);
			CHECK(Says(RunStrata(Password), "could not open the database") && !Says(RunStrata(Password), "NOTHING IS DONE"));
			CHECK_EQ(ReadTextFile(Own.List), List);
		});
		Run("commands: an app is built again by the cmake its build folder names whole, and by no other (468)", []
		{
			const std::filesystem::path Own = OwnTempPath("rebuild");
			std::filesystem::create_directories(Own / "apps");
			const auto Rebuild = [&](const std::string& Cache, const std::string& App)
			{
				WriteTextFile(Own / "CMakeCache.txt", Cache);
				return RunStrata({"apps", "check", Core::Utf8Of(Own / "apps"), "--rebuild", App});
			};
			// strata itself plays cmake: it says how it is used, and ends with 2.
			const Core::FProgramResult Played = Rebuild("//a remark\nOTHER:INTERNAL=x\nCMAKE_COMMAND:INTERNAL=" + Core::Utf8Of(StrataProgram()) + "\n", "sale");
			CHECK(Says(Played, "--target app_sale") && Says(Played, "strata - runtime-composed models") && Says(Played, "the rebuild of 'sale' failed") && Played.Code == 1);
			for (const char* Cache : {"", "CMAKE_COMMAND:INTERNAL=cmake\n", "CMAKE_COMMAND:INTERNAL=\n"})
			{
				CHECK(Says(Rebuild(Cache, "sale"), "is not a CMake build folder"));
			}
			CHECK(Says(Rebuild("CMAKE_COMMAND:INTERNAL=" + Core::Utf8Of(StrataProgram()) + "\n", "sale\" x"), "that is not an app name"));
			std::filesystem::remove_all(Own);
		});
		Run("commands: nothing is built in a folder, nor with a cmake, that another account could change, until that is allowed", []
		{
			const std::filesystem::path Own = OwnTempPath("rebuild");
			const std::filesystem::path Tools = OwnTempPath("tools");
			const std::filesystem::path Tool = Tools / "cmake";
			std::filesystem::create_directories(Own / "apps");
			std::filesystem::create_directories(Tools);
			const FStrings Words = {"apps", "check", "apps", "--rebuild", "sale"};
			const auto Names = [&](const std::filesystem::path& CMake)
			{ WriteTextFile(Own / "CMakeCache.txt", "CMAKE_COMMAND:INTERNAL=" + Core::Utf8Of(CMake) + "\n"); };
			const auto IsRefused = [&](const std::string& What)
			{
				const Core::FProgramResult Refused = RunStrata(Words);
				return Refused.Code == 1 && Says(Refused, "NOTHING IS BUILT") && Says(Refused, "can change " + What) && !Says(Refused, "--target app_sale");
			};
			const std::filesystem::path Before = std::filesystem::current_path();
			std::filesystem::current_path(Own); // the folder the apps folder is in is then not written
			Names(StrataProgram());
			CHECK(Says(RunStrata(Words), "--target app_sale"));
			WriteTextFile(Own / "build.ninja", "x");
			for (const char* File : {"CMakeCache.txt", "build.ninja"})
			{
				OpenToAll(Own / File);
				CHECK(IsRefused("the build folder"));
				FStrings Allowed = Words;
				Allowed.emplace_back("--allow-unsafe-start");
				CHECK(Says(RunStrata(Allowed), "WARNING: somebody who should not") && Says(RunStrata(Allowed), "--target app_sale"));
				CloseToOthers(Own / File);
			}
			// The compiler and whatever else the folder names by a whole path (898), and what they load from beside them.
			for (const char* File : {"compiler", "launcher", "loaded.dll", "remark"})
			{
				WriteTextFile(Tools / File, "x");
			}
			OpenToAll(Tools / "remark"); // what a remark says is no program, nor a computer to look for
			WriteTextFile(Own / "CMakeCache.txt", "//as in X=" + Core::Utf8Of(Tools / "remark") + "\n#X=" + Core::Utf8Of(Tools / "remark") + "\nCMAKE_COMMAND:INTERNAL=" + Core::Utf8Of(StrataProgram()) + "\nCMAKE_CXX_COMPILER:FILEPATH=" + Core::Utf8Of(Tools / "compiler") + "\nCMAKE_CXX_COMPILER_LAUNCHER:STRING=quick;" + Core::Utf8Of(Tools / "launcher") + "\n");
			CHECK(Says(RunStrata(Words), "--target app_sale"));
			for (const auto& [File, What] : {std::pair{"compiler", "what the build folder names"}, std::pair{"launcher", "what the build folder names"}, std::pair{"loaded.dll", "a library of what the build folder names"}})
			{
				OpenToAll(Tools / File);
				CHECK(IsRefused(What));
				CloseToOthers(Tools / File);
			}
			Names(StrataProgram());
			OpenToAll(Tools); // where another account could put a cmake of its own
			CHECK(Says(RunStrata(Words), "--target app_sale"));
			Names(Tool);
			CHECK(IsRefused("the cmake it names"));
			std::filesystem::current_path(Before);
			std::filesystem::remove_all(Own);
			std::filesystem::remove_all(Tools);
		});
#ifdef _WIN32
		Run("commands: strata takes the libraries it needs from beside itself and the system, not from where it is started or PATH (466)", []
		{
			const std::filesystem::path Own = OwnTempPath("alone");
			const std::filesystem::path Alone = Own / "program" / StrataProgram().filename();
			const std::filesystem::path Others = Own / "others";
			std::filesystem::create_directories(Alone.parent_path());
			std::filesystem::create_directories(Others);
			std::filesystem::copy_file(StrataProgram(), Alone);
			for (const auto& Entry : std::filesystem::directory_iterator(BuiltFolder()))
			{
				if (Entry.path().extension() == ".dll")
				{
					std::filesystem::copy_file(Entry.path(), Others / Entry.path().filename());
				}
			}
			const auto Run = [&]
			{ return Core::RunToEnd(Alone, {"config", "a", "b"}, {{"PATH", Core::Utf8Of(Others)}}, "", []() noexcept
			  { return true; })
				  .Code; };
			const std::filesystem::path Before = std::filesystem::current_path();
			std::filesystem::current_path(Others);
			CHECK_EQ(static_cast<uint32_t>(Run()), 0xC0000135U); // Windows: a library was not found
			std::filesystem::current_path(Before);
			for (const auto& Entry : std::filesystem::directory_iterator(Others))
			{
				std::filesystem::rename(Entry.path(), Alone.parent_path() / Entry.path().filename());
			}
			CHECK_EQ(Run(), 2); // all it needs is beside it, as the build puts it there
			CHECK(Becomes([&] { // a program that watches the computer (a virus scanner) may look at the file just then
				std::error_code Failed;
				std::filesystem::remove_all(Own, Failed);
				return !Failed;
			}));
		});
#endif
	}
} // namespace

extern const FArea WholeCommandTests;
constinit const FArea WholeCommandTests("commands", {}, WholeCommandTestsEach);

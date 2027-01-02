// Apps that were built for an earlier Strata, and what they were built on. The app of tests/fixtures/Kept.cpp uses what this Strata
// offers, the one of KeptFiles.cpp brings views and data files. At a release `node tools/interface.mjs --release` keeps both in a
// folder tests/released/<number>, with the headers of that day (headers.tar.gz); run with STRATA_ACCEPT, the tests write there what
// those apps tell of themselves (story.txt, files-story.txt) and every method and field the base app has (promise.txt), and never
// touch an older one's. From then on those apps, built with those headers, have to run with every later Strata as they did then, and
// once more, unchanged, with the headers of the later one.
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "records/Environment.h"

#include <mounting/AppVersions.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	// What tests/fixtures/Kept.cpp tells of itself, a line for each part of its story.
	constexpr std::string_view KeptStory =
		"Ada (kept) in Ghent: 7.000000, then 10.000000, tagged urgent; kept: not that name, still first; finished 1, told 1"
		" | 5 more; more 4, more 2, done 3 of 10.000000, draft 3 of 0.000000, 2 batches, 1 left"
		" | not set, set, somebody, sudo, shipped, defaults"
		" | built 42; kept: not x; kept: that name is taken"
		" | with many pieces large, with none of them 2, under the root 3; revenue 33.000000, then 36.000000, then 6.000000, of 1"
		" | 1 made when ready, first shelf 3.000000 in 2 lines, then 2.000000; kept: one line for a shelf and a lot; had 3, then none, left 1; free 1; numbers 7, 12, next 17, again from 40; in the hall 2; 79f076ab"
		" | stock there, elsewhere not there, its lot there, its color not there; numbers on from 140"
		" | 2 remarks, 1 of them for somebody from outside, 2 for a colleague; its kind has 2 choices, and it is reached through its topic"
		" | published later: only an administrator, working as themselves, has the models of the database changed";

	// Every method and field of the base app's models, in a line each: what an app may name or build on.
	std::string PromiseText(const FEnv& Env)
	{
		std::string Out;
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			for (uint32_t Id = 1; Id < Model->Chains.Num(); ++Id)
			{
				if (Model->Chains.Has(Id))
				{
					Out += "method " + Model->NameText + "." + Core::NameToText(Core::MethodName(Id)) + " takes and gives " + std::to_string(Core::MethodSig(Id)) + "\n";
				}
			}
			for (const Core::FField& Field : Model->Fields)
			{
				Out += "field " + Model->NameText + "." + Core::NameToText(Field.Name) + " of type " + std::to_string(Field.Type) + ((Field.Comodel != 0U) ? " to " + Core::NameToText(Field.Comodel) : "") + "\n";
			}
		}
		return Out;
	}

	// The lines `File` was given when its interface was released. A new one gets `Now`, when asked to.
	std::set<std::string> KeptLines(const std::filesystem::path& File, const std::string& Now)
	{
		if (!std::filesystem::exists(File) && !Core::EnvironmentValue("STRATA_ACCEPT").empty())
		{
			std::ofstream(File, std::ios::binary) << Now;
		}
		std::ifstream In(File);
		std::set<std::string> Lines;
		for (std::string Line; std::getline(In, Line);)
		{
			Lines.insert(Line.substr(0, Line.find('\r')));
		}
		CHECK(!Lines.empty()); // a folder without its texts watches nothing
		return Lines;
	}

	// Every line of an interface's day is still true of this Strata; what came since is no matter.
	void CheckStillSo(const std::filesystem::path& File, const std::string& Now)
	{
		std::istringstream Text(Now);
		std::set<std::string> Is;
		for (std::string Line; std::getline(Text, Line);)
		{
			Is.insert(Line);
		}
		for (const std::string& Line : KeptLines(File, Now))
		{
			if (!Is.contains(Line))
			{
				Fail(File.string().c_str(), 0, "apps in use rely on this, and it is no longer so: " + Line);
			}
		}
	}

	// The app that is kept, from its library `File`, installed in a database of its own. `CheckStory` is given what it tells of itself.
	template <class CheckType>
	void RunKept(const std::string& File, CheckType CheckStory)
	{
		std::string Why;
		CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/" + File + STRATA_LIB_EXT, Why));
		CHECK_EQ(Why, std::string());
		Begin({"kept"});
		auto Handle = Host::NewEnv();
		CheckStory(std::string(FEnv(Handle.get())["kept.order"].CallDynamic("kept_story").AsStr()));
		CHECK_EQ(Host::Translate("fr", "Kept", "Word", "kept"), std::string("gard\303\251"));
		CHECK_EQ(Server::Handle("GET", "/kept/this", "").Body, std::string("kept answers GET /kept/this"));
		CHECK_EQ(Server::Handle("POST", "/keptform", "name=Ann", {{Server::BodyKind, "application/x-www-form-urlencoded"}, {Server::RemoteAddress, "203.0.113.7"}}).Body, std::string("kept hears Ann from somewhere"));
	}

	// The app with the files, from its library `File`: what it tells of what they made is still what `Kept` says.
	void RunKeptFiles(const std::string& File, const std::filesystem::path& Kept)
	{
		std::string Why;
		CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/" + File + STRATA_LIB_EXT, Why));
		CHECK_EQ(Why, std::string());
		Begin({"files"});
		auto Handle = Host::NewEnv();
		CheckStillSo(Kept, std::string(FEnv(Handle.get())["files.shelf"].CallDynamic("files_story").AsStr()));
	}

	void MountingReleasedTestsEach()
	{
		Run("libraries: one of an interface that is taken is read, and none of another, with other structs or another table of functions (407)", []
		{
			const auto Why = [](uint32_t Version, uint64_t Layout, size_t InfoSize)
			{
				st_app_info Info{};
				Info.abi_version = Version;
				Info.layout_hash = Layout;
				Info.struct_size = NumberAs<uint32_t>(InfoSize);
				return Core::WhyUnreadable(Info);
			};
			constexpr uint64_t Ours = STRATA_LAYOUT_HASH;
			constexpr unsigned TableBits = STRATA_LAYOUT_TABLE_BITS;
			constexpr uint64_t OneFunction = uint64_t{sizeof(void*)} << TableBits;
			constexpr size_t TableOfEighteen = offsetof(st_host_api, declared_field);
			constexpr uint64_t SinceEighteen = sizeof(st_host_api) - TableOfEighteen;
			constexpr uint64_t OfEighteen = Ours - (SinceEighteen << TableBits);
			constexpr size_t TableOfNineteen = offsetof(st_host_api, def_class_route);
			constexpr uint64_t SinceNineteen = sizeof(st_host_api) - TableOfNineteen;
			constexpr uint64_t OfNineteen = Ours - (SinceNineteen << TableBits);
			constexpr size_t Size = sizeof(st_app_info);
			CHECK_EQ(Why(19, OfNineteen, Size), std::string());
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours, Size), std::string());
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours, Size - sizeof(void*)), std::string()); // before the last field was added
			const std::string Differs = "its data layout does not match this host (different SDK headers or struct packing settings)";
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours + OneFunction, Size), Differs);
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours + 1, Size), Differs);
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours ^ (uint64_t{1} << (TableBits - 1)), Size), Differs);
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours, Size + 1), Differs);
			// One built while its interface was still being made: another function may stand where this host's stands.
			CHECK_EQ(Why(STRATA_ABI_VERSION, Ours - OneFunction, Size), "it was built with a table of host functions its interface was never released with: it has to be rebuilt");
			CHECK_EQ(Why(STRATA_ABI_VERSION, OfEighteen, Size), "it was built with a table of host functions its interface was never released with: it has to be rebuilt");
			CHECK_EQ(Why(STRATA_ABI_OLDEST, OfEighteen, Size), std::string());
			CHECK_EQ(Why(STRATA_ABI_OLDEST, Ours, Size), "it was built with a table of host functions its interface was never released with: it has to be rebuilt");
			const auto Refused = [](uint32_t Version, const std::string& Then)
			{ return "it was built for Strata interface v" + std::to_string(Version) + ", this host speaks v" + std::to_string(STRATA_ABI_VERSION) + Then; };
			CHECK_EQ(Why(STRATA_ABI_OLDEST - 1, Ours, Size), Refused(STRATA_ABI_OLDEST - 1, ": it has to be rebuilt for this one"));
			CHECK_EQ(Why(STRATA_ABI_VERSION + 1, Ours, Size), Refused(STRATA_ABI_VERSION + 1, ": it needs a newer Strata, or has to be rebuilt for this one"));
		});
		Run("released: the app that is kept at the next release runs, and tells its story", []
		{
			RunKept("kept", [](const std::string& Story)
			{
				CHECK_EQ(Story, std::string(KeptStory));
			});
		});
		const std::filesystem::path Released = STRATA_SOURCE_DIR "/tests/released"; // not there before the first release
		if (!std::filesystem::exists(Released))
		{
			return;
		}
		for (const auto& Folder : std::filesystem::directory_iterator(Released))
		{
			const std::string Number = Folder.path().filename().string();
			const auto CheckStory = [&](const std::string& Story)
			{ CheckStillSo(Folder.path() / "story.txt", Story); };
			const std::string Runs = "released: an app built for interface " + Number + " runs, not built again, as it did then";
			Run(Runs.c_str(), [&]
			{ RunKept("released-" + Number, CheckStory); });
			const std::string Again = "released: an app written for interface " + Number + " builds unchanged with today's headers, and then runs as it did";
			Run(Again.c_str(), [&]
			{ RunKept("now-" + Number, CheckStory); });
			const std::string Files = "released: the views and data files of an app built for interface " + Number + " are read as they were then";
			Run(Files.c_str(), [&]
			{ RunKeptFiles("released-files-" + Number, Folder.path() / "files-story.txt"); });
			const std::string FilesAgain = "released: an app with views and data files written for interface " + Number + " builds unchanged with today's headers, and they are read as they were then";
			Run(FilesAgain.c_str(), [&]
			{ RunKeptFiles("now-files-" + Number, Folder.path() / "files-story.txt"); });
			const std::string There = "released: what apps built for interface " + Number + " build on is still there";
			Run(There.c_str(), [&]
			{
				Begin({});
				auto Handle = Host::NewEnv();
				CheckStillSo(Folder.path() / "promise.txt", PromiseText(FEnv(Handle.get())));
			});
		}
	}
} // namespace

extern const FArea MountingReleasedTests;
constinit const FArea MountingReleasedTests("released", {}, MountingReleasedTestsEach);

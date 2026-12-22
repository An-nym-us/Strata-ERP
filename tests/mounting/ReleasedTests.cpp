// Apps that were built for an earlier Strata, and what they were built on. Each interface that was released
// has a folder tests/released/<number> with an app (App.cpp), the headers of its day (headers.tar.gz), what
// that app tells of itself (story.txt) and every method and field the base app had (promise.txt). The app is
// built with those headers and has to run with this Strata as it did then. `node tools/interface.mjs --release` makes
// the folder; run with STRATA_ACCEPT the tests write the two texts of a new one, and never touch an older one's.
#include "Harness.h"

#include <mounting/AppVersions.h>

#include <filesystem>

using namespace Strata;

namespace
{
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
				Out += "field " + Model->NameText + "." + Core::NameToText(Field.Name) + " of type " + std::to_string(Field.Type) + (Field.Comodel ? " to " + Core::NameToText(Field.Comodel) : "") + "\n";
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
			if (!Is.count(Line))
			{
				Fail(File.string().c_str(), 0, "apps in use rely on this, and it is no longer so: " + Line);
			}
		}
	}
} // namespace

static const FArea GArea("released", {}, []
{
	Run("libraries: one of an earlier interface is read, and one whose structs differ, or that knows more than this host, is not", []
	{
		const auto Why = [](uint32_t Version, uint64_t Layout, size_t InfoSize)
		{
			st_app_info Info{};
			Info.abi_version = Version;
			Info.layout_hash = Layout;
			Info.struct_size = static_cast<uint32_t>(InfoSize);
			return Core::WhyUnreadable(Info);
		};
		constexpr uint64_t Ours = STRATA_LAYOUT_HASH, OneFunction = uint64_t{sizeof(void*)} << STRATA_LAYOUT_TABLE_BITS;
		constexpr size_t Size = sizeof(st_app_info);
		CHECK_EQ(Why(STRATA_ABI_VERSION, Ours, Size), std::string());
		CHECK_EQ(Why(STRATA_ABI_OLDEST, Ours - OneFunction, Size - sizeof(void*)), std::string()); // before the last function and the last field were added
		const std::string Differs = "its data layout does not match this host (different SDK headers or struct packing settings)";
		CHECK_EQ(Why(STRATA_ABI_VERSION, Ours + OneFunction, Size), Differs);
		CHECK_EQ(Why(STRATA_ABI_VERSION, Ours + 1, Size), Differs);
		CHECK_EQ(Why(STRATA_ABI_VERSION, Ours ^ (uint64_t{1} << (STRATA_LAYOUT_TABLE_BITS - 1)), Size), Differs);
		CHECK_EQ(Why(STRATA_ABI_VERSION, Ours, Size + 1), Differs);
		CHECK(Has(Why(STRATA_ABI_OLDEST - 1, Ours, Size), "it is stale, rebuild it"));
		CHECK(Has(Why(STRATA_ABI_VERSION + 1, Ours, Size), "it needs a newer Strata"));
	});
	Run("released: a stored total of other records goes on in an app built for interface 16, the administrator is warned, and an app of today is refused for it", []
	{
		std::string Why;
		CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/released-16" STRATA_LIB_EXT, Why));
		const std::string Storage = GPostgres.empty() ? std::string("memory:released") : FreshSchema("released");
		const auto Opens = [&]
		{
			Host::Close(Why);
			Why.clear();
			return Host::Open(Storage, Why);
		};
		const auto Found = [&](const std::string& Where)
		{
			std::vector<Host::FAppProblem> Out;
			CHECK(Host::CheckApps(Where, Out, Why));
			return Out;
		};
		const auto IsWarnedOf = [](const Host::FAppProblem& One)
		{
			return One.Kind == Host::FAppProblem::Warning && One.App == "kept" && Has(One.Text, "field 'res.partner.kept_revenue' is stored and worked out from 'kept_order_ids.total'") && Has(One.Text, "SumOf(\"kept_order_ids\", \"total\")");
		};
		CHECK(Opens() && Install({"kept"}));
		CHECK(Opens()); // as after an update: it was installed before
		const std::vector<Host::FAppProblem> InUse = Found("");
		CHECK(InUse.size() == 1 && IsWarnedOf(InUse[0]));
		CHECK(!Install({"trg58"}, &Why) && Has(Why, "'t.bad.total' is stored and worked out from 'child_ids.weight'")); // the older app beside it excuses nothing
		// An app that was fine when it was installed and is built anew with such a total: the check says what the start will.
		CHECK(Host::Close(Why));
		Core::MakeStore(Storage)->SaveApps({"base", "kept", "trg58"});
		const std::vector<Host::FAppProblem> Shut = Found(Storage);
		CHECK(Shut.size() == 1 && Shut[0].Kind == Host::FAppProblem::Error && Has(Shut[0].Text, "'t.bad.total' is stored and worked out"));
		CHECK(!Opens() && Has(Why, "'t.bad.total' is stored and worked out"));
		FStrings Changed;
		CHECK(Host::ChooseForApp(Storage, "trg58", "off", Changed, Why));
		const std::vector<Host::FAppProblem> Without = Found(Storage);
		CHECK(Without.size() == 2 && Without[0].Kind == Host::FAppProblem::Note && IsWarnedOf(Without[1]));
		CHECK(Opens());
	});
	for (const auto& Folder : std::filesystem::directory_iterator(STRATA_SOURCE_DIR "/tests/released"))
	{
		const std::string Number = Folder.path().filename().string();
		const std::string Runs = "released: an app built for interface " + Number + " runs, not built again, as it did then";
		Run(Runs.c_str(), [&]
		{
			std::string Why;
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/released-" + Number + STRATA_LIB_EXT, Why));
			CHECK_EQ(Why, std::string());
			Begin({"kept"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CheckStillSo(Folder.path() / "story.txt", std::string(Env["kept.order"].CallDynamic("kept_story").AsStr()));
			CHECK_EQ(Host::Translate("fr", "Kept", "Word", "kept"), std::string("gard\303\251"));
			if (std::stoi(Number) >= 17) // the first whose apps answer paths themselves
			{
				CHECK_EQ(Server::Handle("GET", "/kept/this", "").Body, std::string("kept answers GET /kept/this"));
			}
		});
		const std::string There = "released: what apps built for interface " + Number + " build on is still there";
		Run(There.c_str(), [&]
		{
			Begin({});
			auto Handle = Host::NewEnv();
			CheckStillSo(Folder.path() / "promise.txt", PromiseText(FEnv(Handle.get())));
		});
	}
});

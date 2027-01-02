// The process as a whole: it starts with the base app mounted, and works with one database at a time.
#include "mounting/Runtime.h"
#include "Strata/Sdk.h"
#include "base/BaseApp.h"
#include "basics/AppHandles.h"
#include "basics/HeldSecrets.h"
#include "basics/MemoryLimits.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "mounting/AppOrder.h"
#include "mounting/Apps.h"
#include "mounting/LibraryKeys.h"
#include "mounting/OpenDefinition.h"
#include "records/Database.h"
#include "records/Files.h"

#include <Strata/Host.h>

#include <atomic>
#include <mutex>

#include <pugixml.hpp>

#include <memory>
#include <string>
#include <utility>

// Written by the build (strata_pack_files): the files apps/base/app.json lists, its pictures, and its words in other languages.
void StrataBaseFiles(::Strata::FApp& App);

STRATA_KEEPS

namespace Strata::Core
{

	namespace
	{
		// The functions an app calls in the host. No part of the runtime: libraries stay loaded when it is gone, and what they still
		// end then may ask for a text or a sum.
		constinit st_host_api GHostApi{};
	} // namespace

	FRuntime::FRuntime(st_host_api& Functions)
	{
		// XML is read and made in memory that is on the account of the work, as all other. pugixml may be thrown at from there.
		pugi::set_memory_management_functions(&::operator new, &::operator delete);
		FillAppApi(Functions);
		FillEnvApi(Functions);
		FillDeclaredApi(Functions);
		FillClassesApi(Functions);

		Strata::GApi = &Functions;
		const FMethodsDeclaredHere Here;
		FAppDef& Base = Apps.AddBase();
		const FOpenDefinition Open(Base, FOpenDefinition::EAsked::Code);
		DefineBaseApp(Base);
		DefineBaseModels(Base);
		Strata::FApp BaseApp(AppSide<st_appdef>(&Base));
		StrataBaseFiles(BaseApp);
		BindKeysOf(&Functions, "this program"); // its own, and those of the apps built into it
		Base.UnknownCalls = CallsNobodyDeclared(Here);
		for (const FAppDef::FFile& Table : Base.Texts)
		{
			Translations().Add(Table.Name, Table.Bytes);
		}
	}

	const st_host_api& FRuntime::AppApi() noexcept
	{
		return GHostApi;
	}

	FRuntime::~FRuntime()
	{
		Database.reset();
		// Mounted libraries are deliberately left loaded until the process exits.
	}

	namespace
	{
		// What the program works with, made when it is first asked for: some commands never do.
		struct FMade
		{
			std::once_flag Once{};
			std::unique_ptr<FRuntime> Runtime{};
			FRuntime* Found = nullptr; // the same, until it is gone: a unique_ptr names nothing any more while what it held ends

			FMade() = default;
			FMade(const FMade&) = delete;
			FMade& operator=(const FMade&) = delete;
			FMade(FMade&&) = delete;
			FMade& operator=(FMade&&) = delete;
			~FMade() = default;
		};
		constinit std::atomic<FMade*> GMade = nullptr;
	} // namespace

	FRuntime& TheRuntime()
	{
		FMade* const Made = GMade.load();
		if (Made == nullptr)
		{
			throw FFault("the program works with Strata outside of a Host::FProgramRun"); // untested: every program of ours makes one first
		}
		std::call_once(Made->Once, [Made]
		{
			Made->Runtime = std::make_unique<FRuntime>(GHostApi);
			Made->Found = Made->Runtime.get();
		});
		return *Made->Found;
	}

	bool FRuntime::RegisterEntry(st_entry_fn Entry, const std::string& Path, std::string& ErrorText)
	{
		const FAppDef* const App = Apps.Declare(Entry, Path, GHostApi, ErrorText);
		if (App == nullptr)
		{
			return false;
		}
		if ((Apps.Find(App->Name) == nullptr) || !Database || ((!Database->Installed.contains(App->Name)) && (!Database->Off.contains(App->Name))))
		{
			Apps.TakeNewer(App->Name);
		}
		return true;
	}

	FDatabase& FRuntime::OwningDatabase()
	{
		if (!Database)
		{
			throw FError("no database is open: Host::Open() names one first");
		}
		return *Database;
	}

	void FRuntime::UseDatabase(std::unique_ptr<FDatabase> Opened) noexcept
	{
		Database = std::move(Opened);
	}

} // namespace Strata::Core

namespace Strata::Host
{
	struct FProgramRun::FImpl
	{
		Core::FHeldSecrets Secrets{}; // longer than what works with them
		Core::FMade Made{};

		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;
	};

	FProgramRun::FProgramRun() noexcept(false)
		: Impl(std::make_unique<FImpl>())
	{
		Core::TakeMemoryLimitGiven();
		Core::FMade* None = nullptr;
		if (!Core::GMade.compare_exchange_strong(None, &Impl->Made))
		{
			throw FFault("the program works with Strata already");
		}
	}

	FProgramRun::~FProgramRun()
	{
		Impl->Made.Runtime.reset(); // while it ends, whoever asks for it still finds it: the services of apps go with it
		Core::WithoutThrowing("the store of files could not be let go of", []
		{ Core::SetFileStore(nullptr); });
		Core::GMade = nullptr;
	}
} // namespace Strata::Host

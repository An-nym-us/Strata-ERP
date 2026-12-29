// What is done with the files now and then: each server brings home what is still elsewhere and changes the word of the
// place's mark, every hour; and the daily clean-up tells the operator what stays although nobody names it.
#include "Strata/BaseModels.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "access/Access.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "records/FilePlace.h"
#include "records/Files.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		using FClock = std::chrono::steady_clock;
		constexpr size_t KeysAtOnce = 200;

		// Looks at a list of keys, some at a time.
		void EachBatch(const std::vector<std::string>& Keys, const std::function<void(const std::vector<std::string>&)>& Look)
		{
			for (size_t At = 0; At < Keys.size(); At += KeysAtOnce)
			{
				Look({Keys.begin() + NumberAs<std::ptrdiff_t>(At), Keys.begin() + NumberAs<std::ptrdiff_t>(std::min(Keys.size(), At + KeysAtOnce))});
			}
		}

		// Brings files home on one server, a file at a time: whichever server has them in its folder, and every server those
		// that all of them find.
		class FBringing
		{
		public:
			FBringing(std::shared_ptr<IFileStore> InStore, const FFileRounds::FStep& InStep) noexcept
				: Store(std::move(InStore)), Step(InStep)
			{
			}
			FBringing(const FBringing&) = delete;
			FBringing& operator=(const FBringing&) = delete;
			FBringing(FBringing&&) = delete;
			FBringing& operator=(FBringing&&) = delete;
			~FBringing() = default;

			// The word of the mark changes. False: the server stops, or the place turned out to be another's; the round begins
			// again in the new one the next time.
			bool LookAgain()
			{
				bool bSame = true;
				const bool bGoesOn = Step([&]
				{
					const std::shared_ptr<IFileStore> Now = Store->Place()->LookAgain();
					bSame = Now->Place()->Name() == Store->Place()->Name();
					Store = Now;
					// review: an upload, a removal or a check under way that still holds the earlier store: whether it can end in the wrong place
					SetFileStore(Now);
				});
				Looked = FClock::now();
				return bGoesOn && bSame;
			}

			// What lies in this server's own folder, though the database keeps its files in a bucket.
			bool BringFromThisServer()
			{
				bool bGoesOn = true;
				EachBatch(Store->KeysOnThisServer(100000), [&](const std::vector<std::string>& Keys)
				{
					std::set<std::string> Named;
					bGoesOn = bGoesOn && Work([&](const Strata::FEnv& System)
					{ Named = NamedKeys(System["ir.attachment"], Keys); }) &&
					          Bring({Named.begin(), Named.end()});
				});
				return bGoesOn;
			}

			// All files of the database. True once every one of them is home, which it then says for good.
			// speed: the store is asked about each file of the database, once in its life as a rule
			bool BringAll()
			{
				bool bGoesOn = true;
				st_id After = 0;
				for (std::vector<std::string> Keys{""}; bGoesOn && !Keys.empty();)
				{
					Keys.clear();
					bGoesOn = Work([&](const Strata::FEnv& System)
					{ Keys = KeysAfter(System["ir.attachment"], After); }) &&
					          Bring(Keys);
				}
				return bGoesOn && SayWhetherHome();
			}

		private:
			// One short piece of work with the database.
			bool Work(const std::function<void(const Strata::FEnv&)>& Todo) const
			{
				return Step([&]
				{
					const Host::FEnvPtr Handle = Host::NewEnv();
					const Strata::FEnv System{Handle.get()};
					Todo(System);
					System.Commit();
				});
			}
			// The keys of the next files after a number that have bytes.
			static std::vector<std::string> KeysAfter(const FRecordset& Files, st_id& After)
			{
				std::vector<std::string> Out;
				while (Out.empty())
				{
					const FRecordset Batch = Base::Search(Files, FDomain{{.Field = "id", .OperatorCode = ST_GT, .Value = FValue(After)}}.OrderBy("id").Limit(1000));
					if (Batch.IsEmpty())
					{
						break;
					}
					for (const FRecordset&& One : Batch)
					{
						const bool bBytes = One.Get("ready").AsBool() || One.Get("received").AsInt() > 0; // else none has arrived yet
						for (const char* Key : {"store_key", "small_key"})
						{
							if (bBytes && !One.Get(Key).IsNull())
							{
								Out.emplace_back(One.Get(Key).AsStr());
							}
						}
						After = One.Id();
					}
				}
				return Out;
			}
			// One that cannot be brought now is missing for this time; nothing of it is lost by that.
			bool Bring(const std::vector<std::string>& Keys)
			{
				for (const std::string& Key : Keys)
				{
					const bool bGoesOn = FClock::now() - Looked < std::chrono::minutes(30) ? Step([]() noexcept {}) : LookAgain(); // untested (always so): no test moves files for half an hour
					if (!bGoesOn)
					{
						return false;
					}
					try
					{
						if (!Store->TakeHome(Key))
						{
							Missing.push_back(Key);
						}
					}
					catch (const std::exception& Problem)
					{
						std::cerr << "strata: a file could not be brought to its place: " << ForLog(Problem) << "\n"; // untested: the log is for people to read
						Missing.push_back(Key);
					}
				}
				return true;
			}
			// Of these files that are not home, whether a place of before still has one. What cannot be asked may be there.
			[[nodiscard]] bool IsOneLeftBehind(const std::set<std::string>& Keys) const
			{
				return std::ranges::any_of(Keys, [&](const std::string& Key)
				{
					try
					{
						return Store->IsLeftBehind(Key);
					}
					catch (const std::exception&)
					{
						return true;
					}
				});
			}
			// What is lost, or in a folder of another server, does not keep the places of before waiting for this database. A
			// server that stops before all of it is saved has said nothing: its note stays in the places of before.
			bool SayWhetherHome()
			{
				std::set<std::string> Left; // some may have been deleted meanwhile
				const bool bKnown = Work([&](const Strata::FEnv& System)
				{
					EachBatch(Missing, [&](const std::vector<std::string>& Keys)
					{ Left.merge(NamedKeys(System["ir.attachment"], Keys)); });
				});
				const bool bApart = bKnown && !IsOneLeftBehind(Left);
				const bool bSaid = bKnown && Work([&](const Strata::FEnv& System)
				{
					if (!Left.empty())
					{
						Base::NoteForOperator(System, "server", "files missing",
						                      FLocText::Format(NSLOCTEXT("Server", "NoticeFilesMissing", "{0} files of the database were not found by the server that looked for them, neither in their place nor where files were kept before. They may be in the data_dir of another server, which then has to run with the same settings until it has brought them over. They are looked for again every day."), NumberAs<int64_t>(Left.size())));
					}
					const auto Parameters = Cast<FIrConfigParameter>(System["ir.config_parameter"]);
					const FKeepingHostSettings Keeping;
					if (Left.empty())
					{
						Parameters.SetParam("database.files_home", Store->HomeName());
					}
					else if (bApart)
					{
						// review: written while files are still missing: that IsOneLeftBehind is sure of every earlier place, as they may be cleaned up after it
						Parameters.SetParam("database.files_apart", Store->Place()->Name());
					}
				});
				if (bApart && bSaid)
				{
					Store->Place()->ReadsNoOther(); // after that is saved: until then nothing is deleted where they were
				}
				return bSaid && Left.empty();
			}

			std::shared_ptr<IFileStore> Store;
			const FFileRounds::FStep& Step;
			FClock::time_point Looked = FClock::now();
			std::vector<std::string> Missing{};
		};

		bool AreHome(const Strata::FEnv& System, const IFileStore& Store)
		{
			return Cast<FIrConfigParameter>(System["ir.config_parameter"]).GetParam("database.files_home", "") == Store.HomeName();
		}
		// Whether it is time to bring all files home: they are not, and none can be added elsewhere any more.
		bool AreToComeHome(const IFileStore& Store)
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			const Strata::FEnv System{Handle.get()};
			return !AreHome(System, Store) && Strata::Core::FFilePlace::IsEveryServerHere(Owner(System.Raw()));
		}
		// Whether anything is to be done with what is in this server's own folder: to bring it, or to take away what was brought.
		// speed: while a file of the database is lost, a folder that is another's is gone through again every hour
		bool IsFolderWanted(const IFileStore& Store)
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			const Strata::FEnv System{Handle.get()};
			return !AreHome(System, Store) || Store.Place()->LetsFolderGo();
		}

		// Files that stay for good in this server's folder though all are in the bucket: of a database that was in one before it
		// kept a claim to its folder, say. Told once, as only a person can know whether another server uses the folder too; and
		// only when all files are home, as the folder may be deleted after it.
		void TellOfFolderPassedOver(const IFileStore& Store)
		{
			constexpr const char* ToldSetting = "database.files_folder_told"; // the place it was told of
			const Host::FEnvPtr Handle = Host::NewEnv();
			const Strata::FEnv System{Handle.get()};
			const auto Parameters = Cast<FIrConfigParameter>(System["ir.config_parameter"]);
			const std::string& Own = Store.Place()->Name();
			if (Parameters.GetParam(ToldSetting, "") == Own || !AreHome(System, Store) || !Store.Place()->IsFolderPassedOver() || Store.KeysOnThisServer(1).empty())
			{
				return;
			}
			Base::NoteForOperator(System, "server", "files folder",
			                      FLocText::Format(NSLOCTEXT("Server", "NoticeFilesFolder", "Files are still in data_dir, in the folder {0} under filestore, though all that the database names are in the bucket. Nothing says that they are this database's alone, so Strata never deletes them, not even those of files that were deleted in Strata. Once you are sure that no other server of Strata uses that folder (a copy of the whole PostgreSQL server may), delete it by hand, on each server that has one. This is said once."), Own));
			const FKeepingHostSettings Keeping;
			Parameters.SetParam(ToldSetting, Own);
			System.Commit();
		}

		// How many files that came into the database's own place since the last time, and are older than a day, no row names. They
		// are never deleted for it: they may be named in the database this one is a copy of, or that is a copy of this one.
		int64_t CountUnnamed(const Strata::FEnv& System, const IFileStore& Store)
		{
			using FTime = IFileStore::FTime;
			const auto Parameters = Cast<FIrConfigParameter>(System["ir.config_parameter"]);
			const FTime Before = std::chrono::system_clock::now() - std::chrono::hours(24);
			const int64_t Since = WholeNumber(Parameters.GetParam("database.files_swept", "")).value_or(0);
			const std::vector<std::string> Old = Store.KeysWritten(FTime{std::chrono::seconds{Since}}, Before, 1000000);
			const FKeepingHostSettings Keeping;
			Parameters.SetParam("database.files_swept", std::to_string(std::chrono::duration_cast<std::chrono::seconds>(Before.time_since_epoch()).count()));
			int64_t Unnamed = 0;
			EachBatch(Old, [&](const std::vector<std::string>& Keys)
			{
				std::set<std::string> Named = NamedKeys(System["ir.attachment"], Keys);
				Named.merge(NamedKeys(System["ir.attachment.going"], Keys));
				Unnamed += NumberAs<int64_t>(Keys.size() - Named.size());
			});
			return Unnamed;
		}
	} // namespace

	std::set<std::string> NamedKeys(const FRecordset& Files, const std::vector<std::string>& Keys)
	{
		std::set<std::string> Out;
		for (const char* Field : {"store_key", "small_key"})
		{
			if (Keys.empty() || ClassOf(Files)->Find(MakePermanentName(Field)) < 0)
			{
				continue; // what goes has one key only
			}
			FDomain Either;
			for (size_t Index = 1; Index < Keys.size(); ++Index)
			{
				Either.Operator(ST_OR);
			}
			for (const std::string& Key : Keys)
			{
				Either.Where(Field, ST_EQ, Key);
			}
			for (const FRecordset&& One : Base::Search(Files, Either.WithArchived()))
			{
				Out.emplace(One.Get(Field).AsStr());
			}
		}
		return Out;
	}

	void FFileRounds::LookAfterFiles(const FStep& Step)
	{
		const std::shared_ptr<IFileStore> Store = FileStore();
		if (!Store || (Store->Place() == nullptr))
		{
			return;
		}
		FBringing Bringing(Store, Step);
		bool bFolder = false;
		bool bDue = false;
		if (!Bringing.LookAgain() || !Step([&]
		{ bFolder = IsFolderWanted(*FileStore()); }) ||
		    (bFolder && !Bringing.BringFromThisServer()))
		{
			return;
		}
		if (Step([&]
		{ bDue = AreToComeHome(*FileStore()); }) &&
		    bDue && FClock::now() >= NextWhole)
		{
			NextWhole = Bringing.BringAll() ? FClock::time_point() : FClock::now() + std::chrono::hours(23);
		}
		Step([&]
		{ TellOfFolderPassedOver(*FileStore()); });
	}

	void TellWhatStays(const Strata::FEnv& System, const IFileStore& Store)
	{
		if (const int64_t Unnamed = CountUnnamed(System, Store))
		{
			Base::NoteForOperator(System, "server", "files unnamed",
			                      FLocText::Format(NSLOCTEXT("Server", "NoticeFilesUnnamed", "{0} files that were written since the last look are in the place of this database's files, and no record names them. A server that was stopped while somebody added a file leaves such ones; so does another database that uses the same place. They are kept: Strata deletes only files it was told to delete."), Unnamed));
		}
		const FDatetimeValue Yesterday{FDatetimeValue::Now().Micros - Detail::MicrosPerDay};
		const int64_t Going = Base::SearchCount(System["ir.attachment.going"], FDomain{{.Field = "create_date", .OperatorCode = ST_LT, .Value = FValue(Yesterday)}});
		if (Going != 0)
		{
			const std::string Why = (Store.Place() != nullptr) ? Store.Place()->WhyNothingGoes(Owner(System.Raw())) : "";
			Base::NoteForOperator(System, "server", "files going",
			                      FLocText::Format(NSLOCTEXT("Server", "NoticeFilesGoing", "{0} deleted files are still kept: {1}. It is tried again every hour."), Going, Why.empty() ? std::string("the place they are in does not let them go") : Why));
		}
	}

} // namespace Strata::Core

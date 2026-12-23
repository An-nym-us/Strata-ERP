// What the model ir.attachment does (ir_attachment.h): a file's bytes go to the file store (src/records/Files.h), its row
// to the database; files nobody names any more are cleared away once a day.
#include <base/models/ir_attachment.h>
#include <base/models/ir_config_parameter.h>
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "records/Database.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/Files.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <set>

namespace Strata
{

	namespace
	{
		std::shared_ptr<Core::IFileStore> RequireStore()
		{
			std::shared_ptr<Core::IFileStore> Store = Core::FileStore();
			if (!Store)
			{
				throw FError("This server keeps no files.");
			}
			return Store;
		}
	} // namespace

	FRecordset FIrAttachment::Add_Implementation(std::string_view Called, std::string_view Bytes)
	{
		if (Bytes.size() > Core::MostFileBytes) // untested: two gigabytes in memory
		{
			throw FError("a file may be 2 GB at the most"); // untested: two gigabytes in memory
		}
		if (Called.size() > Core::MostFileNameBytes)
		{
			throw FError("a file's name is " + std::to_string(Core::MostFileNameBytes) + " bytes at the most");
		}
		const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		RequireStore()->Put(Key, 0, Bytes);
		Core::NoteBytesStored(Core::Owner(Env().Raw()), Key);
		const int64_t Size = static_cast<int64_t>(Bytes.size());
		const FRecordset All = Sudo();
		return Base::Create(All, All.Env().Vals({{"name", Called}, {"file_size", Size}, {"received", Size}, {"ready", true}, {"store_key", Key}, {"mimetype", All.Env().Hold(Core::KindOfBytes(Bytes.substr(0, 512)).Mime)}}));
	}

	std::string_view FIrAttachment::Bytes_Implementation(int64_t At, int64_t Most)
	{ // one file: reading its fields says so of several
		const FRecordset File = Sudo();
		const int64_t Left = std::max<int64_t>(0, File.Get("file_size").AsInt() - At);
		return Env().Hold(RequireStore()->Read(std::string(File.Get("store_key").AsStr()), static_cast<uint64_t>(At), static_cast<size_t>(std::min(Left, Most))));
	}

	namespace
	{
		// The files of the database that are still where every database kept its files, or under the name of the database it
		// is a copy of, are brought to its own place, once: a setting says it was done. One that cannot be moved now is moved
		// when it is next read. A copy made before copies brought their files over does it once more.
		// speed: a copy of a database with files in a bucket asks the store once for each file, and copies it there
		void BringFilesHome(const FRecordset& All, Core::IFileStore& Store)
		{
			FIrConfigParameter Parameters = Cast<FIrConfigParameter>(All.Env()["ir.config_parameter"]);
			if (Parameters.GetParam("database.files_home", "") == Store.HomeName())
			{
				return;
			}
			st_id After = 0;
			for (FRecordset Batch; !(Batch = Base::Search(All, FDomain{{"id", ST_GT, FValue(After)}}.OrderBy("id").Limit(1000))).IsEmpty();)
			{ // speed: a stat and a rename for each file, once in the life of a database
				for (const FRecordset One : Batch)
				{
					for (const char* Key : {"store_key", "small_key"})
					{
						if (!One.Get(Key).IsNull())
						{
							Store.TakeHome(std::string(One.Get(Key).AsStr()));
						}
					}
					After = One.Id();
				}
			}
			Parameters.SetParam("database.files_home", Store.HomeName());
		}

		// Which of these keys a file row or a deletion still to finish names.
		std::set<std::string> NamedKeys(const FRecordset& All, const std::vector<std::string>& Keys)
		{
			std::set<std::string> Out;
			for (const auto& [Model, Field] : {std::pair{"ir.attachment", "store_key"}, {"ir.attachment", "small_key"}, {"ir.attachment.going", "store_key"}})
			{
				FDomain Either;
				for (size_t Index = 1; Index < Keys.size(); ++Index)
				{
					Either.Operator(ST_OR);
				}
				for (const std::string& Key : Keys)
				{
					Either.Where(Field, ST_EQ, Key);
				}
				for (const FRecordset One : Base::Search(All.Env()[Model], Either))
				{
					Out.emplace(One.Get(Field).AsStr());
				}
			}
			return Out;
		}

		// Bytes in the database's own folder that no row names a day after they were written: a save that never came, from a
		// server that stopped in between. Each day looks at what was written since the day before last looked; never at what
		// is outside that folder, which may be another database's.
		void SweepStrayBytes(const FRecordset& All, Core::IFileStore& Store)
		{
			using FTime = Core::IFileStore::FTime;
			FIrConfigParameter Parameters = Cast<FIrConfigParameter>(All.Env()["ir.config_parameter"]);
			const FTime Before = std::chrono::system_clock::now() - std::chrono::hours(24);
			const int64_t Since = Core::WholeNumber(Parameters.GetParam("database.files_swept", "")).value_or(0);
			const std::vector<std::string> Old = Store.KeysWritten(FTime(std::chrono::seconds(Since)), Before, 1000000);
			Parameters.SetParam("database.files_swept", std::to_string(std::chrono::duration_cast<std::chrono::seconds>(Before.time_since_epoch()).count()));
			for (size_t At = 0; At < Old.size(); At += 200)
			{
				const std::vector<std::string> Batch(Old.begin() + static_cast<std::ptrdiff_t>(At), Old.begin() + static_cast<std::ptrdiff_t>(std::min(Old.size(), At + 200)));
				const std::set<std::string> Named = NamedKeys(All, Batch);
				for (const std::string& Key : Batch)
				{
					try
					{
						if (!Named.contains(Key))
						{
							Store.Remove(Key);
						}
					}
					catch (const std::exception& Problem)
					{                                                                                                     // untested: somebody holds the file open
						std::cerr << "strata: a file nobody saved could not be cleared away: " << Problem.what() << "\n"; // untested: as above
					}
				}
			}
		}
	} // namespace

	void FIrAttachment::ClearUnused_Implementation()
	{
		const FDatetimeValue Yesterday{FDatetimeValue::Now().Micros - Detail::MicrosPerDay};
		Base::Unlink(Base::Search(*this, FDomain{{"res_model", ST_EQ, FValue()}, {"write_date", ST_LT, FValue(Yesterday)}}));
		Core::Owner(Env().Raw())->AfterCommit.NoteFilesGoing(); // also when none was found: what could not be cleared before is tried again
		if (const std::shared_ptr<Core::IFileStore> Store = Core::FileStore())
		{
			BringFilesHome(Sudo(), *Store);
			SweepStrayBytes(Sudo(), *Store);
		}
	}

} // namespace Strata

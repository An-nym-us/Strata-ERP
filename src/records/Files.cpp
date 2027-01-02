// The file store and the life of a file: added by somebody, taken by the record whose field names it,
// deleted with that record or when the field names another.
#include "records/Files.h"
#include "Strata/Base.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Clashes.h"

#include "basics/Crypto.h"
#include "basics/OutsideText.h"
#include "basics/WithoutThrowing.h"
#include "records/EnvParts.h"
#include "records/FilePlace.h"
#include "records/SavedWork.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	IFileStore::~IFileStore() = default;

	const char* FStoreFull::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{

		constinit std::mutex GStoreMutex;
		std::shared_ptr<IFileStore>& PlaceOfStore() noexcept
		{
			static TKeptToTheEnd<std::shared_ptr<IFileStore>> const Place;
			return *Place; // the place alone: the store in it ends with the program's run (Host::FProgramRun)
		}
		std::atomic<uint64_t> GMostOfDatabase = 0, GAlwaysFree = 0; // SetRoomForFiles

		// The fields of a file's row that name bytes in the store.
		constexpr auto KeyFields = std::to_array<const char*>({"store_key", "small_key"});
		constexpr const char* FileGone = "The file is not there any more: it was deleted meanwhile.";

		// How many files other than `Except` name the bytes of this key, archived ones too.
		int64_t CountNaming(const FRecordset& Files, const std::string& Key, const std::vector<st_id>& Except)
		{
			FDomain Others;
			Others.Operator(ST_OR).Where("store_key", ST_EQ, FValue(Key)).Where("small_key", ST_EQ, FValue(Key)).Where("id", ST_NOT_IN, FValue::Ids(Except));
			return Base::SearchCount(Files, Others.WithArchived());
		}

		constexpr bool StartsWith(std::string_view Text, std::string_view Begin, size_t At = 0)
		{
			return Text.size() >= At + Begin.size() && Text.substr(At, Begin.size()) == Begin;
		}

		// Whether a person could read the bytes: UTF-8 (a character cut off at the end does not count) without control characters.
		bool IsReadable(std::string_view Start)
		{
			const bool bControl = std::ranges::any_of(Start, [](char One) noexcept
			{ return NumberCutTo<unsigned char>(One) < 32 && One != '\n' && One != '\r' && One != '\t'; });
			size_t End = Start.size();
			while (End > 0 && Start.size() - End < 3 && (NumberCutTo<unsigned char>(Start.at(End - 1)) & 0xC0U) == 0x80)
			{
				--End;
			}
			if (End > 0 && (NumberCutTo<unsigned char>(Start.at(End - 1)) & 0xC0U) == 0xC0) // the first byte of a character
			{
				--End;
			}
			return !bControl && IsUtf8(Start.substr(0, End));
		}

		// The files that belong to records through one field, and those the records name in it now.
		class FSettling
		{
			FEnv* Env;
			FModelClass* Model;
			const FField& Field;
			const std::vector<st_id>& Ids;
			FRecordset Files;
			std::map<st_id, st_id> Named{}; // file -> the record that names it

		public:
			FSettling(FEnv* InEnv, FModelClass* InModel, const FField& InField, const std::vector<st_id>& InIds)
				: Env(InEnv), Model(InModel), Field(InField), Ids(InIds), Files(ModelOf(InEnv, InField.LinkedModel->Name).Sudo())
			{
			}
			FSettling(const FSettling&) = delete;
			FSettling& operator=(const FSettling&) = delete;
			FSettling(FSettling&&) = delete;
			FSettling& operator=(FSettling&&) = delete;
			~FSettling() = default;
			// `bNew`: the records were made just now, and no file is theirs yet.
			void Run(bool bNew)
			{
				ReadNamed();
				if (bNew && Named.empty())
				{
					return;
				}
				std::vector<st_id> Gone;
				for (const FRecordset&& One : Base::Search(Files, NotOfAnotherField()))
				{
					if (FieldNamedInFile(Env, Model, std::string(One.Get("res_field").AsStr())) != &Field)
					{
						continue; // of a field that is gone
					}
					if (Named.erase(One.Id()) == 0) // a write names the same files for all its records: one named still is its own record's
					{
						Gone.push_back(One.Id());
					}
				}
				for (const auto& [File, Record] : Named)
				{
					Take(File, Record);
				}
				Base::Unlink(Files.Browse(Gone.data(), NumberAs<uint32_t>(Gone.size())));
			}

		private:
			// The records' files, but for those of the model's other fields: a server of another build of the app may have
			// written another name of this field.
			[[nodiscard]] FDomain NotOfAnotherField() const
			{
				FDomain Found{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model->NameText}, {.Field = "res_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}};
				for (const uint32_t Slot : Model->FileSlots)
				{
					if (Slot != Field.Slot)
					{
						Found.Where("res_field", ST_NE, FValue(NameToText(Model->Fields.at(Slot).Name)));
					}
				}
				return Found;
			}
			void ReadNamed()
			{
				const std::string Name = NameToText(Field.Name);
				for (const FRecordset&& Record : ModelOf(Env, Model->Name).Sudo().Browse(Ids.data(), NumberAs<uint32_t>(Ids.size())))
				{
					for (const st_id File : Record.Related(Name).Ids())
					{
						if (!Named.emplace(File, Record.Id()).second)
						{
							RefuseFile();
						}
					}
				}
			}
			// The file is the record's from now on: only one that is whole, nobody's yet, and added by the same person, not by
			// an AI agent of theirs (the owner, 2026-12-15). Held first, so that of two saves at once one takes it.
			void Take(st_id File, st_id Record) const
			{
				Env->Store().LockRow(Field.LinkedModel->Table, File); // access: the row of a file the request names, read just below
				const FRecordset One = Files.Browse({File});
				const bool bFree = !One.Exists().IsEmpty() && One.Get("res_model").IsNull() && One.Get("ready").AsBool();
				if (!bFree || One.Related("create_uid").Id() != Env->Who.Uid)
				{
					RefuseFile();
				}
				if (Env->Who.Agent) // asked last: said of a file that is not theirs, it would tell that there is one (496)
				{
					throw FError("An AI agent does not hand on files: the person adds them to the record themselves.");
				}
				Base::Write(One, Files.Env().Vals({{"res_model", Model->NameText}, {"res_field", NameToText(Field.Name)}, {"res_id", Record}}));
			}
		};

	} // namespace

	void SetFileStore(std::shared_ptr<IFileStore> Given)
	{
		const std::scoped_lock<std::mutex> Lock(GStoreMutex);
		PlaceOfStore() = std::move(Given);
	}

	std::shared_ptr<IFileStore> FileStore()
	{
		const std::scoped_lock<std::mutex> Lock(GStoreMutex);
		return PlaceOfStore();
	}

	void RefuseFile()
	{
		throw FError("The file is not there any more, or it belongs to another record. Add it again.");
	}

	void SetRoomForFiles(uint64_t MostOfDatabase, uint64_t AlwaysFree) noexcept
	{
		GMostOfDatabase = MostOfDatabase;
		GAlwaysFree = AlwaysFree;
	}

	uint64_t MostBytesOfFiles() noexcept
	{
		return GMostOfDatabase;
	}

	uint64_t AlwaysFreeOnDisk() noexcept
	{
		return GAlwaysFree;
	}

	int64_t BytesOfFiles(const FRecordset& AnyFiles)
	{
		const std::vector<std::vector<FValue>> Sums = AnyFiles.ReadGroup(FDomain{}, {}, {"file_size:sum"});
		return Sums.empty() ? 0 : NumberCutTo<int64_t>(Sums.at(0).at(0).AsFloat());
	}

	// review: rows are counted, so a file being added counts with its whole size from the start, and a second row that names
	// the same bytes once more. A small copy's size is in no row: each counts as the largest one may be. People's
	// files are begun one after the other (Server::FileRoomKey), so that no two of them count on the same room. An app's own come
	// in one piece and wait for nobody: those of several at once may go past the limit together, each by itself not.
	// speed: only with files_most_mb: all rows of ir.attachment are gone through for each piece of a file
	void RequireRoomForFiles(const FRecordset& AnyFiles, uint64_t More)
	{
		const uint64_t Most = GMostOfDatabase;
		if (Most == 0)
		{
			return;
		}
		const int64_t Small = Base::SearchCount(AnyFiles, FDomain{{.Field = "small_key", .OperatorCode = ST_NE, .Value = FValue()}});
		if (NumberCutTo<uint64_t>(BytesOfFiles(AnyFiles)) + (NumberCutTo<uint64_t>(Small) * MostSmallBytes) + More > Most)
		{
			throw FStoreFull();
		}
	}

	void NoteBytesStored(FEnv* Env, const std::string& Key)
	{
		Env->AfterCommit.NoteBytesStored(Key, Env->Transaction.LatestSavepoint());
	}

	bool AddSmallCopy(const FRecordset& File, std::string_view Bytes)
	{
		FEnv* const Env = Owner(File.Env().Raw());
		const auto HasNone = [&] // asked of the database, as what this one read before may be older
		{ return !Base::Search(File.Sudo(), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue(File.Id())}, {.Field = "small_key", .OperatorCode = ST_EQ, .Value = FValue()}}).IsEmpty(); };
		if (!HasNone()) // one kept before: told so without its bytes stored for nothing (415)
		{
			return false;
		}
		RequireRoomForFiles(File.Sudo(), MostSmallBytes);
		const std::string Key = Crypto::Hex(Crypto::RandomBytes(32));
		FileStore()->Put(Key, 0, Bytes);
		NoteBytesStored(Env, Key);
		RequirePointed(Env).Store().LockRow(ClassOf(File)->Table, File.Id()); // access: the row of a file its caller may change
		if (!HasNone())
		{ // another one was kept meanwhile
			static const st_name GoingName = MakePermanentName("ir.attachment.going");
			const FRecordset Going = ModelOf(Env, GoingName).Sudo();
			Base::Create(Going, Going.Env().Vals({{"store_key", Key}}));
			RequirePointed(Env).AfterCommit.NoteFilesGoing();
			return false;
		}
		Base::Write(File, File.Env().Vals({{"small_key", Key}}));
		return true;
	}

	std::vector<std::string> KeysInValues(const FVals& Values)
	{
		std::vector<std::string> Keys;
		for (const char* Field : KeyFields)
		{
			if (const FValue Key = Values.Get(Field); !Key.IsNull())
			{
				Keys.emplace_back(Key.AsStr());
			}
		}
		return Keys;
	}

	// review: a key's group is the first byte of its SHA-256, the same on every server. A transaction takes groups in
	// ascending order, across all its calls: one below the highest it holds already is taken only when free, else the work
	// ends as a clash and is run again, which takes all it had and wanted first (FNextTry): there it waits, in order. So
	// nobody ever waits for a group out of order, and two never wait in a circle here.
	// A group taken in a step that is taken back is let go of while still counted: at worst a clash that was not needed
	void HoldBytes(FEnv* InEnv, const std::vector<std::string>& Keys)
	{
		FEnv& Env = RequirePointed(InEnv);
		static_assert(BytesLockGroups == 256, "the group is one byte of the key's hash"); // untested: the compiler asks it
		std::set<int> Groups = FNextTry::ToHoldFirst();
		for (const std::string& Key : Keys)
		{
			Groups.insert(NumberCutTo<unsigned char>(Crypto::Sha256(Key).at(0)));
		}
		for (const int Group : Groups)
		{ // access: none, a name kept for the bytes of files
			const std::string Name = "the bytes of files, group " + std::to_string(Group);
			const std::set<int>& Held = Env.Transaction.BytesGroups();
			if (Held.empty() || Group > *Held.rbegin())
			{
				Env.Store().LockKey(Name);
			}
			else if (!Env.Store().TakeKeyIfFree(Name))
			{
				Groups.insert(Env.Transaction.BytesGroups().begin(), Env.Transaction.BytesGroups().end());
				FNextTry::HoldFirst(Groups);
				throw FStoreRefusal("40001", "");
			}
			Env.Transaction.NoteBytesGroup(Group); // waited for or free: the next try takes both kinds first
		}
	}

	std::vector<std::string> KeysOf(const FRecordset& Files)
	{
		std::set<std::string> Keys;
		for (const FRecordset&& File : Files)
		{
			for (const char* Field : KeyFields)
			{
				if (const FValue Key = File.Get(Field); !Key.IsNull())
				{
					Keys.emplace(Key.AsStr());
				}
			}
		}
		return {Keys.begin(), Keys.end()};
	}

	void RequireBytesStillNamed(FEnv* Env, std::vector<std::string> Keys, const std::vector<st_id>& Naming)
	{
		static const st_name FilesName = MakePermanentName("ir.attachment");
		static const st_name GoingName = MakePermanentName("ir.attachment.going");
		const auto Stored = std::ranges::partition(Keys, [&](const std::string& Key)
		{ return !Env->AfterCommit.HasStored(Key); });
		for (const std::string& Key : Stored)
		{ // stored by this work: nobody else knows them, so they are neither held nor counted, but they may be going already
			const FRecordset Going = ModelOf(Env, GoingName).Sudo();
			if (Base::SearchCount(Going, FDomain{{.Field = "store_key", .OperatorCode = ST_EQ, .Value = FValue(Key)}}) > 0)
			{
				throw FError(FileGone);
			}
		}
		Keys.erase(Stored.begin(), Stored.end());
		const FRecordset Files = ModelOf(Env, FilesName).Sudo();
		HoldBytes(Env, Keys);
		for (const std::string& Key : Keys)
		{ // held, nobody names them anew or takes the last that does meanwhile; a deletion saved before has taken its row
			if (CountNaming(Files, Key, Naming) == 0)
			{
				throw FError(FileGone);
			}
		}
	}

	std::vector<std::string> HoldFiles(FEnv* Env, const std::vector<st_id>& Ids)
	{
		static const st_name FilesName = MakePermanentName("ir.attachment");
		const FRecordset Files = ModelOf(Env, FilesName).Sudo().Browse(Ids.data(), NumberAs<uint32_t>(Ids.size()));
		Files.LockForChange(); // in the order of their ids, and read again from here on
		if (Base::SearchCount(Files, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}.WithArchived()) != NumberAs<int64_t>(std::set(Ids.begin(), Ids.end()).size()))
		{
			throw FError(FileGone);
		}
		std::vector<std::string> Keys = KeysOf(Files);
		HoldBytes(Env, Keys);
		return Keys;
	}

	FFileKind KindOfBytes(std::string_view Start)
	{
		struct FMark
		{
			std::string_view Begin;
			const char* Mime;
			bool bPicture;
		};
		static constexpr auto Marks = std::to_array<FMark>({{.Begin = std::string_view("\x89PNG\r\n\x1a\n"), .Mime = "image/png", .bPicture = true}, {.Begin = std::string_view("\xff\xd8\xff"), .Mime = "image/jpeg", .bPicture = true}, {.Begin = std::string_view("GIF87a"), .Mime = "image/gif", .bPicture = true}, {.Begin = std::string_view("GIF89a"), .Mime = "image/gif", .bPicture = true}, {.Begin = std::string_view("%PDF-"), .Mime = "application/pdf", .bPicture = false}});
		for (const FMark& Mark : Marks)
		{
			if (StartsWith(Start, Mark.Begin))
			{
				return {.Mime = Mark.Mime, .bShown = true, .bPicture = Mark.bPicture};
			}
		}
		if (StartsWith(Start, "RIFF") && StartsWith(Start, "WEBP", 8))
		{
			return {.Mime = "image/webp", .bShown = true, .bPicture = true};
		}
		if (StartsWith(Start, "ftyp", 4) && (StartsWith(Start, "isom", 8) || StartsWith(Start, "mp4", 8) || StartsWith(Start, "avc1", 8)))
		{
			return {.Mime = "video/mp4", .bShown = true, .bPicture = false};
		}
		if (IsReadable(Start))
		{ // a web page or a program is text too: it is shown as the text it is, and never run
			return {.Mime = "text/plain; charset=utf-8", .bShown = true, .bPicture = false};
		}
		return {.Mime = "application/octet-stream", .bShown = false, .bPicture = false};
	}

	void SettleFiles(FEnv* Env, FModelClass* Model, const std::vector<uint32_t>* Slots, const std::vector<st_id>& Ids)
	{
		if (Env->bDraft)
		{
			return; // a form being filled in owns nothing yet
		}
		for (const uint32_t Slot : Model->FileSlots)
		{
			if ((Slots == nullptr) || std::ranges::find(*Slots, Slot) != Slots->end()) // untested (always so): a field that was not written names the files it named before
			{
				FSettling(Env, Model, Model->Fields.at(Slot), Ids).Run(Slots == nullptr);
			}
		}
	}

	const FField* FieldNamedInFile(FEnv* Env, const FModelClass* InModel, const std::string& Name)
	{
		const FModelClass& Model = RequirePointed(InModel);
		if (const FField* const Field = Model.FieldNamed(FindPermanentName(Name)))
		{
			return Field;
		}
		const std::vector<std::string> Names = RequirePointed(Env).Store().NamesOfColumn(Model.Table, Name);
		const auto Slot = std::ranges::find_if(Model.FileSlots, [&](uint32_t One)
		{ return std::ranges::find(Names, Model.Fields.at(One).Column) != Names.end(); });
		return Slot == Model.FileSlots.end() ? nullptr : &Model.Fields.at(*Slot);
	}

	void DeleteFilesOf(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		static const st_name FilesName = MakePermanentName("ir.attachment");
		const FRecordset Files = ModelOf(Env, FilesName).Sudo();
		Base::Unlink(Base::Search(Files, FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model->NameText}, {.Field = "res_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}));
	}

	void NoteFilesGoing(FEnv* Env, const std::vector<st_id>& Ids)
	{
		static const st_name FilesName = MakePermanentName("ir.attachment");
		static const st_name GoingName = MakePermanentName("ir.attachment.going");
		const FRecordset Going = ModelOf(Env, GoingName).Sudo();
		const FRecordset Files = ModelOf(Env, FilesName).Sudo();
		// A copy of a file names the same bytes: they go with the last row that names them (F10). Of a row made to name them
		// and of two deletions at once, each waits for the other at the bytes (HoldFiles), and counts it or is refused (413).
		for (const std::string& Held : HoldFiles(Env, Ids))
		{
			if (CountNaming(Files, Held, Ids) == 0) // speed: a count for each key of the files that go
			{
				Base::Create(Going, Going.Env().Vals({{"store_key", Held}}));
			}
		}
		Env->AfterCommit.NoteFilesGoing();
	}

	namespace
	{
		// Deletes the bytes of these files, but those a row names: a copy of a file holds the same bytes, which go with the last
		// that names them (F10). Gives the rows that are done with. None names them as a rule: bytes are written down to go when
		// the last row that names them is deleted, and a row made to name them after that is refused (RequireBytesStillNamed, 413).
		std::vector<st_id> RemoveBytes(const FRecordset& Going, IFileStore& Store)
		{
			std::vector<std::string> Keys;
			for (const FRecordset&& One : Going)
			{
				Keys.emplace_back(One.Get("store_key").AsStr());
			}
			// review: a row that comes to name such a key after this look and before the commit, here or on another server: is it always refused
			const std::set<std::string> Named = NamedKeys(Going.Env()["ir.attachment"], Keys);
			std::vector<st_id> Done;
			for (const FRecordset&& One : Going)
			{
				const std::string Key(One.Get("store_key").AsStr());
				try
				{
					if (!Named.contains(Key))
					{
						Store.Remove(Key);
					}
					Done.push_back(One.Id());
				}
				catch (const std::exception& Problem)
				{ // somebody is reading it, or the store is away: the next time
					std::cerr << "strata: a deleted file is still on the disk: " << ForLog(Problem) << "\n";
				}
			}
			return Done;
		}
	} // namespace

	namespace
	{
		// Up to 200 of what was written down after `After`; false when there is no more of it for now. Each lot asks anew whether
		// anything may go, and is saved by itself: a copy of the database may have begun to read here since the one before.
		bool RemoveNextLot(FDatabase* Database, IFileStore& Store, st_id& After)
		{
			const FBesideWork Beside; // of whoever's commit it follows: that is saved, whatever becomes of this
			FEnv System(Database);
			System.Transaction.GoOnWithAnyClasses(); // a list of Strata's own, which no app has a part in
			if ((Store.Place() != nullptr) && !Store.Place()->WhyNothingGoes(&System).empty())
			{
				return false; // they stay written down, and the operator is told when it takes long (TellWhatStays)
			}
			const FRecordset All = Strata::FEnv(System.Raw())["ir.attachment.going"];
			const FRecordset Batch = Base::Search(All, FDomain{{.Field = "id", .OperatorCode = ST_GT, .Value = FValue(After)}}.OrderBy("id").Limit(200));
			if (Batch.IsEmpty())
			{
				return false;
			}
			After = Batch.Ids().back();
			const std::vector<st_id> Done = RemoveBytes(Batch, Store);
			Base::Unlink(All.Browse(Done.data(), NumberAs<uint32_t>(Done.size())));
			System.Commit();
			return true;
		}
	} // namespace

	void RemoveNotedFiles(FDatabase* Database, int MostLots) noexcept
	{
		// What is written down is looked at again: another server may have been just as quick.
		WithoutThrowing("deleted files could not be cleared away", [&]
		{
			const std::shared_ptr<IFileStore> Store = FileStore();
			st_id After = 0;
			for (int Round = 0; Store && Round < MostLots && RemoveNextLot(Database, *Store, After); ++Round)
			{
			}
		});
	}

} // namespace Strata::Core

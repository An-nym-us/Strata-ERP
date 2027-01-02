// What the model ir.attachment does (ir_attachment.h): a file's bytes go to the file store (src/records/Files.h), its row
// to the database; files nobody saved are cleared away once a day.
#include "Strata/Base.h"
#include "Strata/Model.h"

#include "basics/Crypto.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "records/PictureNotes.h"
#include <base/models/ir_attachment.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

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
		const std::shared_ptr<Core::IFileStore> Store = RequireStore();
		Core::RequireRoomForFiles(Sudo(), Bytes.size());
		Store->Put(Key, 0, Bytes);
		Core::NoteBytesStored(Core::Owner(Env().Raw()), Key);
		const auto Size = NumberAs<int64_t>(Bytes.size());
		const FRecordset All = Sudo();
		return Base::Create(All, All.Env().Vals({{"name", Called}, {"file_size", Size}, {"received", Size}, {"ready", true}, {"store_key", Key}, {"mimetype", All.Env().Hold(Core::KindOfBytes(Bytes.substr(0, 512)).Mime)}}));
	}

	std::string_view FIrAttachment::Bytes_Implementation(int64_t At, int64_t Most)
	{ // one file: reading its fields says so of several
		const FRecordset File = Sudo();
		const int64_t Left = std::max<int64_t>(0, File.Get("received").AsInt() - At);
		const auto Asked = NumberAs<size_t>(std::min(Left, Most));
		std::string const Bytes = RequireStore()->Read(std::string(File.Get("store_key").AsStr()), NumberAs<uint64_t>(At), Asked);
		if (Bytes.size() != Asked)
		{ // part of a file is never handed out as if it were all of it
			throw FError("The file cannot be read right now.");
		}
		return Env().Hold(Bytes);
	}

	std::string_view FIrAttachment::ShownBytes_Implementation(int64_t Most)
	{
		if (Sudo().Get("received").AsInt() > Most)
		{
			throw FError("The picture is too large to be shown.");
		}
		return Env().Hold(Core::WithoutNotes(Base::BytesOf(*this, 0, Most)));
	}

	Strata::FRecordset FIrAttachment::CopyNamingSameBytes_Implementation(FSuper Super, FVals Values)
	{
		// Only code makes files (_by_code): anybody else is refused before a file is read, so whether one is there tells them
		// nothing. The copy names the bytes as any row made does (CreateNamingBytes), and is refused once they are going.
		FRecordset::Browse({}).CheckAccess(EPerm::Create);
		return Super(Values);
	}

	// Whoever may not make files is refused first; the bytes are asked for before the row is made, so that a refusal leaves no
	// row behind. Bytes this work stored are nobody else's to wait for.
	Strata::FRecordset FIrAttachment::CreateNamingBytes_Implementation(FSuper Super, FVals Values)
	{
		FRecordset::Browse({}).CheckAccess(EPerm::Create);
		Core::RequireBytesStillNamed(Core::Owner(Env().Raw()), Core::KeysInValues(Values), {});
		return Super(Values);
	}

	bool FIrAttachment::WriteNamingBytes_Implementation(FSuper Super, FVals Values)
	{
		std::vector<std::string> Keys = Core::KeysInValues(Values);
		// untested (always so): a write that names no bytes would hold the rows and read them again first, and so not be refused
		// as a clash with a change made since they were read; no test writes a file's row so
		if (!Keys.empty())
		{ // what they named before is theirs still: read once the rows are held (which asks first whether they may change
			// them), and before their bytes are held, as a deletion holds them; asked before the write, so that a refusal leaves
			// the rows as they were
			LockForChange();
			const std::vector<std::string> Named = Core::KeysOf(Sudo());
			std::erase_if(Keys, [&](const std::string& Key)
			{ return std::ranges::find(Named, Key) != Named.end(); });
			Core::RequireBytesStillNamed(Core::Owner(Env().Raw()), Keys, Ids());
		}
		return Super(Values);
	}

	void FIrAttachment::ClearUnused_Implementation()
	{
		if (const std::shared_ptr<Core::IFileStore> Store = Core::FileStore())
		{
			Core::TellWhatStays(Sudo().Env(), *Store);
			Store->ClearHalfCopies(std::chrono::system_clock::now() - std::chrono::hours(24));
		}
		// Last, so that the files and their bytes are held for the deletion alone, not while the store is looked through.
		// Taken, not found: a file somebody is handing to a record now is held by them and passed over, and the conditions are
		// asked again of each row as it is taken, so that one saved meanwhile stays (413)
		const FDatetimeValue Yesterday{FDatetimeValue::Now().Micros - Detail::MicrosPerDay};
		// review: deleted for good after a day without a record: that no app, import or document keeps files that way on purpose
		Base::Unlink(Sudo().TakeFree(FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "write_date", .OperatorCode = ST_LT, .Value = FValue(Yesterday)}}));
		Core::Owner(Env().Raw())->AfterCommit.NoteFilesGoing(Core::LotsOfCleanUp); // also when none was found: what could not be cleared before is tried again
	}

} // namespace Strata

// Files over the remote interface: one is added piece by piece, so that a broken connection goes on where it
// stopped, and belongs to nobody until a record is saved that names it. Reading one asks what reading its record asks.
//
//   POST /api/files                {"name", "size"}: says what will come; answers its id and how large a piece may be
//   POST /api/files/<id>/<place>   the bytes from that place on, as application/octet-stream: 256 KB at the least but for the last
//   POST /api/files/<id>/small     the small copy of a picture, made by whoever adds it
//   GET  /api/files/<id>           what is known of it, and how much has arrived
//   GET  /api/files/<id>/content   the file, to be kept; /show: to be looked at, when a browser can do so safely; /small
#include "server/ServerFiles.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "access/PublicDemo.h"
#include "basics/Crypto.h"
#include "basics/Values.h"
#include "login/Auth.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/PublicDemo.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/PostgresConnection.h"
#include <base/models/ir_printer.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		constexpr int64_t MostUnsaved = 200;                                               // files one person has added and not saved on a record
		constexpr const char* NoSuchFile = "there is no such file, or you may not see it"; // the same for both: what is hidden is not told

		// access: whoever asks for one looks first at whose it is (FileOf, MaySee), or counts their own; FileJson tells of a field's value they have read
		FRecordset AllFiles(const FRequest& ClientRequest)
		{
			return Strata::FEnv(ClientRequest.Env()->Raw()).Sudo()["ir.attachment"];
		}

		std::shared_ptr<Core::IFileStore> Store()
		{
			std::shared_ptr<Core::IFileStore> Found = Core::FileStore();
			if (!Found)
			{
				RefuseRequest(503, "this server keeps no files: whoever runs it starts it with --files <folder>");
			}
			return Found;
		}

		// The number a part of a path is written as; -1 when it is no number, or one too large to be an id or a place.
		int64_t NumberIn(const std::string& Text) noexcept
		{
			int64_t Number = -1;
			if (Text.find_first_not_of("0123456789") == std::string::npos)
			{
				std::from_chars(Text.data(), std::to_address(Text.end()), Number);
			}
			return Number;
		}

		// Whether the person may see this field of these records, by its model's and its own name.
		bool MaySeeField(const FRequest& ClientRequest, const std::string& ModelName, const std::string& FieldName, const std::vector<st_id>& Records)
		{
			FModelClass* Model = ClientRequest.Env()->ModelRegistry->Get(Core::FindPermanentName(ModelName));
			const Core::FField* const Field = (Model != nullptr) ? Core::FieldNamedInFile(ClientRequest.Env(), Model, FieldName) : nullptr;
			if ((Field == nullptr) || !IsVisibleToUser(Model, *Field))
			{
				return false;
			}
			try
			{
				Core::RequireRight(ClientRequest.Env(), Model, ST_PERM_READ);
				Core::RequireRows(ClientRequest.Env(), Model, ST_PERM_READ, Records);
				// Whoever may see that a document waits for a printer may not always see what is on it.
				const FRecordset Printed = AllFiles(ClientRequest).Env()[FIrPrinterJob::_name];
				return ModelName != FIrPrinterJob::_name || std::ranges::all_of(Records, [&](st_id Id)
				{ return Base::MayFetchPrinted(Printed.Browse({Id}), ClientRequest.Env()->Who.Uid); });
			}
			catch (const FFault&)
			{          // untested: the database failed as it was asked, which says nothing of what the person may see
				throw; // untested: as above
			}
			catch (const FError&)
			{
				return false;
			}
		}

		// review: who may see files. A file is seen by whoever may see the field of the record it is on; one that is on no
		// record yet, by the person adding it. The records of many files are asked about together, once for each field.
		bool MaySee(const FRequest& ClientRequest, const FRecordset& Files)
		{
			std::map<std::pair<std::string, std::string>, std::vector<st_id>> Records; // by model and field
			for (const FRecordset&& File : Files)
			{
				if (!File.Get("res_model").IsNull())
				{
					Records[{std::string(File.Get("res_model").AsStr()), std::string(File.Get("res_field").AsStr())}].push_back(File.Get("res_id").AsInt());
				}
				else if (File.Related("create_uid").Id() != ClientRequest.Env()->Who.Uid)
				{
					return false;
				}
			}
			return std::ranges::all_of(Records, [&](const auto& One)
			{ return MaySeeField(ClientRequest, One.first.first, One.first.second, One.second); });
		}

		FRecordset FileOf(const FRequest& ClientRequest, const std::string& Number)
		{
			const FRecordset File = AllFiles(ClientRequest).Browse({NumberIn(Number)}).Exists();
			if (File.IsEmpty() || !MaySee(ClientRequest, File))
			{
				RefuseRequest(404, NoSuchFile);
			}
			return File;
		}

		void RefuseSaved(const FRecordset& File)
		{
			if (!File.Get("res_model").IsNull())
			{
				RefuseRequest(409, "the file is saved and cannot be changed: add a new one");
			}
		}

		// The file being added, by the person adding it, before any record has it.
		FRecordset FileBeingAdded(const FRequest& ClientRequest, const std::string& Number)
		{
			const FRecordset File = FileOf(ClientRequest, Number);
			RefuseSaved(File);
			return File;
		}

	} // namespace

	std::string UnsavedFilesKey(st_id Whose)
	{
		return "unsaved files of " + std::to_string(Whose);
	}

	void RequireFilesSeen(const FRequest& ClientRequest, const std::vector<st_id>& Ids)
	{
		const std::set<st_id> Asked(Ids.begin(), Ids.end());
		const std::vector<st_id> Each(Asked.begin(), Asked.end());
		const FRecordset Files = AllFiles(ClientRequest).Browse(Each.data(), NumberAs<uint32_t>(Each.size())).Exists();
		if (Files.Num() != Each.size() || !MaySee(ClientRequest, Files))
		{
			Core::RefuseFile();
		}
	}

	void RefuseTooManyUnsaved(const FRequest& ClientRequest, int64_t Size)
	{
		Store();
		// One at a time, on every server of the database: requests sent at once would each see the files of none of the others,
		// and all of them fit (500). Kept until this one is saved, or refused.
		// In a public demo everybody's count together: they share its part of the disk.
		AllFiles(ClientRequest).Env().LockKey(UnsavedFilesKey(Core::GPublicDemo ? 0 : ClientRequest.Env()->Who.Uid));
		const FDomain Theirs = Core::GPublicDemo ? FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = FValue()}}
		                                         : FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "create_uid", .OperatorCode = ST_EQ, .Value = FValue::Ref(ClientRequest.Env()->Who.Uid)}};
		const FRecordset Unsaved = Base::Search(AllFiles(ClientRequest), Theirs);
		int64_t Together = Size;
		for (const FRecordset&& One : Unsaved)
		{
			Together += One.Get("file_size").AsInt();
		}
		const int64_t Each = Strata::FEnv(ClientRequest.Env()->Raw()).Setting("unsaved_files_mb").AsInt() * 1024 * 1024; // the administrator's
		const auto Of = NumberAs<int64_t>(Core::MostBytesOfFiles());
		// A file counts from when it is begun: nobody is to take all the room there is by saying that much will come.
		const int64_t Share = Of > 0 ? std::min(Each, Of / 4) : Each;
		const int64_t MostBytes = Core::GPublicDemo ? std::min(Share, MostDemoFiles()) : Share;
		if (Unsaved.Num() >= MostUnsaved || Together > MostBytes)
		{
			RefuseRequest(429, "you have added many files without saving them: save the records they are for, or wait a day");
		}
	}

	void RequireRoomFor(const FRequest& ClientRequest, uint64_t Bytes)
	{
		try
		{
			Core::RequireRoomForFiles(AllFiles(ClientRequest), Bytes);
		}
		catch (const Core::FStoreFull& Problem)
		{
			RefuseRequest(507, Problem.what());
		}
	}

	namespace
	{

		// What GET /api/files/<id> and every step of adding a file answer: the file (FileJson), how many of its bytes have
		// arrived, and whether all have. Only for whoever may see the file (MaySee).
		FJson Added(const FRequest& ClientRequest, const FRecordset& File)
		{
			FJson Out = FileJson(ClientRequest, File.Id());
			Out["received"] = File.Get("received").AsInt();
			Out["ready"] = File.Get("ready").AsBool();
			return Out;
		}

		// All of it has arrived: what it is can be told.
		void FinishFile(const FRecordset& File, const Core::IFileStore& Files)
		{
			const std::string Start = Files.Read(std::string(File.Get("store_key").AsStr()), 0, 512);
			Base::Write(File, File.Env().Vals({{"ready", true}, {"mimetype", Core::KindOfBytes(Start).Mime}}));
		}

		// A file store that is full or away is the server's trouble, said in plain words; records are saved all the same.
		template <class T>
		void Keep(const T& Work)
		{
			try
			{
				Work();
			}
			catch (const Core::FStoreFull& Problem)
			{
				RefuseRequest(507, Problem.what());
			}
			catch (const FError& Problem)
			{
				if (Core::IsConnectionLost(Problem)) // untested (never so): a connection that breaks just as the bytes were put away
				{
					throw; // untested: as above. Not 503, after which nothing was done: that is not known
				}
				RefuseRequest(503, Problem.what());
			}
		}

		// POST /api/files, {"name", "size"}: any signed-in person starts adding a file of at most 2 GB, theirs alone until a
		// record has it, and is told its id and the size of the pieces to send; refused while they hold too many unsaved.
		FJson StartFile(const FRequest& ClientRequest, const std::string& Body)
		{
			const FJson In = ParseBody(Body);
			RefuseUnknownKeys(In, {"name", "size"}, "files");
			const auto Files = Store();
			const FJson Name = In.value("name", FJson());
			const FJson Said = In.value("size", FJson());
			if (!Name.is_string() || Name.get_ref<const std::string&>().empty() || !Said.is_number_unsigned())
			{
				RefuseRequest(400, R"(say what the file is: {"name": "plan.pdf", "size": 12345})");
			}
			if (Name.get_ref<const std::string&>().size() > Core::MostFileNameBytes)
			{
				RefuseRequest(400, "a file's name is " + std::to_string(Core::MostFileNameBytes) + " bytes at the most");
			}
			const uint64_t Size = Said.get<uint64_t>();
			if (Size > Core::MostFileBytes)
			{
				RefuseRequest(413, "a file may be 2 GB at the most");
			}
			RefuseTooManyUnsaved(ClientRequest, NumberAs<int64_t>(Size));
			const FRecordset All = AllFiles(ClientRequest);
			if (Core::MostBytesOfFiles() > 0)
			{
				All.Env().LockKey(FileRoomKey); // always after the person's own key (RefuseTooManyUnsaved)
			}
			RequireRoomFor(ClientRequest, Size);
			const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
			Core::NoteBytesStored(Core::Owner(All.Env().Raw()), Key); // its pieces come later; none are kept if it is taken back
			const FRecordset File = Base::Create(All, All.Env().Vals({{"name", Name.get_ref<const std::string&>()}, {"file_size", NumberAs<int64_t>(Size)}, {"store_key", Key}}));
			if (Size == 0)
			{
				Keep([&]
				{
					Files->Put(Key, 0, "");
					FinishFile(File, *Files);
				});
			}
			FJson Out = Added(ClientRequest, File);
			Out["piece"] = Core::FilePieceBytes;
			return Out;
		}

		// POST /api/files/<id>/<place>: the next piece of a file, by the person adding it. The file's row is kept first and read
		// again: of two that send the same place at once the second is told where the next piece starts, and none is written
		// into a file that was saved meanwhile.
		// speed: the row is kept while the store writes, which can take long in a bucket; only its adder ever waits for it
		FJson TakePiece(const FRequest& ClientRequest, const FRecordset& File, int64_t At, const std::string& Body)
		{
			File.LockForChange();
			RefuseSaved(File);
			const int64_t Received = File.Get("received").AsInt();
			const int64_t Size = File.Get("file_size").AsInt();
			// Measured from the size back: a place as far as a number goes is past it, where one added to it would overflow.
			if (Body.empty() || Body.size() > Core::FilePieceBytes || NumberAs<int64_t>(Body.size()) > Size - At)
			{
				RefuseRequest(400, "a piece is 1 to " + std::to_string(Core::FilePieceBytes) + " bytes, and lies within the size that was said");
			}
			if (At != Received)
			{
				RefuseRequest(409, "the next piece starts at " + std::to_string(Received));
			}
			// In a bucket each piece is an object, and a file of very many costs a request for each whenever it is read or deleted (551).
			if (Body.size() < Core::LeastPieceBytes && NumberAs<int64_t>(Body.size()) < Size - At)
			{
				RefuseRequest(400, "a piece is at least " + std::to_string(Core::LeastPieceBytes) + " bytes, unless it is the end of the file");
			}
			const int64_t Upto = At + NumberAs<int64_t>(Body.size());
			const auto Files = Store();
			Keep([&]
			{
				Core::RequireRoomForFiles(File, 0); // it counts already
				Files->Put(std::string(File.Get("store_key").AsStr()), NumberAs<uint64_t>(At), Body);
				Base::Write(File, File.Env().Vals({{"received", Upto}}));
				if (Upto == Size)
				{
					FinishFile(File, *Files);
				}
			});
			return Added(ClientRequest, File);
		}

		// POST /api/files/<id>/small: the person adding a file gives its small copy, a picture the client made, once; a file
		// a record has already is not changed.
		FJson TakeSmall(const FRequest& ClientRequest, const FRecordset& File, const std::string& Body)
		{
			if (Body.size() > Core::MostSmallBytes || !Core::KindOfBytes(Body).bPicture)
			{
				RefuseRequest(400, "the small copy is a picture of " + std::to_string(Core::MostSmallBytes) + " bytes at the most");
			}
			Store(); // a server without one says so first
			bool bAdded = false;
			Keep([&]
			{ bAdded = Core::AddSmallCopy(File, Body); });
			if (!bAdded)
			{
				RefuseRequest(409, "the file has its small copy already");
			}
			return Added(ClientRequest, File);
		}

		// A file's name for the header of its answer, as RFC 6266 writes one of any language.
		std::string NameForHeader(std::string_view Name)
		{
			std::string Out;
			for (const char One : Name)
			{
				const bool bPlain = (std::isalnum(NumberCutTo<unsigned char>(One)) != 0) || One == '_' || One == '.' || One == '-';
				Out += bPlain ? std::string(1, One) : "%" + Core::Crypto::Hex(std::string_view(&One, 1));
			}
			return Out;
		}

		// What a browser is told of a file a stranger may have made: nothing in it runs, nothing is guessed.
		FReply SendFile(const FRecordset& File, const std::string& What, const FHeaders& In)
		{
			const auto Files = Store();
			const bool bSmall = What == "small" && !File.Get("small_key").IsNull();
			const std::string Key(File.Get(bSmall ? "small_key" : "store_key").AsStr());
			const Core::FFileKind Kind = Core::KindOfBytes(Files->Read(Key, 0, 512));
			const bool bInside = Kind.bShown && (What != "content") && (What != "small" || Kind.bPicture);
			FReply Out;
			// Of the bytes, whose key it is made from, not of the row: a database that was brought back gives the same number again.
			const std::string Mark = "\"" + Core::Crypto::Sha256Hex(Key).substr(0, 16) + "\"";
			// A browser keeps it and asks each time whether it still may show it: a file never changes, the right to see it may.
			// review: which uploaded kinds a browser may show inside this address, by their first bytes, and that a PDF gets weaker page rules
			Out.Headers = {{"Content-Type", bInside ? Kind.Mime : "application/octet-stream"},
			               {"Content-Disposition", std::string(bInside ? "inline" : "attachment") + "; filename*=UTF-8''" + NameForHeader(File.Get("name").AsStr())},
			               {"Cache-Control", "private, no-cache"},
			               {"ETag", Mark},
			               {"Content-Security-Policy", Kind.Mime == "application/pdf" ? "frame-ancestors 'self'" : "default-src 'none'; style-src 'unsafe-inline'; media-src 'self'; img-src 'self'; frame-ancestors 'self'; sandbox"}};
			if (std::ranges::find(In, FHeaders::value_type("If-None-Match", Mark)) != In.end())
			{
				Out.Status = 304;
				return Out;
			}
			Out.Size = NumberAs<uint64_t>(File.Get("file_size").AsInt());
			Out.Read = [Files, Asked = std::string(Key)](uint64_t At, size_t Most)
			{ return Files->Read(Asked, At, Most); };
			if (bSmall)
			{
				std::string Whole = Files->Read(Key, 0, Core::MostSmallBytes);
				Out.Size = Whole.size();
				Out.Read = [Held = std::move(Whole)](uint64_t At, size_t Most)
				{ return Held.substr(NumberAs<size_t>(At), Most); };
			}
			return Out;
		}

	} // namespace

	FJson FileJson(const FRequest& ClientRequest, st_id Id)
	{
		const FRecordset File = AllFiles(ClientRequest).Browse({Id});
		return FJson{{"id", Id}, {"name", std::string(File.Get("name").AsStr())}, {"kind", std::string(File.Get("mimetype").AsStr())}, {"size", File.Get("file_size").AsInt()}, {"small", !File.Get("small_key").IsNull()}};
	}

	FReply AnswerFiles(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body, const FHeaders& In)
	{
		FRequest ClientRequest(Who);
		const std::string What = Parts.size() == 4 ? Parts.at(3) : "";
		if (bPost && Parts.size() == 2)
		{
			const FJson Out = StartFile(ClientRequest, Body);
			ClientRequest.KeepChanges();
			return Reply(Out);
		}
		if (bPost && (What == "small" || NumberIn(What) >= 0))
		{
			const FRecordset File = FileBeingAdded(ClientRequest, Parts.at(2));
			const FJson Out = What == "small" ? TakeSmall(ClientRequest, File, Body) : TakePiece(ClientRequest, File, NumberIn(What), Body);
			ClientRequest.KeepChanges();
			return Reply(Out);
		}
		if (!bPost && Parts.size() == 3)
		{
			return Reply(Added(ClientRequest, FileOf(ClientRequest, Parts.at(2))));
		}
		if (!bPost && (What == "content" || What == "show" || What == "small"))
		{
			const FRecordset File = FileOf(ClientRequest, Parts.at(2));
			if (!File.Get("ready").AsBool())
			{
				RefuseRequest(404, NoSuchFile);
			}
			return SendFile(File, What, In);
		}
		RefuseRequest(404, "nothing lives here; files are at /api/files/<id>/content");
	}

} // namespace Strata::Server

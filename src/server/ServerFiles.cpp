// Files over the remote interface: one is added piece by piece, so that a broken connection goes on where it
// stopped, and belongs to nobody until a record is saved that names it. Reading one asks what reading its record asks.
//
//   POST /api/files                {"name", "size"}: says what will come; answers its id and how large a piece may be
//   POST /api/files/<id>/<place>   the bytes from that place on, as application/octet-stream
//   POST /api/files/<id>/small     the small copy of a picture, made by whoever adds it
//   GET  /api/files/<id>           what is known of it, and how much has arrived
//   GET  /api/files/<id>/content   the file, to be kept; /show: to be looked at, when a browser can do so safely; /small
#include "server/ServerFiles.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "models/Registry.h"
#include "records/Files.h"
#include "server/ServerInput.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <memory>

namespace Strata::Server
{

	namespace
	{

		constexpr int64_t MostUnsaved = 200;                                               // files one person has added and not saved on a record
		constexpr const char* NoSuchFile = "there is no such file, or you may not see it"; // the same for both: what is hidden is not told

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
		int64_t NumberIn(const std::string& Text)
		{
			int64_t Number = -1;
			if (Text.find_first_not_of("0123456789") == std::string::npos)
			{
				std::from_chars(Text.data(), Text.data() + Text.size(), Number);
			}
			return Number;
		}

		// review: who may see a file. A file is seen by whoever may see the field of the record it is on; one that is
		// on no record yet, by the person adding it.
		bool MaySee(const FRequest& ClientRequest, const FRecordset& File)
		{
			if (File.Get("res_model").IsNull())
			{
				return File.Related("create_uid").Id() == ClientRequest.Env()->Who.Uid;
			}
			FModelClass* Model = ClientRequest.Env()->ModelRegistry->Get(Core::FindPermanentName(File.Get("res_model").AsStr()));
			const Core::FField* const Field = Model ? Model->FieldNamed(Core::FindPermanentName(File.Get("res_field").AsStr())) : nullptr;
			if (!Field || !IsVisibleToUser(Model, *Field))
			{
				return false;
			}
			try
			{
				Core::RequireRight(ClientRequest.Env(), Model, ST_PERM_READ);
				Core::RequireRows(ClientRequest.Env(), Model, ST_PERM_READ, {File.Get("res_id").AsInt()});
				return true;
			}
			catch (const FError&)
			{
				return false;
			}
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

		// The file being added, by the person adding it, before any record has it.
		FRecordset FileBeingAdded(const FRequest& ClientRequest, const std::string& Number)
		{
			const FRecordset File = FileOf(ClientRequest, Number);
			if (!File.Get("res_model").IsNull())
			{
				RefuseRequest(409, "the file is saved and cannot be changed: add a new one");
			}
			return File;
		}

	} // namespace

	void RefuseTooManyUnsaved(const FRequest& ClientRequest, int64_t Size)
	{
		Store();
		const FRecordset Unsaved = Base::Search(AllFiles(ClientRequest), FDomain{{"res_model", ST_EQ, FValue()}, {"create_uid", ST_EQ, FValue::Ref(ClientRequest.Env()->Who.Uid)}});
		int64_t Together = Size;
		for (const FRecordset One : Unsaved)
		{
			Together += One.Get("file_size").AsInt();
		}
		const int64_t MostBytes = Strata::FEnv(ClientRequest.Env()->Raw()).Setting("unsaved_files_mb").AsInt() * 1024 * 1024; // the administrator's
		if (Unsaved.Num() >= MostUnsaved || Together > MostBytes)
		{
			RefuseRequest(429, "you have added many files without saving them: save the records they are for, or wait a day");
		}
	}

	namespace
	{

		// What GET /api/files/<id> and every step of adding a file answer: the file (FileJson), how many of its bytes have
		// arrived, and whether all have. Only for whoever may see the file (MaySee).
		FJson Added(FRequest& ClientRequest, const FRecordset& File)
		{
			FJson Out = FileJson(ClientRequest, File.Id());
			Out["received"] = File.Get("received").AsInt();
			Out["ready"] = File.Get("ready").AsBool();
			return Out;
		}

		// All of it has arrived: what it is can be told.
		void FinishFile(const FRecordset& File, Core::IFileStore& Files)
		{
			const std::string Start = Files.Read(std::string(File.Get("store_key").AsStr()), 0, 512);
			Base::Write(File, File.Env().Vals({{"ready", true}, {"mimetype", Core::KindOfBytes(Start).Mime}}));
		}

		// A file store that is full or away is the server's trouble, said in plain words; records are saved all the same.
		template <class T>
		void Keep(T&& Work)
		{
			try
			{
				Work();
			}
			catch (const Core::FStoreFull& Problem) // untested (always so): no test fills a disk
			{
				RefuseRequest(507, Problem.what()); // untested: as above
			}
			catch (const FError& Problem)
			{
				RefuseRequest(503, Problem.what());
			}
		}

		// POST /api/files, {"name", "size"}: any signed-in person starts adding a file of at most 2 GB, theirs alone until a
		// record has it, and is told its id and the size of the pieces to send; refused while they hold too many unsaved.
		FJson StartFile(FRequest& ClientRequest, const std::string& Body)
		{
			const FJson In = ParseBody(Body);
			RefuseUnknownKeys(In, {"name", "size"}, "files");
			const auto Files = Store();
			const FJson Name = In.value("name", FJson()), Said = In.value("size", FJson());
			if (!Name.is_string() || Name.get_ref<const std::string&>().empty() || !Said.is_number_unsigned())
			{
				RefuseRequest(400, "say what the file is: {\"name\": \"plan.pdf\", \"size\": 12345}");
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
			RefuseTooManyUnsaved(ClientRequest, static_cast<int64_t>(Size));
			const FRecordset All = AllFiles(ClientRequest);
			const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
			const FRecordset File = Base::Create(All, All.Env().Vals({{"name", Name.get_ref<const std::string&>()}, {"file_size", static_cast<int64_t>(Size)}, {"store_key", Key}}));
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

		// review: an upload in pieces: a piece sent twice, out of order, or after the last
		FJson TakePiece(FRequest& ClientRequest, const FRecordset& File, int64_t At, const std::string& Body)
		{
			const int64_t Received = File.Get("received").AsInt(), Size = File.Get("file_size").AsInt();
			// Measured from the size back: a place as far as a number goes is past it, where one added to it would overflow.
			if (Body.empty() || Body.size() > Core::FilePieceBytes || static_cast<int64_t>(Body.size()) > Size - At)
			{
				RefuseRequest(400, "a piece is 1 to " + std::to_string(Core::FilePieceBytes) + " bytes, and lies within the size that was said");
			}
			if (At != Received)
			{
				RefuseRequest(409, "the next piece starts at " + std::to_string(Received));
			}
			const int64_t Upto = At + static_cast<int64_t>(Body.size());
			const auto Files = Store();
			Keep([&]
			{
				Files->Put(std::string(File.Get("store_key").AsStr()), static_cast<uint64_t>(At), Body);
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
		FJson TakeSmall(FRequest& ClientRequest, const FRecordset& File, const std::string& Body)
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
				const bool bPlain = std::isalnum(static_cast<unsigned char>(One)) || One == '_' || One == '.' || One == '-';
				Out += bPlain ? std::string(1, One) : "%" + Core::Crypto::Hex(std::string_view(&One, 1));
			}
			return Out;
		}

		// review: what a browser is told of a file a stranger may have made: nothing in it runs, nothing is guessed
		FReply SendFile(const FRecordset& File, const std::string& What, const FHeaders& In)
		{
			const auto Files = Store();
			const bool bSmall = What == "small" && !File.Get("small_key").IsNull();
			const std::string Key(File.Get(bSmall ? "small_key" : "store_key").AsStr());
			const Core::FFileKind Kind = Core::KindOfBytes(Files->Read(Key, 0, 512));
			const bool bInside = Kind.bShown && (What != "content") && (What != "small" || Kind.bPicture);
			FReply Out;
			const std::string Mark = "\"" + std::to_string(File.Id()) + (bSmall ? "s\"" : "\"");
			// A browser keeps it and asks each time whether it still may show it: a file never changes, the right to see it may.
			Out.Headers = {{"Content-Type", bInside ? Kind.Mime : "application/octet-stream"},
			               {"Content-Disposition", std::string(bInside ? "inline" : "attachment") + "; filename*=UTF-8''" + NameForHeader(File.Get("name").AsStr())},
			               {"Cache-Control", "private, no-cache"},
			               {"ETag", Mark},
			               {"Content-Security-Policy", Kind.Mime == "application/pdf" ? "frame-ancestors 'self'" : "default-src 'none'; style-src 'unsafe-inline'; media-src 'self'; img-src 'self'; frame-ancestors 'self'; sandbox"}};
			if (std::find(In.begin(), In.end(), FHeaders::value_type("If-None-Match", Mark)) != In.end())
			{
				Out.Status = 304;
				return Out;
			}
			Out.Size = static_cast<uint64_t>(File.Get("file_size").AsInt());
			Out.Read = [Files, Key](uint64_t At, size_t Most)
			{ return Files->Read(Key, At, Most); };
			if (bSmall)
			{
				const std::string Whole = Files->Read(Key, 0, Core::MostSmallBytes);
				Out.Size = Whole.size();
				Out.Read = [Whole](uint64_t At, size_t Most)
				{ return Whole.substr(static_cast<size_t>(At), Most); };
			}
			return Out;
		}

	} // namespace

	FJson FileJson(FRequest& ClientRequest, st_id Id)
	{
		const FRecordset File = AllFiles(ClientRequest).Browse({Id});
		return FJson{{"id", Id}, {"name", std::string(File.Get("name").AsStr())}, {"kind", std::string(File.Get("mimetype").AsStr())}, {"size", File.Get("file_size").AsInt()}, {"small", !File.Get("small_key").IsNull()}};
	}

	FReply AnswerFiles(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body, const FHeaders& In)
	{
		FRequest ClientRequest(Who);
		const std::string What = Parts.size() == 4 ? Parts[3] : "";
		if (bPost && Parts.size() == 2)
		{
			const FJson Out = StartFile(ClientRequest, Body);
			ClientRequest.KeepChanges();
			return Reply(Out);
		}
		if (bPost && (What == "small" || NumberIn(What) >= 0))
		{
			const FRecordset File = FileBeingAdded(ClientRequest, Parts[2]);
			const FJson Out = What == "small" ? TakeSmall(ClientRequest, File, Body) : TakePiece(ClientRequest, File, NumberIn(What), Body);
			ClientRequest.KeepChanges();
			return Reply(Out);
		}
		if (!bPost && Parts.size() == 3)
		{
			return Reply(Added(ClientRequest, FileOf(ClientRequest, Parts[2])));
		}
		if (!bPost && (What == "content" || What == "show" || What == "small"))
		{
			const FRecordset File = FileOf(ClientRequest, Parts[2]);
			if (!File.Get("ready").AsBool())
			{
				RefuseRequest(404, NoSuchFile);
			}
			return SendFile(File, What, In);
		}
		RefuseRequest(404, "nothing lives here; files are at /api/files/<id>/content");
	}

} // namespace Strata::Server

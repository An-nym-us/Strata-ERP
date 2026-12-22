// Files on records: adding one piece by piece, whose it is, who may see it, and that its bytes go with it.
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>
#include <base/models/ir_config_parameter.h>
#include "records/Files.h"

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <thread>

using namespace Strata;

// Papers everybody inside may see and salespeople may change, with files of each kind: a picture, one file, several,
// and one only a sales manager sees.
namespace
{
	struct FPaper : TModel<FPaper>
	{
		static constexpr auto _name = "tpaper.paper";
		static constexpr auto _description = "Paper";
		FChar Name = Char("name");
		FMany2one Photo = Image("photo");
		FMany2one Contract = File("contract");
		FMany2many Papers = Files("papers");
		FMany2many Drafts = Files("drafts");
		FMany2one Hidden = File("hidden").Groups("sale.group_sale_manager");
	};
} // namespace

STRATA_STATIC_APP(AppTpaper, "tpaper", "1.0", "sale")
{
	App.Register<FPaper>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "paper_user,paper,model_tpaper_paper,base.group_user,1,0,0,0\n"
	                                         "paper_sales,paper,model_tpaper_paper,sale.group_sale_salesman,1,1,1,1\n");
}

namespace
{
	const std::string PngStart("\x89PNG\r\n\x1a\n picture", 16);

	// The sales world with papers, files kept in a folder of the test's own, and a login for each kind of person.
	struct FPaperWorld : FLoginWorld
	{
		const FKeptFiles Files;
		const std::filesystem::path& Folder = Files.Folder;
		Server::FHeaders AsSal, AsNia, AsEva, AsAdmin;
		st_id Paper = 0;
		FPaperWorld()
			: FLoginWorld(true, {"sale", "tpaper"})
		{
			AsSal = LogIn("sal", SalPw);
			AsNia = LogIn("nia", NiaPw);
			AsEva = LogIn("eva", EvaPw);
			AsAdmin = LogIn("admin", AdminPw);
			Paper = NewPaper({{"name", "one"}});
		}
		FPaperWorld(const FPaperWorld&) = delete;
		FPaperWorld& operator=(const FPaperWorld&) = delete;

		st_id NewPaper(const FJsonDoc& Values) const
		{
			return On(AsSal, "tpaper.paper", "create", {{"values", Values}}).Body.value("id", st_id(0));
		}
		FRemote Change(const Server::FHeaders& Who, const FJsonDoc& Values) const
		{
			return On(Who, "tpaper.paper", "write", {{"ids", {Paper}}, {"values", Values}});
		}
		FJsonDoc Held(const char* Field) const
		{
			return On(AsAdmin, "tpaper.paper", "read", {{"ids", {Paper}}, {"fields", {Field}}}).Body["records"][0][Field];
		}
		// How many files the store holds.
		int Kept() const
		{
			return Files.Count();
		}
	};

	// What a request about a file is answered: its status, and for a file its bytes.
	struct FGot
	{
		int Status;
		std::string Body;
		Server::FReply Reply;
	};
	FGot Get(const Server::FHeaders& Who, st_id Id, const std::string& What = "content", const Server::FHeaders& More = {})
	{
		Server::FHeaders Sent = Who;
		Sent.insert(Sent.end(), More.begin(), More.end());
		Server::FReply Reply = Server::Handle("GET", "/api/files/" + std::to_string(Id) + "/" + What, "", Sent);
		const std::string Bytes = Reply.Read ? Reply.Read(0, static_cast<size_t>(Reply.Size)) : Reply.Body;
		return {Reply.Status, Bytes, Reply};
	}
	int Send(const Server::FHeaders& Who, st_id Id, const std::string& Place, const std::string& Bytes)
	{
		return Server::Handle("POST", "/api/files/" + std::to_string(Id) + "/" + Place, Bytes, Who).Status;
	}
	FRemote Begin(const Server::FHeaders& Who, const std::string& Name, size_t Size)
	{
		return AskAs(Who, "POST", "/api/files", {{"name", Name}, {"size", Size}});
	}
	// Adds a whole file and gives its id.
	st_id Add(const Server::FHeaders& Who, const std::string& Bytes, const std::string& Name = "plan.txt")
	{
		const st_id Id = Begin(Who, Name, Bytes.size()).Body["id"];
		CHECK_EQ(Bytes.empty() ? 200 : Send(Who, Id, "0", Bytes), 200);
		return Id;
	}
	// One change of a list: 4 puts a record in, 3 takes it out.
	FJsonDoc Command(int What, st_id Id)
	{
		return FJsonDoc::array({What, Id});
	}
	int64_t Rows(const char* Model)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env[Model], FDomain()); });
		return Count;
	}
} // namespace

static void AddingTests()
{
	Run("files: one arrives in pieces, goes on where it stopped, and is read as it was sent", []
	{
		const FPaperWorld World;
		const FRemote Begun = Begin(World.AsSal, "Plan \u00e9 1.txt", 11);
		const st_id Id = Begun.Body["id"];
		CHECK_EQ(Begun.Body["piece"], FJsonDoc(8 * 1024 * 1024));
		CHECK_EQ(Send(World.AsSal, Id, "0", "hello "), 200);
		CHECK_EQ(Get(World.AsSal, Id).Status, 404); // half a file is not shown to anybody
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Id}}).Status, 422);
		CHECK_EQ(Send(World.AsSal, Id, "0", "HELLO "), 409);
		CHECK_EQ(Send(World.AsSal, Id, "7", "orld"), 409);
		CHECK_EQ(Send(World.AsSal, Id, "6", "world!"), 400); // one byte more than was said
		CHECK_EQ(Send(World.AsSal, Id, "6", ""), 400);
		CHECK_EQ(AskAs(World.AsSal, "GET", "/api/files/" + std::to_string(Id)).Body["received"], FJsonDoc(6));
		CHECK_EQ(Send(World.AsSal, Id, "6", "world"), 200);
		CHECK_EQ(AskAs(World.AsSal, "GET", "/api/files/" + std::to_string(Id)).Body, (FJsonDoc{{"id", Id}, {"name", "Plan \u00e9 1.txt"}, {"kind", "text/plain; charset=utf-8"}, {"size", 11}, {"small", false}, {"received", 11}, {"ready", true}}));
		const FGot Got = Get(World.AsSal, Id);
		CHECK_EQ(Got.Body, std::string("hello world"));
		CHECK_EQ(Got.Reply.Read(6, 3), std::string("wor"));
		CHECK_EQ(Got.Reply.Header("Content-Disposition"), std::string("attachment; filename*=UTF-8''Plan%20%c3%a9%201.txt"));
	});
	Run("files: an app makes one and reads it in pieces; it belongs to nobody's record until it is given to one", []
	{
		const FPaperWorld World;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Made = Base::AddFile(Env, "a.png", PngStart);
			CHECK(Made.Get("mimetype").AsStr() == "image/png" && Made.Get("file_size").AsInt() == 16 && Made.Get("res_model").IsNull());
			CHECK_EQ(Base::BytesOf(Made, 0, 100), PngStart);
			CHECK_EQ(Base::BytesOf(Made, 8, 4), PngStart.substr(8, 4));
			CHECK(Base::BytesOf(Made, 15, 5) == "e" && Base::BytesOf(Made, 16, 5).empty() && Base::BytesOf(Made, 99, 5).empty() && Base::BytesOf(Made, 0, 0).empty());
			Base::Write(Env["tpaper.paper"].Browse({World.Paper}), Env.Vals({{"photo", FValue::Ref(Made.Id())}}));
			CHECK_EQ(Made.Get("res_model").AsStr(), "tpaper.paper");
			CHECK_ERROR("a file's name is 1024 bytes at the most", Base::AddFile(Env, std::string(1025, 'n'), "b"));
			CHECK_EQ(Base::AddFile(Env, std::string(1024, 'n'), "b").Get("name").AsStr().size(), size_t(1024));
			const FRecordset Nothing = Base::AddFile(Env, "", "");
			CHECK(Base::BytesOf(Nothing, 0, 10).empty() && Nothing.Get("file_size").AsInt() == 0);
			Core::SetFileStore(nullptr);
			CHECK_ERROR("keeps no files", Base::AddFile(Env, "a", "b"));
			CHECK_ERROR("keeps no files", Base::BytesOf(Made, 0, 1));
			Core::SetFileStore(Core::OpenFolderStore(World.Folder.string()));
		});
	});
	Run("files: a store that cannot keep or find a file says so, and an app reads one file at a time", []
	{
		const FPaperWorld World;
		std::ofstream(World.Folder / "plain") << "not a folder";
		CHECK_ERROR("cannot be used", Core::OpenFolderStore((World.Folder / "plain").string()));
		const std::string Key(64, 'a');
		for (const std::string& NotKey : {Key.substr(1), Key + "a", Key.substr(2) + "..", "../" + Key.substr(3), Key.substr(1) + "A"})
		{ // only keys the store made, which name no other place
			CHECK_ERROR("not the key", Core::FileStore()->Read(NotKey, 0, 1));
		}
		AsSystem([&](FEnv& Env)
		{
			const FRecordset One = Base::AddFile(Env, "a.txt", "one"), Two = Base::AddFile(Env, "b.txt", "two");
			CHECK_ERROR("expected one record", Base::BytesOf(One | Two, 0, 3));
			for (const auto& Entry : std::filesystem::directory_iterator(World.Folder))
			{
				std::filesystem::remove_all(Entry.path());
			}
			CHECK_ERROR("cannot be read", Base::BytesOf(One, 0, 3));
			for (int Nth = 0; Nth < 256; ++Nth)
			{ // where every folder of the store would go there is a file
				std::ofstream(World.Folder / std::format("{:02x}", Nth)) << "in the way";
			}
			CHECK_ERROR("cannot be kept", Base::AddFile(Env, "c.txt", "three"));
		});
	});
	Run("files: what is asked for wrongly is refused, and a server without a store keeps none", []
	{
		const FPaperWorld World;
		CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", ""}, {"size", 1}}).Status, 400);
		CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", "a"}}).Status, 400);
		CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", "a"}, {"size", -1}}).Status, 400);
		CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"size", 1}}).Status, 400);
		CHECK_EQ(AskAs(World.AsSal, "POST", "/api/files", {{"name", 5}, {"size", 1}}).Status, 400);
		CHECK_EQ(Begin(World.AsSal, "big", Core::MostFileBytes + 1).Status, 413);
		CHECK_EQ(Begin(World.AsSal, "big", Core::MostFileBytes).Status, 200);
		CHECK_EQ(AskAs({}, "POST", "/api/files", {{"name", "a"}, {"size", 1}}).Status, 401);
		const st_id Id = Add(World.AsSal, "text");
		CHECK_EQ(Get(World.AsSal, Id, "other").Status, 404);
		CHECK_EQ(Send(World.AsSal, Id, "other", "x"), 404);
		CHECK_EQ(Get(World.AsSal, Id + 1000).Status, 404);
		const st_id Empty = Add(World.AsSal, "");
		CHECK_EQ(Get(World.AsSal, Empty).Status, 200);
		Core::SetFileStore(nullptr);
		CHECK_EQ(Begin(World.AsSal, "a", 1).Status, 503);
		CHECK_EQ(Get(World.AsSal, Id).Status, 503);
		CHECK_EQ(World.Change(World.AsSal, {{"name", "saved all the same"}}).Status, 200);
	});
	Run("files: what is asked for at the edges of its sizes, or at no place a file has, is told so", []
	{
		const FPaperWorld World;
		for (const char* Wrong : {R"({"size": 1})", R"({"name": 5, "size": 1})", R"({"name": "a"})", R"({"name": "a", "size": "1"})"})
		{
			const Server::FReply Got = Server::Handle("POST", "/api/files", Wrong, World.AsSal);
			CHECK(Got.Status == 400 && Has(Got.Body, "say what the file is"));
		}
		const FRemote LongName = Begin(World.AsSal, std::string(1025, 'n'), 1);
		CHECK(LongName.Status == 400 && Has(LongName.Error(), "a file's name is 1024 bytes at the most"));
		CHECK_EQ(Begin(World.AsSal, std::string(1024, 'n'), 1).Status, 200);
		const st_id Big = Begin(World.AsSal, "big.bin", Core::FilePieceBytes + 1).Body["id"];
		CHECK_EQ(Send(World.AsSal, Big, "0", std::string(Core::FilePieceBytes + 1, 'x')), 400); // more than a piece
		CHECK_EQ(Send(World.AsSal, Big, "0", std::string(Core::FilePieceBytes, 'x')), 200);
		CHECK_EQ(Send(World.AsSal, Big, std::to_string(Core::FilePieceBytes), "y"), 200);
		const FGot Whole = Get(World.AsSal, Big);
		CHECK(Whole.Reply.Size == Core::FilePieceBytes + 1 && Whole.Body.size() == Core::FilePieceBytes + 1 && Whole.Body.back() == 'y'); // larger than any small copy
		const std::string Nested(Core::DeepestJson + 10, '[');                                                                            // bytes, however much they look like JSON
		const st_id Brackets = Add(World.AsSal, Nested, "brackets.txt");
		CHECK_EQ(Get(World.AsSal, Brackets).Body, Nested);

		const std::string Picture = PngStart + std::string(Core::MostSmallBytes - PngStart.size(), 'x');
		const st_id Photo = Add(World.AsSal, PngStart + " the large one", "p.png");
		CHECK_EQ(Send(World.AsSal, Photo, "small", Picture + "x"), 400);
		CHECK_EQ(Send(World.AsSal, Photo, "small", Picture), 200); // as large as a small copy may be
		const FGot Small = Get(World.AsSal, Photo, "small");
		CHECK(Small.Reply.Size == Core::MostSmallBytes && Small.Body == Picture);

		const std::string Number = std::to_string(Big);
		for (const auto& [Method, Path] : std::vector<std::pair<const char*, std::string>>{{"GET", "/api/files"}, {"POST", "/api/files/" + Number}, {"POST", "/api/files/" + Number + "/content"}, {"GET", "/api/files/" + Number + "/0"}, {"POST", "/api/files/" + Number + "/0x"}, {"GET", "/api/files/99999999999999999999"}, {"POST", "/api/files/" + Number + "/99999999999999999999"}})
		{
			const Server::FReply Got = Server::Handle(Method, Path, "x", World.AsSal);
			CHECK_EQ(Got.Status == 404 ? std::string() : Path + " answered " + std::to_string(Got.Status), std::string());
		}
		CHECK_EQ(Server::Handle("PUT", "/api/files/" + Number, "", World.AsSal).Status, 405);
		// A file whose bytes went away between two pieces is not made again with zeros in front
		const st_id Lost = Begin(World.AsSal, "lost.bin", Core::FilePieceBytes + 1).Body["id"];
		CHECK_EQ(Send(World.AsSal, Lost, "0", std::string(Core::FilePieceBytes, 'x')), 200);
		const int Before = World.Kept();
		for (const auto& One : std::filesystem::recursive_directory_iterator(World.Folder))
		{
			if (One.is_regular_file() && One.file_size() == Core::FilePieceBytes)
			{
				std::filesystem::remove(One.path());
			}
		}
		CHECK_EQ(World.Kept(), Before - 1);
		CHECK(Send(World.AsSal, Lost, std::to_string(Core::FilePieceBytes), "y") >= 400);
		CHECK_EQ(World.Kept(), Before - 1);
		const st_id Far = Begin(World.AsSal, "far.bin", 2).Body["id"];
		CHECK_EQ(Send(World.AsSal, Far, std::to_string(std::numeric_limits<int64_t>::max()), "y"), 400); // a place past the end, as far as a number goes
		CHECK_EQ(Send(World.AsSal, Far, "1", "yy"), 400);
		AsSystem([&](FEnv& Env) { // on a record, but in none of its fields
			Base::Write(Env["ir.attachment"].Browse({Brackets}), Env.Vals({{"res_model", "tpaper.paper"}, {"res_id", World.Paper}}));
			Env.Commit();
		});
		CHECK_EQ(Get(World.AsSal, Brackets).Status, 404);
	});
	Run("files: a name in any language reaches the browser written so that nothing in it is taken for more", []
	{
		const FPaperWorld World;
		const st_id Id = Add(World.AsSal, "text", "0189AZaz_.-/:@[`{ \u00e9\"");
		CHECK_EQ(Get(World.AsSal, Id).Reply.Header("Content-Disposition"), std::string("attachment; filename*=UTF-8''0189AZaz_.-%2f%3a%40%5b%60%7b%20%c3%a9%22"));
		const st_id Paper = Add(World.AsSal, "%PDF-1.7", "a.pdf");
		CHECK_EQ(Get(World.AsSal, Paper, "small").Reply.Header("Content-Disposition").substr(0, 6), std::string("attach")); // no small copy: what is sent is no picture
		CHECK_EQ(Get(World.AsSal, Paper, "show").Reply.Header("Content-Disposition").substr(0, 6), std::string("inline"));
	});
	Run("files: a store that cannot be written to is the server's trouble, said so", []
	{
		const FPaperWorld World;
		// A store whose disk is away.
		struct FAwayStore : Core::IFileStore
		{
			void Put(const std::string&, uint64_t, std::string_view) override
			{
				throw FError("the disk is away");
			}
			std::string Read(const std::string&, uint64_t, size_t) const override
			{
				return {};
			}
			void Remove(const std::string&) override
			{
			}
		};
		const st_id Started = Begin(World.AsSal, "later.txt", 4).Body["id"];
		Core::SetFileStore(std::make_shared<FAwayStore>());
		const FRemote Empty = Begin(World.AsSal, "empty.txt", 0);
		CHECK(Empty.Status == 503 && Has(Empty.Error(), "the disk is away"));
		CHECK_EQ(Send(World.AsSal, Started, "0", "text"), 503);
		Core::SetFileStore(Core::OpenFolderStore(World.Folder.string()));
		CHECK_EQ(Send(World.AsSal, Started, "0", "text"), 200); // nothing was noted as received
	});
	Run("files: over the network, bytes go both ways as they are, and a download whose bytes are lost breaks off", []
	{
		const FPaperWorld World;
		std::string ErrorText;
		Server::FServer Server;
		CHECK(Server.Start("127.0.0.1", 0, ErrorText));
		const int Port = Server.Port();
		std::string Bytes;
		for (int Index = 0; Index < 600 * 1024; ++Index)
		{
			Bytes += static_cast<char>(Index * 7 % 251);
		}
		const st_id Id = Begin(World.AsSal, "noise.bin", Bytes.size()).Body["id"];
		const std::string Place = "/api/files/" + std::to_string(Id);
		CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", Place + "/0", Bytes, World.AsSal, "text/plain").Status, 415);
		CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", "/api/models/tpaper.paper/search", "{}", World.AsSal, "application/octet-stream").Status, 415); // bytes go to files only
		CHECK_EQ(Server::Request("127.0.0.1", Port, "POST", Place + "/0", Bytes, World.AsSal, "application/octet-stream").Status, 200);
		const Server::FReply Down = Server::Request("127.0.0.1", Port, "GET", Place + "/content", "", World.AsSal);
		CHECK(Down.Status == 200 && Down.Body == Bytes);
		CHECK_EQ(Down.Header("Content-Type"), std::string("application/octet-stream"));

		const st_id Short = Add(World.AsSal, "ten bytes!", "short.txt");
		for (const auto& One : std::filesystem::recursive_directory_iterator(World.Folder))
		{ // the store lost the end of it
			if (One.is_regular_file() && One.file_size() == 10)
			{
				std::filesystem::resize_file(One.path(), 4);
			}
		}
		const std::chrono::steady_clock::time_point From = std::chrono::steady_clock::now();
		const Server::FReply Lost = Server::Request("127.0.0.1", Port, "GET", "/api/files/" + std::to_string(Short) + "/content", "", World.AsSal);
		CHECK(Lost.Status != 200 || Lost.Body != "ten bytes!");
		CHECK(std::chrono::steady_clock::now() - From < std::chrono::seconds(10)); // it is not waited for
		Server.Stop();
	});
	Run("files: nobody fills the store with files they never save", []
	{
		const FPaperWorld World;
		const int64_t Most = int64_t(2) * 1024 * 1024 * 1024;
		for (int Nth = 0; Nth < 5; ++Nth)
		{
			CHECK_EQ(Begin(World.AsSal, "big", static_cast<size_t>(Most)).Status, 200);
		}
		CHECK_EQ(Begin(World.AsSal, "small", 1).Status, 429);
		CHECK_EQ(Begin(World.AsSal, "empty", 0).Status, 200);
		CHECK_EQ(Begin(World.AsEva, "small", 1).Status, 200);
		AsSystem([](FEnv& Env) { // the administrator gives each person more room
			Env.SetSetting("unsaved_files_mb", int64_t(10240 + 1));
			Env.Commit();
		});
		CHECK_EQ(Begin(World.AsSal, "small", 1).Status, 200);
		for (int Nth = 0; Nth < 193; ++Nth)
		{
			Begin(World.AsSal, "empty", 0);
		}
		CHECK_EQ(Begin(World.AsSal, "the 201st", 0).Status, 429);
	});
	Run("files: one nobody saved goes after a day, with its bytes", []
	{
		const FPaperWorld World;
		const st_id Old = Add(World.AsSal, "old"), Young = Add(World.AsSal, "young"), Saved = Add(World.AsSal, "saved");
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Saved}}).Status, 200);
		for (const st_id Id : {Old, Saved})
		{
			PutRaw("ir_attachment", Id, "write_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - int64_t(25) * 3600 * 1000000}));
		}
		AsSystem([](FEnv& Env)
		{
			Env["ir.attachment"].CallDynamic("_cron_clear");
			Env.Commit();
		});
		CHECK_EQ(Get(World.AsSal, Old).Status, 404);
		CHECK_EQ(Get(World.AsSal, Young).Status, 200);
		CHECK_EQ(Get(World.AsSal, Saved).Status, 200);
		CHECK_EQ(World.Kept(), 2);
	});
}

static void OwnerTests()
{
	Run("files: whoever may see the record may open its files, and nobody else", []
	{
		const FPaperWorld World;
		const st_id Mine = Add(World.AsSal, "mine");
		CHECK_EQ(Get(World.AsAdmin, Mine).Status, 404); // on no record yet: only who adds it
		CHECK_EQ(Send(World.AsAdmin, Mine, "small", PngStart), 404);
		CHECK_EQ(World.Change(World.AsAdmin, {{"contract", Mine}}).Status, 422);
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Mine}}).Status, 200);
		CHECK_EQ(World.Held("contract")["id"], FJsonDoc(Mine));
		CHECK_EQ(Get(World.AsEva, Mine).Body, std::string("mine")); // she may look at papers
		CHECK_EQ(Get(World.AsNia, Mine).Status, On(World.AsNia, "tpaper.paper", "read", {{"ids", {World.Paper}}, {"fields", {"name"}}}).Status == 200 ? 200 : 404);
		const st_id Evas = Add(World.AsEva, "hers");
		CHECK_EQ(World.Change(World.AsEva, {{"contract", Evas}}).Status, 403); // but not change them
		CHECK_EQ(Send(World.AsSal, Mine, "small", PngStart), 409);             // saved is saved
		CHECK_EQ(Send(World.AsSal, Mine, "4", "more"), 409);
	});
	Run("files: a field some roles do not see keeps its file from them", []
	{
		const FPaperWorld World;
		const st_id Hidden = Add(World.AsAdmin, "for managers");
		CHECK_EQ(World.Change(World.AsAdmin, {{"hidden", Hidden}}).Status, 200);
		CHECK_EQ(Get(World.AsAdmin, Hidden).Status, 200);
		CHECK_EQ(Get(World.AsSal, Hidden).Status, 404);
	});
	Run("files: one belongs to one record, and goes when another takes its place or the record is deleted", []
	{
		const FPaperWorld World;
		const st_id First = Add(World.AsSal, "first"), Second = Add(World.AsSal, "second"), Photo = Add(World.AsSal, PngStart, "p.png");
		CHECK_EQ(World.Change(World.AsSal, {{"contract", First}, {"photo", Photo}}).Status, 200);
		CHECK_EQ(World.NewPaper({{"name", "two"}, {"contract", First}}), st_id(0)); // another record's
		CHECK_EQ(World.Change(World.AsSal, {{"photo", First}}).Status, 422);        // another field's
		CHECK_EQ(World.Change(World.AsSal, {{"contract", First}}).Status, 200);     // its own again
		const st_id Two = World.NewPaper({{"name", "two"}});
		CHECK_EQ(On(World.AsSal, "tpaper.paper", "write", {{"ids", {World.Paper, Two}}, {"values", {{"contract", First}}}}).Status, 422); // two records at once
		const FRemote Typed = On(World.AsSal, "tpaper.paper", "onchange", {{"values", {{"name", "two"}, {"contract", First}}}, {"field", "name"}});
		CHECK_EQ(Typed.Status, 200); // a form being filled in owns nothing yet: it is asked when it is saved
		CHECK_EQ(World.Kept(), 3);
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Second}}).Status, 200);
		CHECK_EQ(Get(World.AsSal, First).Status, 404);
		CHECK_EQ(Get(World.AsSal, Photo).Status, 200);
		CHECK_EQ(World.Kept(), 2);
		CHECK_EQ(World.Change(World.AsSal, {{"contract", nullptr}}).Status, 200);
		CHECK_EQ(World.Kept(), 1);
		CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
		CHECK_EQ(World.Kept(), 0);
		CHECK_EQ(Rows("ir.attachment") + Rows("ir.attachment.going"), int64_t(0));
	});
	Run("files: an AI agent hands on no file, not even one its person added", []
	{
		const FPaperWorld World;
		const FRemote Made = AskAs(World.AsSal, "POST", "/api/session/agents", {{"name", "Helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({{{"app", "tpaper"}, {"look", true}, {"change", true}}})}});
		CHECK_EQ(Made.Status, 200);
		const Server::FHeaders Agent{{"Authorization", "Bearer " + Made.Body["key"].get<std::string>()}};
		const st_id File = Add(World.AsSal, "theirs");
		const FRemote Handed = AskAs(Agent, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "change_records"}, {"arguments", {{"model", "tpaper.paper"}, {"ids", {World.Paper}}, {"values", {{"contract", File}}}}}}}});
		CHECK(Handed.Body["result"]["isError"] == true && Has(Handed.Body["result"]["content"][0]["text"].get<std::string>(), "An AI agent does not hand on files"));
		CHECK_EQ(World.Change(World.AsSal, {{"contract", File}}).Status, 200); // the person does
	});
	Run("files: bytes stored for a file that is not saved go again with it, also with a step taken back", []
	{
		const FPaperWorld World;
		const int Before = World.Kept();
		AsSystem([&](FEnv& Env)
		{
			Base::AddFile(Env, "gone.txt", "gone");
			CHECK_EQ(World.Kept(), Before + 1);
			Env.Rollback();
			CHECK_EQ(World.Kept(), Before);
			const FRecordset Kept = Base::AddFile(Env, "kept.txt", "kept");
			CHECK_ERROR("not this one", Env.Atomic([&]
			{
				Base::AddFile(Env, "step.txt", "step");
				CHECK_EQ(World.Kept(), Before + 2);
				throw FError("not this one");
			}));
			CHECK_EQ(World.Kept(), Before + 1);
			Env.Commit();
			CHECK_EQ(Base::BytesOf(Kept, 0, 10), "kept");
		});
		CHECK_EQ(World.Kept(), Before + 1);
	});
	Run("files: of two small copies sent at once for one file, one is kept and the other refused", []
	{
		const FPaperWorld World;
		const st_id File = Add(World.AsSal, PngStart, "p.png");
		const int Before = World.Kept();
		const auto First = Host::NewEnvAs(World.Sal), Second = Host::NewEnvAs(World.Sal);
		FEnv One(First.get()), Two(Second.get());
		CHECK(Core::AddSmallCopy(One["ir.attachment"].Sudo().Browse({File}), PngStart + " one")); // kept, not saved yet
		bool bSecondAdded = true;
		std::thread Later([&]
		{
			bSecondAdded = Core::AddSmallCopy(Two["ir.attachment"].Sudo().Browse({File}), PngStart + " two");
			Two.Commit();
		});
		std::this_thread::sleep_for(std::chrono::seconds(2)); // the second may get as far as it can: it waits for the first
		One.Commit();
		Later.join();
		CHECK(!bSecondAdded);
		CHECK_EQ(World.Kept(), Before + 1);
		CHECK_EQ(Get(World.AsSal, File, "small").Body, PngStart + " one");
	});
	Run("files: of two saves at once that name one new file, one takes it and the other is refused", []
	{
		const FPaperWorld World;
		const st_id File = Add(World.AsSal, "one"), Other = World.NewPaper({{"name", "two"}});
		const auto First = Host::NewEnvAs(World.Sal), Second = Host::NewEnvAs(World.Sal);
		FEnv One(First.get()), Two(Second.get());
		Base::Write(One["tpaper.paper"].Browse({World.Paper}), One.Vals({{"contract", FValue::Ref(File)}})); // taken, not saved yet
		std::string SecondSaid = "not done";
		std::thread Later([&]
		{
			try
			{
				Base::Write(Two["tpaper.paper"].Browse({Other}), Two.Vals({{"contract", FValue::Ref(File)}}));
				Two.Commit();
				SecondSaid.clear();
			}
			catch (const std::exception& Problem)
			{
				SecondSaid = Problem.what();
				Two.Rollback();
			}
		});
		std::this_thread::sleep_for(std::chrono::seconds(2)); // the second may get as far as it can: it waits for the first
		One.Commit();
		Later.join();
		CHECK(Has(SecondSaid, "belongs to another record"));
		CHECK_EQ(World.Held("contract")["id"], FJsonDoc(File));
	});
	Run("files: a field with several adds to them and takes away one by one; two fields keep theirs apart", []
	{
		const FPaperWorld World;
		const st_id One = Add(World.AsSal, "1", "1.txt"), Two = Add(World.AsSal, "2", "2.txt"), Draft = Add(World.AsSal, "3", "3.txt");
		CHECK_EQ(World.Change(World.AsSal, {{"papers", {Command(4, One), Command(4, Two)}}, {"drafts", FJsonDoc::array({Command(4, Draft)})}}).Error(), std::string());
		CHECK_EQ(World.Held("papers").size(), size_t(2));
		for (const FJsonDoc& Other : {FJsonDoc::array({0, 0, FJsonDoc{{"name", "made"}}}), FJsonDoc::array({1, Two, FJsonDoc{{"name", "renamed"}}}), Command(2, Two)})
		{ // a file is added and read at /api/files, never made or changed through a record
			CHECK_EQ(World.Change(World.AsAdmin, {{"papers", FJsonDoc::array({Other})}}).Status, 400);
		}
		CHECK_EQ(World.Held("drafts")[0]["name"], FJsonDoc("3.txt"));
		CHECK_EQ(World.Change(World.AsSal, {{"papers", FJsonDoc::array({Command(3, One)})}}).Status, 200);
		CHECK_EQ(World.Held("papers")[0], (FJsonDoc{{"id", Two}, {"name", "2.txt"}, {"kind", "text/plain; charset=utf-8"}, {"size", 1}, {"small", false}}));
		CHECK_EQ(World.Kept(), 2);
		CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
		CHECK_EQ(World.Kept(), 0);
	});
	Run("files: bytes go only once the change is saved, and later when the store was away", []
	{
		const FPaperWorld World;
		const st_id Id = Add(World.AsSal, "kept");
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Id}}).Status, 200);
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["tpaper.paper"].Browse({World.Paper}));
			Env.Rollback();
			Env.Commit();
		});
		CHECK_EQ(Get(World.AsSal, Id).Body, std::string("kept"));
		const auto Store = Core::FileStore();
		Core::SetFileStore(nullptr);
		CHECK_EQ(On(World.AsSal, "tpaper.paper", "unlink", {{"ids", {World.Paper}}}).Status, 200);
		CHECK_EQ(World.Kept(), 1);
		CHECK_EQ(Rows("ir.attachment.going"), int64_t(1));
		Core::SetFileStore(Store);
		AsSystem([](FEnv& Env)
		{
			Env["ir.attachment"].CallDynamic("_cron_clear");
			Env.Commit();
		});
		CHECK_EQ(World.Kept(), 0);
		CHECK_EQ(Rows("ir.attachment.going"), int64_t(0));
		// A copy of a file holds the same bytes: they go with the last of the two (F10).
		const st_id Original = Add(World.AsSal, "shared");
		st_id Copied = 0;
		AsSystem([&](FEnv& Env)
		{
			Copied = Base::Copy(Env["ir.attachment"].Browse({Original}), Env.Vals({})).Id();
			Env.Commit();
		});
		const auto Clear = [](st_id Attachment)
		{
			AsSystem([Attachment](FEnv& Env)
			{
				Base::Unlink(Env["ir.attachment"].Browse({Attachment}));
				Env.Commit();
				Env["ir.attachment"].CallDynamic("_cron_clear");
				Env.Commit();
			});
		};
		Clear(Original);
		CHECK_EQ(World.Kept(), 1);
		Clear(Copied);
		CHECK_EQ(World.Kept(), 0);
	});
}

static void ShowingTests()
{
	Run("files: only what cannot run anything is shown in the browser, whatever its name says", []
	{
		const FPaperWorld World;
		const auto Shown = [&](const std::string& Bytes, const char* Name)
		{
			const Server::FReply Reply = Get(World.AsSal, Add(World.AsSal, Bytes, Name), "show").Reply;
			return Reply.Header("Content-Type") + " " + Reply.Header("Content-Disposition").substr(0, 6);
		};
		CHECK_EQ(Shown(PngStart, "a.html"), std::string("image/png inline"));
		CHECK_EQ(Shown("<html><script>alert(1)</script>", "a.png"), std::string("text/plain; charset=utf-8 inline"));
		CHECK_EQ(Shown(std::string("MZ\x90\0\x03", 5), "a.pdf"), std::string("application/octet-stream attach"));
		CHECK_EQ(Shown("%PDF-1.7", "a"), std::string("application/pdf inline"));
		CHECK_EQ(Core::KindOfBytes(std::string("RIFF1234WEBPVP8 ", 16)).Mime, std::string("image/webp"));
		CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
		                                       "ftypisom",
		                                       12))
		             .Mime,
		         std::string("video/mp4"));
		CHECK_EQ(Core::KindOfBytes("\xff\xd8\xff\xe0").Mime, std::string("image/jpeg"));
		CHECK_EQ(Core::KindOfBytes("caf\xc3\xa9 \xe2\x82").Mime, std::string("text/plain; charset=utf-8")); // cut off within a character
		CHECK_EQ(Core::KindOfBytes("\xe2\x82 caf").Mime, std::string("application/octet-stream"));
		CHECK_EQ(Core::KindOfBytes("tab\tline\r\n").Mime, std::string("text/plain; charset=utf-8"));
		CHECK_EQ(Core::KindOfBytes("bell\x07").Mime, std::string("application/octet-stream"));
		CHECK_EQ(Core::KindOfBytes("a\x80\x80\x80\x80").Mime, std::string("application/octet-stream")); // more than a character holds
		for (const char* NotWebp : {"RIFF1234WAVEfmt ", "RIFX1234WEBPVP8 "})
		{
			CHECK_EQ(Core::KindOfBytes(NotWebp).Mime, std::string("text/plain; charset=utf-8"));
		}
		for (const char* Brand : {"isom", "mp42", "avc1"})
		{
			CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
			                                       "ftyp",
			                                       8) +
			                           Brand)
			             .Mime,
			         std::string("video/mp4"));
		}
		CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
		                                       "ftypqt  ",
		                                       12))
		             .Mime,
		         std::string("application/octet-stream"));
		CHECK_EQ(Core::KindOfBytes(std::string("\0\0\0\x18"
		                                       "fxyzisom",
		                                       12))
		             .Mime,
		         std::string("application/octet-stream"));
		const FGot Got = Get(World.AsSal, Add(World.AsSal, PngStart), "content");
		CHECK_EQ(Got.Reply.Header("Content-Type"), std::string("application/octet-stream"));
		CHECK(Has(Got.Reply.Header("Content-Security-Policy"), "sandbox"));
	});
	Run("files: a picture has a small copy, and a browser that has it is told so", []
	{
		const FPaperWorld World;
		const st_id Id = Add(World.AsSal, PngStart + " the large one", "p.png");
		CHECK_EQ(Send(World.AsSal, Id, "small", "no picture"), 400);
		CHECK_EQ(Send(World.AsSal, Id, "small", PngStart + std::string(Core::MostSmallBytes, 'x')), 400);
		CHECK_EQ(Get(World.AsSal, Id, "small").Body, PngStart + " the large one"); // none yet
		CHECK_EQ(Send(World.AsSal, Id, "small", PngStart), 200);
		CHECK_EQ(Send(World.AsSal, Id, "small", PngStart), 409);
		const FGot Small = Get(World.AsSal, Id, "small");
		CHECK_EQ(Small.Body, PngStart);
		CHECK_EQ(Small.Reply.Header("Content-Type"), std::string("image/png"));
		CHECK_EQ(Get(World.AsSal, Id, "small", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 304);
		CHECK_EQ(Get(World.AsSal, Id, "show", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 200);
		CHECK_EQ(Get(World.AsAdmin, Id, "small", {{"If-None-Match", Small.Reply.Header("ETag")}}).Status, 404);
		CHECK_EQ(World.Change(World.AsSal, {{"photo", Id}}).Status, 200);
		CHECK_EQ(World.Held("photo")["small"], FJsonDoc(true));
		CHECK_EQ(World.Change(World.AsSal, {{"photo", nullptr}}).Status, 200);
		CHECK_EQ(World.Kept(), 0); // both copies
		const FJsonDoc Fields = On(World.AsSal, "tpaper.paper", "fields_get").Body["fields"];
		const auto KindOf = [&](const char* Name)
		{
			for (const FJsonDoc& Field : Fields)
			{
				if (Field["name"] == Name)
				{
					return Field.value("file", std::string());
				}
			}
			return std::string("no such field");
		};
		CHECK_EQ((FStrings{KindOf("photo"), KindOf("contract"), KindOf("papers"), KindOf("name")}), (FStrings{"image", "file", "files", ""}));
	});
	Run("files: a person gives themselves a picture, and nobody else", []
	{
		const FPaperWorld World;
		const st_id Face = Add(World.AsEva, PngStart, "me.png"), Other = Add(World.AsSal, PngStart, "other.png");
		CHECK_EQ(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {Face}}}).Error(), std::string());
		const auto Shown = [&](st_id User)
		{ return On(World.AsSal, "res.users", "read", {{"ids", {User}}, {"fields", {"image_1920"}}}).Body["records"][0]["image_1920"]; };
		CHECK_EQ(Shown(World.Eva)["id"], FJsonDoc(Face));
		CHECK_EQ(Get(World.AsSal, Face).Status, 200); // colleagues see it
		CHECK(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {Other}}}).Status >= 400);
		CHECK_EQ(Shown(World.Eva)["id"], FJsonDoc(Face));
		CHECK_EQ(On(World.AsEva, "res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {nullptr}}}).Status, 200);
		CHECK_EQ(Shown(World.Eva), FJsonDoc(nullptr));
	});
}

// The folders of databases: each keeps its files in one of its own, and only ever clears away what is there.
namespace
{
	std::string Setting(const char* Key)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam(Key, ""); });
		return Out;
	}
	std::string KeyOf(st_id File)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = std::string(Env["ir.attachment"].Browse({File}).Get("store_key").AsStr()); });
		return Out;
	}
	std::filesystem::path Place(const std::filesystem::path& Folder, const std::string& Key)
	{
		return Folder / Key.substr(0, 2) / Key;
	}
	// Bytes nobody named, written at a place two days ago or now.
	std::string Stray(const std::filesystem::path& Folder, bool bOld)
	{
		const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		std::filesystem::create_directories(Place(Folder, Key).parent_path());
		std::ofstream(Place(Folder, Key), std::ios::binary) << "stray";
		if (bOld)
		{
			std::filesystem::last_write_time(Place(Folder, Key), std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
		}
		return Key;
	}
	void ClearDaily()
	{
		AsSystem([](FEnv& Env)
		{
			Env["ir.attachment"].CallDynamic("_cron_clear");
			Env.Commit();
		});
	}
} // namespace

static void PartTests()
{
	Run("files: the part that is asked for is sent, so that a film can be wound forward and a download goes on", []
	{
		const FPaperWorld World;
		const std::string Whole = std::string(300000, 'a') + "0123456789" + std::string(300000, 'b');
		const std::string Address = "/api/files/" + std::to_string(Add(World.AsSal, Whole)) + "/content";
		std::string Problem;
		Server::FServer Server;
		CHECK(Server.Start("127.0.0.1", 0, Problem));
		const auto Part = [&](const char* Range)
		{
			Server::FHeaders Sent = World.AsSal;
			Sent.push_back({"Range", Range});
			return Server::Request("127.0.0.1", Server.Port(), "GET", Address, "", *Range ? Sent : World.AsSal);
		};
		CHECK(Part("").Status == 200 && Part("").Body == Whole);
		const Server::FReply Middle = Part("bytes=300000-300009");
		CHECK_EQ(Middle.Status, 206);
		CHECK_EQ(Middle.Body, "0123456789");
		CHECK_EQ(Middle.Header("Content-Range"), "bytes 300000-300009/600010");
		CHECK(Part("bytes=10-").Body == Whole.substr(10) && Part("bytes=-5").Body == "bbbbb");
		const Server::FReply Beyond = Part("bytes=700000-700009");
		CHECK(Beyond.Status == 416 && Beyond.Body.find("bbb") == std::string::npos);
		Server.Stop();
	});
}

static void FolderTests()
{
	Run("files: a database keeps its files in a folder of its own, and brings there once those kept where all were before", []
	{
		const FPaperWorld World;
		const st_id Early = Add(World.AsSal, "from before"), Later = Add(World.AsSal, "also from before");
		const std::string EarlyKey = KeyOf(Early), LaterKey = KeyOf(Later);
		CHECK(std::filesystem::exists(Place(World.Folder, EarlyKey)));
		Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
		const std::string Own = Setting("database.uuid");
		CHECK(Own.size() == 36 && std::filesystem::exists(World.Folder / Own / "database"));
		CHECK_EQ(Get(World.AsSal, Early).Body, "from before"); // read, and brought home
		CHECK(std::filesystem::exists(Place(World.Folder / Own, EarlyKey)) && !std::filesystem::exists(Place(World.Folder, EarlyKey)));
		const st_id New = Add(World.AsSal, "new");
		CHECK(std::filesystem::exists(Place(World.Folder / Own, KeyOf(New))));
		Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
		CHECK_EQ(Setting("database.uuid"), Own); // the same folder, the next time
		CHECK(std::filesystem::exists(Place(World.Folder, LaterKey)) && Setting("database.files_home").empty());
		ClearDaily();
		CHECK(std::filesystem::exists(Place(World.Folder / Own, LaterKey)) && !std::filesystem::exists(Place(World.Folder, LaterKey)));
		CHECK_EQ(Setting("database.files_home"), "yes");
		CHECK_EQ(Get(World.AsSal, Later).Body, "also from before");
	});
	Run("files: the daily clean-up takes away bytes no row names a day after they were written, and only in the database's own folder", []
	{
		const FPaperWorld World;
		Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
		const std::filesystem::path Home = World.Folder / Setting("database.uuid");
		const st_id Saved = Add(World.AsSal, "saved"), Unsaved = Add(World.AsSal, "not saved yet");
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Saved}}).Status, 200);
		for (const st_id File : {Saved, Unsaved})
		{
			std::filesystem::last_write_time(Place(Home, KeyOf(File)), std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
		}
		const std::string Gone = Stray(Home, true), Young = Stray(Home, false), Shared = Stray(World.Folder, true), Other = Stray(World.Folder / "0b8a3a52-0000-4000-8000-000000000001", true);
		ClearDaily();
		CHECK(!std::filesystem::exists(Place(Home, Gone)));
		CHECK(std::filesystem::exists(Place(Home, Young)) && std::filesystem::exists(Place(World.Folder, Shared)));
		CHECK(std::filesystem::exists(Place(World.Folder / "0b8a3a52-0000-4000-8000-000000000001", Other)));
		CHECK(Get(World.AsSal, Saved).Body == "saved" && Get(World.AsSal, Unsaved).Body == "not saved yet");
		const std::string Again = Stray(Home, true); // written before the day the last clean-up looked up to: looked at once only
		ClearDaily();
		CHECK(std::filesystem::exists(Place(Home, Again)));
	});
	Run("files: a copy of a database takes a folder of its own, and only reads the one it came from", []
	{
		const FPaperWorld World;
		Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
		const std::string First = Setting("database.uuid");
		const st_id Kept = Add(World.AsSal, "the original's");
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Kept}}).Status, 200);
		std::ofstream(World.Folder / First / "database", std::ios::binary) << "another database"; // as the folder of the database this one was copied from
		Core::SetFileStore(Core::OpenDatabaseFiles(World.Folder.string()));
		const std::string Second = Setting("database.uuid");
		CHECK(Second.size() == 36 && Second != First && Setting("database.files_before") == First);
		CHECK_EQ(Get(World.AsSal, Kept).Body, "the original's");
		CHECK(std::filesystem::exists(Place(World.Folder / First, KeyOf(Kept))) && !std::filesystem::exists(Place(World.Folder / Second, KeyOf(Kept))));
		const std::string KeptKey = KeyOf(Kept);
		const st_id Own = Add(World.AsSal, "the copy's");
		CHECK(std::filesystem::exists(Place(World.Folder / Second, KeyOf(Own))));
		CHECK_EQ(World.Change(World.AsSal, {{"contract", Own}}).Status, 200); // the copy lets the old one go
		CHECK(std::filesystem::exists(Place(World.Folder / First, KeptKey))); // and the original keeps it
		const std::string Old = Stray(World.Folder / First, true);
		ClearDaily();
		CHECK(std::filesystem::exists(Place(World.Folder / First, Old)));
	});
}

static const FArea GArea("files", {&AppTpaper}, []
{
	AddingTests();
	OwnerTests();
	ShowingTests();
	PartTests();
	FolderTests();
});

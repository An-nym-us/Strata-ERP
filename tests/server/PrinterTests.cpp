// Printing straight on another machine (apps/base/models/ir_printer.h): who may send to a printer, what the document is made
// of, and that only the printer's own account receives it.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// Another company, in which nobody works unless told to.
	st_id MakeElsewhere(const FEnv& Env)
	{
		return Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
	}
	st_id AddPrinter(const FEnv& Env, const char* Name, st_id Station, st_id Company, const std::vector<st_id>& Users = {})
	{
		return Base::Create(Env["ir.printer"], Env.Vals({{"name", Name}, {"station_user_id", FValue::Ref(Station)}, {"company_id", FValue::Ref(Company)}, {"user_ids", FValue::Ids(Users)}})).Id();
	}
	// A printer whose account does not work in its company any more.
	st_id AddLeftPrinter(const FEnv& Env, const char* Name, st_id Station, st_id Company)
	{
		const FRecordset User = Env["res.users"].Browse({Station});
		const FRecordset Left = Env["res.company"].Browse({Company});
		Base::Write(User, Env.Vals({{"company_ids", FValue::Link(Left)}}));
		const st_id Id = AddPrinter(Env, Name, Station, Company);
		Base::Write(User, Env.Vals({{"company_ids", FValue::Unlink(Left)}}));
		return Id;
	}

	struct FPrinters
	{
		st_id Desk = 0, Closed = 0, Elsewhere = 0, Admins = 0; // anyone's, the administrator's only, another company's, another machine's
		st_id Document = 0;                                    // the order's printed document

		explicit FPrinters(const Server::FHeaders& Sal)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Eva = Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = "eva"}}).Id();
				const st_id Admin = Env.Ref("base.user_admin").Id();
				const st_id Company = Env.Ref("base.main_company").Id();
				Desk = AddPrinter(Env, "Front desk", Eva, Company);
				Closed = AddPrinter(Env, "Boss only", Eva, Company, {Admin});
				Elsewhere = AddLeftPrinter(Env, "Far away", Eva, MakeElsewhere(Env));
				Admins = AddPrinter(Env, "Admin's", Admin, Company);
				Env.Commit();
			});
			const FRemote Views = On(Sal, "sale.order", "get_views", {{"views", {{false, "form"}}}});
			CHECK_EQ(Views.Status == 200 && Views.Body["documents"].size() == 1 ? "" : std::to_string(Views.Status) + " " + Views.Body.dump(), "");
			Document = Views.Body["documents"].empty() ? 0 : Views.Body["documents"][0].value("id", st_id{0});
		}
	};

	FRemote Send(const Server::FHeaders& Who, st_id Order, st_id Document, st_id Printer)
	{
		return On(Who, "sale.order", "print", {{"ids", {Order}}, {"document", Document}, {"printer", Printer}});
	}

	FRemote Call(const Server::FHeaders& Who, const char* Model, const char* Method, const FJsonDoc& Ids, const FJsonDoc& Args = FJsonDoc::array())
	{
		return On(Who, Model, std::string("call/") + Method, {{"ids", Ids}, {"args", Args}});
	}

	// The jobs an answer of take_jobs hands out.
	std::vector<st_id> TakenJobs(const FRemote& Answer)
	{
		std::vector<st_id> Ids;
		if (Answer.Status == 200 && Answer.Body["result"].is_array())
		{
			for (const FJsonDoc& Id : Answer.Body["result"])
			{
				Ids.push_back(Id.get<st_id>());
			}
		}
		return Ids;
	}
	// Documents waiting for this printer; the last of them.
	st_id AddWaiting(st_id Printer, const char* Name, int Count = 1)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			const st_id Account = Env["ir.printer"].Browse({Printer}).Related("station_user_id").Id();
			for (int Index = 0; Index < Count; ++Index)
			{
				Id = Base::Create(Env["ir.printer.job"], Env.Vals({{"printer_id", FValue::Ref(Printer)}, {"name", Name}, {"account_id", FValue::Ref(Account)}})).Id();
			}
			Env.Commit();
		});
		return Id;
	}
	int64_t DatabaseClock()
	{
		int64_t Micros = 0;
		AsSystem([&](FEnv& Env)
		{ Micros = Core::DatabaseNow(Env).Micros; });
		return Micros;
	}
	// Whether the job is kept from the stations for so many seconds from when `Does` was done, however long that took.
	bool KeepsFor(st_id Job, int64_t Seconds, const std::function<void()>& Does)
	{
		const int64_t Before = DatabaseClock();
		Does();
		const int64_t After = DatabaseClock();
		int64_t Until = 0;
		AsSystem([&](FEnv& Env)
		{ Until = Env["ir.printer.job"].Browse({Job}).Get("claimed_until").AsDatetime().Micros; });
		return Until > Before + ((Seconds - 1) * 1000000) && Until <= After + (Seconds * 1000000); // kept in whole seconds
	}
	// The time the job is kept for ends in so many seconds from now; at none it is over.
	void EndsIn(st_id Job, int64_t Seconds)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["ir.printer.job"].Browse({Job}), Env.Vals({{"claimed_until", Core::DatabaseNow(Env).AddSeconds(static_cast<double>(Seconds))}}));
			Env.Commit();
		});
	}
	// Whoever takes a document or asks for it again has it a day longer from here on, so that no claim ends by itself while a slow
	// computer gets to the next station. PostgreSQL only.
	void MakeClaimsLong()
	{
		RunByHand(Program().Opened, "CREATE FUNCTION t_long_claim() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN NEW.claimed_until := NEW.claimed_until + interval '1 day'; RETURN NEW; END $$;"
		                            "CREATE TRIGGER t_long_claim BEFORE UPDATE ON ir_printer_job FOR EACH ROW WHEN (OLD.claimed_until IS NULL OR NEW.claimed_until > OLD.claimed_until) EXECUTE FUNCTION t_long_claim()");
	}
	// How many documents wait for this printer.
	int64_t WaitingFor(st_id Printer)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.printer.job"], FDomain{{.Field = "printer_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Printer)}}); });
		return Count;
	}
	// What is done once in a database made of a copy or a backup.
	void SettleACopy()
	{
		AsSystem([](FEnv& Env)
		{
			Cast<FIrJob>(Env["ir.job"]).SettleCopy();
			Env.Commit();
		});
	}
	// Two sessions together were handed each waiting document once, none twice.
	void CheckHandedOnce(const FRemote& First, const FRemote& Second, const std::vector<st_id>& Expected)
	{
		CHECK_EQ(First.Status, 200);
		CHECK_EQ(Second.Status, 200);
		std::vector<st_id> All = TakenJobs(First);
		const std::vector<st_id> More = TakenJobs(Second);
		All.insert(All.end(), More.begin(), More.end());
		CHECK_EQ(Sorted(All), Sorted(Expected));
	}

	std::set<std::string> PrinterNames(const Server::FHeaders& Who)
	{
		std::set<std::string> Names;
		const FRemote Views = On(Who, "sale.order", "get_views", {{"views", {{false, "form"}}}});
		for (const FJsonDoc& One : Views.Body["printers"])
		{
			Names.insert(One.value("name", "") + (One.value("on", false) ? " (on)" : ""));
		}
		return Names;
	}

	void PrinterTests()
	{
		Run("printers: a document is made with the sender's rights, and only the printer's machine receives it", []
		{
			FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			CHECK(Printers.Document != 0);
			// Offered: the printers of one's company one may use; not the administrator's only, not another company's.
			CHECK(PrinterNames(Sal) == (std::set<std::string>{"Admin's", "Front desk"}));
			CHECK(PrinterNames(Admin) == (std::set<std::string>{"Admin's", "Boss only", "Front desk"}));

			const FRemote Sent = Send(Sal, World.Own, Printers.Document, Printers.Desk);
			CHECK_EQ(Sent.Status, 200);
			CHECK_EQ(Sent.Error(), "");
			CHECK_EQ(Sent.Text("printer"), "Front desk");
			const st_id Job = Sent.Body.value("job", st_id{0});
			CHECK(Job != 0);
			// Printers one may not use, or does not find, all answer as one that is not there; nothing is made.
			const FRemote Missing = Send(Sal, World.Own, Printers.Document, 99999);
			CHECK_EQ(Missing.Status, 404);
			for (const st_id Printer : {Printers.Closed, Printers.Elsewhere})
			{
				const FRemote Got = Send(Sal, World.Own, Printers.Document, Printer);
				CHECK_EQ(Got.Status, 404);
				CHECK_EQ(Got.Error(), Missing.Error().substr(0, Missing.Error().find("99999")) + std::to_string(Printer));
			}
			// An order Sal may not see is answered for as one that is not there, printed here or sent to a printer (620).
			constexpr st_id None = 987654;
			const auto Here = [&](st_id Order)
			{ return SaidOf(On(Sal, "sale.order", "print", {{"ids", {Order}}, {"document", Printers.Document}}), Order); };
			CHECK_EQ(Here(World.Other), Here(None));
			CHECK(Here(None).starts_with("403 ") || Here(None).starts_with("404 "));
			CHECK_EQ(SaidOf(Send(Sal, World.Other, Printers.Document, Printers.Desk), World.Other), Here(None));
			CHECK_EQ(SaidOf(Send(Sal, None, Printers.Document, Printers.Desk), None), Here(None));
			CHECK(Send(Nia, World.Own, Printers.Document, Printers.Desk).Status >= 400);
			CHECK_EQ(Send(Sal, World.Own, Printers.Document, 0).Status, 400);
			CHECK(Strata::HasPart(On(Sal, "sale.order", "print", {{"ids", {World.Own}}, {"document", Printers.Document}, {"printer", "Front desk"}}).Error(), "is the id of one of the"));
			CHECK_EQ(On(Admin, "ir.printer.job", "search", {{"domain", FJsonDoc::array()}}).Body.at("ids"), FJsonDoc::array({Job}));

			// Only the printer's own account takes the documents and says they are printed; not the sender, not the administrator.
			CHECK(Call(Sal, "ir.printer", "take_jobs", {Printers.Desk}).Status >= 400);
			CHECK(Call(Admin, "ir.printer", "take_jobs", {Printers.Desk}).Status >= 400);
			CHECK(Call(Eva, "ir.printer", "take_jobs", {Printers.Desk, Printers.Admins}).Status >= 400);
			const FRemote Taken = Call(Eva, "ir.printer", "take_jobs", {Printers.Desk});
			CHECK_EQ(Taken.Status, 200);
			CHECK_EQ(Taken.Body["result"], FJsonDoc::array({Job}));
			CHECK(PrinterNames(Sal).contains("Front desk (on)"));
			// A printer that is not there for one, and another's document, answer as what does not exist (491).
			CHECK_EQ(SaidOf(Call(Sal, "ir.printer", "take_jobs", {Printers.Elsewhere}), Printers.Elsewhere), SaidOf(Call(Sal, "ir.printer", "take_jobs", {987654}), 987654));
			const st_id Boss = Send(Admin, World.Own, Printers.Document, Printers.Closed).Body.value("job", st_id{0});
			CHECK_EQ(SaidOf(Call(Sal, "ir.printer.job", "mark_printed", {Boss}), Boss), SaidOf(Call(Sal, "ir.printer.job", "mark_printed", {987654}), 987654));
			// Its PDF reaches the machine, and the sender; nobody else, not even who manages the printers and sees that it waits (529).
			const FRemote Read = On(Eva, "ir.printer.job", "read", {{"ids", {Job}}, {"fields", {"name", "document_id"}}});
			CHECK_EQ(Read.Status, 200);
			const st_id File = Read.Body["records"][0]["document_id"].value("id", st_id{0});
			CHECK(File != 0);
			CHECK_EQ(AskAs(Eva, "GET", "/api/files/" + std::to_string(File) + "/content").Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/files/" + std::to_string(File) + "/content").Status, 200);
			const FRemote NoFile = AskAs(Admin, "GET", "/api/files/987654/content");
			CHECK_EQ(NoFile.Status, 404);
			for (const Server::FHeaders* Who : {&Nia, &Admin})
			{
				for (const char* What : {"", "/content", "/show", "/small"})
				{
					const FRemote Got = AskAs(*Who, "GET", "/api/files/" + std::to_string(File) + What);
					CHECK_EQ(Got.Status, 404);
					CHECK_EQ(Got.Error(), NoFile.Error());
				}
			}
			CHECK_EQ(On(Admin, "ir.printer.job", "read", {{"ids", {Job}}, {"fields", {"name"}}}).Status, 200);
			// Nor do they see that something waits for a printer of a company they do not work in.
			const st_id Far = AddWaiting(Printers.Elsewhere, "far");
			CHECK_EQ(On(Admin, "ir.printer.job", "exists", {{"ids", {Job, Far}}}).Body.at("ids"), FJsonDoc::array({Job}));
			// Nobody makes or changes a job but the server.
			CHECK(On(Sal, "ir.printer.job", "create", {{"values", {{"printer_id", Printers.Desk}, {"name", "x"}}}}).Status >= 400);
			CHECK(On(Eva, "ir.printer.job", "write", {{"ids", {Job}}, {"values", {{"name", "y"}}}}).Status >= 400);
			CHECK(On(Eva, "ir.printer.job", "unlink", {{"ids", {Job}}}).Status >= 400);
			CHECK(On(Sal, "ir.printer", "write", {{"ids", {Printers.Desk}}, {"values", {{"station_user_id", World.Sal}}}}).Status >= 400);

			CHECK(Call(Sal, "ir.printer.job", "mark_printed", {Job}).Status >= 400);
			CHECK(Call(Admin, "ir.printer.job", "mark_printed", {Job}).Status >= 400); // an account of another printer is no station of this one
			CHECK_EQ(Call(Eva, "ir.printer.job", "mark_printed", {Job}).Body.at("result"), FJsonDoc(true));
			AsSystem([&](FEnv& Env)
			{
				CHECK(Base::Search(Env["ir.printer.job"], FDomain{{"id", ST_EQ, FValue::Ref(Job)}}).IsEmpty()); // nothing of it is kept
				CHECK(Base::Search(Env["ir.attachment"], FDomain{{"id", ST_EQ, FValue::Ref(File)}}).IsEmpty()); // the PDF is gone
			});
			CHECK_EQ(Call(Eva, "ir.printer", "take_jobs", {Printers.Desk}).Body.at("result"), FJsonDoc::array());
		});

		Run("printers: what waits is for the account the printer had when it was sent, whoever is made its account since", []
		{
			FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			const auto Sends = [&]
			{ return Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0}); };
			const auto GiveTo = [&](st_id Account)
			{ CHECK_EQ(On(Admin, "ir.printer", "write", {{"ids", {Printers.Desk}}, {"values", {{"station_user_id", Account}}}}).Status, 200); };
			const auto FileOf = [](st_id Job)
			{
				st_id File = 0;
				AsSystem([&](FEnv& Env)
				{ File = Env["ir.printer.job"].Browse({Job}).Related("document_id").Id(); });
				return "/api/files/" + std::to_string(File);
			};
			const auto Opens = [&](const Server::FHeaders& Who, st_id Job)
			{ return AskAs(Who, "GET", FileOf(Job) + "/content").Status; };
			const auto Takes = [&](const Server::FHeaders& Who)
			{ return TakenJobs(Call(Who, "ir.printer", "take_jobs", {Printers.Desk})); };
			const st_id Taken = Sends();
			const st_id Waiting = Sends();
			CHECK_EQ(Takes(Eva), std::vector<st_id>{Taken});

			GiveTo(Administrator());
			for (const st_id Job : {Taken, Waiting})
			{
				const FRemote None = AskAs(Admin, "GET", "/api/files/987654/content");
				for (const char* What : {"", "/content", "/show", "/small"})
				{
					const FRemote Got = AskAs(Admin, "GET", FileOf(Job) + What);
					CHECK(Got.Status == 404 && Got.Error() == None.Error());
				}
				CHECK_EQ(Opens(Sal, Job), 200);
				CHECK(On(Admin, "ir.printer.job", "read", {{"ids", {Job}}, {"fields", {"account_id"}}}).Status >= 400);
				CHECK(On(Admin, "ir.printer.job", "write", {{"ids", {Job}}, {"values", {{"account_id", Administrator()}}}}).Status >= 400);
			}
			CHECK(Takes(Admin).empty()); // neither the one that waits, nor, below, the one whose time is over
			EndsIn(Taken, 0);
			CHECK(Takes(Admin).empty());
			CHECK(Call(Admin, "ir.printer.job", "mark_printed", {Taken}).Status >= 400);
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{2});
			const st_id Later = Sends(); // sent since, it is the new account's
			CHECK_EQ(Takes(Admin), std::vector<st_id>{Later});
			CHECK_EQ(Opens(Admin, Later), 200);

			// The first account again: what was sent to it is there for it. One from before the account was kept is its sender's alone.
			GiveTo(World.Eva);
			CHECK_EQ(Opens(Eva, Taken), 200);
			CHECK_EQ(Opens(Eva, Later), 404);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.printer.job"].Browse({Waiting}), Env.Vals({{"account_id", FValue()}}));
				Env.Commit();
			});
			CHECK_EQ(Takes(Eva), std::vector<st_id>{Taken});
			CHECK(Takes(Eva).empty());
			CHECK(Opens(Eva, Waiting) == 404 && Opens(Sal, Waiting) == 200);

			// Which of them no station takes is said, and its sender alone gives it to the account the printer has now (786).
			const auto Lost = [&](const Server::FHeaders& Who)
			{ return On(Who, "ir.printer.job", "search_read", {{"domain", {{"of_other_account", "=", true}}}, {"fields", {"id"}}}); };
			CHECK_EQ(On(Sal, "ir.printer.job", "read", {{"ids", {Taken, Later}}, {"fields", {"of_other_account"}}}).Body.at("records"), ParseJsonWithIds(R"([{"id": #, "of_other_account": false}, {"id": #, "of_other_account": true}])", {Taken, Later}));
			CHECK(Lost(Sal).Status >= 400); // worked out as it is read, not searched
			CHECK(Has(Call(Admin, "ir.printer.job", "print_again", {Later}).Error(), "only its sender"));
			CHECK_EQ(Opens(Eva, Later), 404);
			CHECK(Has(Call(Sal, "ir.printer.job", "print_again", {Later}).Error(), "being printed at this moment")); // the account before has it still
			EndsIn(Later, 0);
			CHECK_EQ(Call(Sal, "ir.printer.job", "print_again", {Taken, Waiting, Later}).Status, 200);
			CHECK(Opens(Eva, Later) == 200 && Opens(Admin, Later) == 404);
			CHECK_EQ(Takes(Eva), std::vector<st_id>{Waiting}); // Taken is Eva's already, as before
			CHECK_EQ(Takes(Eva), std::vector<st_id>{Later});
		});

		Run("printers: no more than fifty documents wait for one printer", []
		{
			FLoginWorld const World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			AddWaiting(Printers.Desk, "waiting", 49);
			const FRemote Last = Send(Sal, World.Own, Printers.Document, Printers.Desk);
			CHECK_EQ(Last.Status, 200);
			const int Kept = Files.Count();
			CHECK(Kept > 0);
			const FRemote Full = Send(Sal, World.Own, Printers.Document, Printers.Desk);
			CHECK(Full.Status >= 400);
			CHECK(Strata::HasPart(Full.Error(), "50 documents waiting"));
			CHECK_EQ(Files.Count(), Kept); // nothing of the refused one is left in the store
			// One is printed: the first of them, as the oldest is taken first.
			const std::vector<st_id> Oldest = TakenJobs(Call(Eva, "ir.printer", "take_jobs", {Printers.Desk}));
			CHECK(Oldest.size() == 1 && Oldest.at(0) < Last.Body.value("job", st_id{0}));
			CHECK_EQ(Call(Eva, "ir.printer.job", "mark_printed", {Oldest.at(0)}).Status, 200);
			CHECK_EQ(Send(Sal, World.Own, Printers.Document, Printers.Desk).Status, 200);
		});

		Run("printers: one sender has half of the places at the most, and what was put aside takes none", []
		{
			FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			for (int Index = 0; Index < 25; ++Index)
			{
				CHECK_EQ(Send(Sal, World.Own, Printers.Document, Printers.Desk).Status, 200);
			}
			CHECK(Has(Send(Sal, World.Own, Printers.Document, Printers.Desk).Error(), "25 documents of the same sender"));
			CHECK_EQ(Send(Admin, World.Own, Printers.Document, Printers.Desk).Status, 200); // the others go on printing
			CHECK_EQ(Send(Sal, World.Own, Printers.Document, Printers.Admins).Status, 200); // and so does Sal elsewhere
			SettleACopy();
			const st_id Next = Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0});
			CHECK(Next != 0);
			// Put aside, each finds its place again as long as there is one.
			std::vector<st_id> Aside;
			AsSystem([&](FEnv& Env)
			{ Aside = Base::Search(Env["ir.printer.job"], FDomain{{.Field = "printer_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Printers.Desk)}, {.Field = "create_uid", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "aside", .OperatorCode = ST_EQ, .Value = true}}).Ids(); });
			CHECK_EQ(Aside.size(), size_t{25});
			const st_id Last = Aside.back();
			Aside.pop_back();
			CHECK_EQ(Call(Sal, "ir.printer.job", "print_again", Aside).Status, 200);
			CHECK(Has(Call(Sal, "ir.printer.job", "print_again", {Last}).Error(), "25 documents of the same sender"));
			CHECK_EQ(Call(Sal, "ir.printer.job", "print_again", {Next}).Status, 200); // one that waits already needs no place
		});

		Run("printers: what waited when the database was copied is not printed from the copy too, unless who sent it or an administrator says so (771)", []
		{
			FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			const auto Sends = [&]
			{ return Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0}); };
			const auto Taken = [&]
			{
				const std::vector<st_id> Jobs = TakenJobs(Call(Eva, "ir.printer", "claim_job", {Printers.Desk}, {"front"}));
				for (const st_id Job : Jobs)
				{
					EndsIn(Job, 3600); // however slow the computer is
				}
				return Jobs;
			};
			const st_id One = Sends();
			const st_id Two = Sends();
			CHECK_EQ(Taken(), std::vector<st_id>{One}); // a station had it when the copy was made
			SettleACopy();
			CHECK(Taken().empty());
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{2}); // nothing is lost
			const st_id After = Sends();
			CHECK_EQ(Taken(), std::vector<st_id>{After});                            // what is sent from here prints
			CHECK_EQ(Call(Eva, "ir.printer.job", "print_again", {One}).Status, 403); // the machine that prints does not decide it
			CHECK_EQ(Call(Nia, "ir.printer.job", "print_again", {One}).Status, 404); // nor does a stranger
			CHECK_EQ(SaidOf(Call(Nia, "ir.printer.job", "print_again", {One}), One), SaidOf(Call(Nia, "ir.printer.job", "print_again", {987654}), 987654));
			CHECK(Taken().empty());
			CHECK_EQ(Call(Sal, "ir.printer.job", "print_again", {One}).Body.at("result"), FJsonDoc(true));
			CHECK_EQ(Taken(), std::vector<st_id>{One});
			CHECK_EQ(Call(Admin, "ir.printer.job", "print_again", {Two}).Status, 200);
			CHECK_EQ(Taken(), std::vector<st_id>{Two});
			CHECK_EQ(Call(Sal, "ir.printer.job", "print_again", FJsonDoc::array()).Status, 200); // of no document it is nothing
		});

		Run("printers: a document is taken back by who sent it, but not while a station has it (562)", []
		{
			FLoginWorld const World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			const int Before = Files.Count();
			const auto TakesBack = [](const Server::FHeaders& Who, st_id Job)
			{ return Call(Who, "ir.printer.job", "take_back", {Job}); };
			const st_id One = Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0});
			CHECK_EQ(TakesBack(Eva, One).Status, 403);
			CHECK_EQ(SaidOf(TakesBack(Nia, One), One), SaidOf(TakesBack(Nia, 987654), 987654));
			CHECK_EQ(TakenJobs(Call(Eva, "ir.printer", "claim_job", {Printers.Desk}, {"front"})), std::vector<st_id>{One});
			EndsIn(One, 3600); // however slow the computer is
			CHECK(Has(TakesBack(Sal, One).Error(), "being printed at this moment"));
			EndsIn(One, 0); // the station was lost with it
			CHECK_EQ(TakesBack(Sal, One).Body.at("result"), FJsonDoc(true));
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{0});
			CHECK_EQ(Files.Count(), Before); // its PDF goes along
			// One that did not print waits its minute, and no station has it; an administrator may take it back too.
			const st_id Two = Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0});
			CHECK_EQ(TakenJobs(Call(Eva, "ir.printer", "claim_job", {Printers.Desk}, {"front"})), std::vector<st_id>{Two});
			CHECK_EQ(Call(Eva, "ir.printer.job", "end_claim", {Two}, {"front", false}).Status, 200);
			EndsIn(Two, 3600);
			CHECK_EQ(TakesBack(Admin, Two).Status, 200);
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{0});
		});

		Run("printers: a document nobody printed for a week goes with its PDF, but for one a station has", []
		{
			FLoginWorld const World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPrinters Printers(Sal);
			const int Before = Files.Count();
			const st_id Sent = Send(Sal, World.Own, Printers.Document, Printers.Desk).Body.value("job", st_id{0});
			const st_id Printing = AddWaiting(Printers.Desk, "printing");
			const st_id Recent = AddWaiting(Printers.Desk, "recent");
			EndsIn(Printing, 3600);
			const auto WaitsFor = [](st_id Job, int64_t Seconds)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["ir.printer.job"].Browse({Job}), Env.Vals({{"waits_since", Now().AddSeconds(-static_cast<double>(Seconds))}}));
					Env.Commit();
				});
			};
			const auto Clears = []
			{
				AsSystem([](FEnv& Env)
				{
					Env["ir.printer.job"].CallDynamic("_cron_clear");
					Env.Commit();
				});
			};
			constexpr int64_t Week = int64_t{7} * 86400;
			WaitsFor(Sent, Week + 1);
			WaitsFor(Printing, Week + 1);
			WaitsFor(Recent, Week - 3600);
			Clears();
			CHECK_EQ(On(LogIn("admin", AdminPw), "ir.printer.job", "exists", {{"ids", {Sent, Printing, Recent}}}).Body.at("ids"), FJsonDoc::array({Printing, Recent}));
			CHECK_EQ(Files.Count(), Before);
			EndsIn(Printing, 0);
			Clears();
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{1});
			// Put aside or printed again, it has a week from then on.
			WaitsFor(Recent, Week + 1);
			SettleACopy();
			Clears();
			WaitsFor(Recent, Week + 1);
			CHECK_EQ(Call(LogIn("admin", AdminPw), "ir.printer.job", "print_again", {Recent}).Status, 200);
			Clears();
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{1});
		});

		Run("printers: two sessions of the station account are handed each waiting document only once, one after the other", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders First = LogIn("eva", EvaPw);
			const Server::FHeaders Second = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			const st_id One = AddWaiting(Printers.Desk, "one");
			const st_id Two = AddWaiting(Printers.Desk, "two");
			const FRemote Before = Call(First, "ir.printer", "take_jobs", {Printers.Desk});
			EndsIn(One, 3600); // the first is kept however slow the computer is
			const FRemote After = Call(Second, "ir.printer", "take_jobs", {Printers.Desk});
			CheckHandedOnce(Before, After, {One, Two});
		});

		Run("printers: a document is one station's until its time is over, and then another's, who alone says what came of it", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			const st_id One = AddWaiting(Printers.Desk, "one");
			const auto Claims = [&](const char* Station)
			{ return TakenJobs(Call(Eva, "ir.printer", "claim_job", {Printers.Desk}, {Station})); };
			const auto Renews = [&](const char* Station)
			{ return Call(Eva, "ir.printer.job", "renew_claim", {One}, {Station}); };
			const auto Ends = [&](const char* Station, bool bPrinted)
			{ return Call(Eva, "ir.printer.job", "end_claim", {One}, {Station, bPrinted}); };
			const auto Refused = [](const FRemote& Answer)
			{ return Answer.Status >= 400 && Answer.Error() == "Another station has this document now."; };
			CHECK(Refused(Ends("front", true)) && Refused(Ends("", true))); // nobody has it yet
			CHECK(KeepsFor(One, 120, [&]
			{ CHECK_EQ(Claims("front"), std::vector<st_id>{One}); }));
			EndsIn(One, 3600);                                        // so that a slow computer does not end it
			CHECK(Claims("back").empty() && Claims("front").empty()); // the same station does not get it twice either: it was loaded again
			CHECK(Refused(Renews("back")) && Refused(Ends("back", true)) && Refused(Ends("back", false)) && Refused(Ends("", true)));
			CHECK(Refused(Call(Eva, "ir.printer.job", "mark_printed", {One})));
			// Asked for again it is kept from then on.
			CHECK(KeepsFor(One, 120, [&]
			{ CHECK_EQ(Renews("front").Body.at("result"), FJsonDoc(true)); }));
			// Its time is over, and nobody else took it: still its own. Then another has it, and the first says nothing of it any more.
			EndsIn(One, 0);
			CHECK_EQ(Renews("front").Status, 200);
			EndsIn(One, 0);
			CHECK_EQ(Claims("back"), std::vector<st_id>{One});
			CHECK(Refused(Renews("front")) && Refused(Ends("front", true)) && Refused(Ends("front", false)));
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{1});
			// It did not print: it is nobody's, waits a minute, and those after it have their turn.
			CHECK(KeepsFor(One, 60, [&]
			{ CHECK_EQ(Ends("back", false).Status, 200); }));
			EndsIn(One, 3600);
			CHECK(Refused(Ends("back", true)) && Refused(Ends("", true)));
			const st_id Two = AddWaiting(Printers.Desk, "two");
			CHECK_EQ(Claims("back"), std::vector<st_id>{Two});
			EndsIn(One, 0);
			CHECK_EQ(Claims("front"), std::vector<st_id>{One});
			CHECK_EQ(Ends("front", true).Status, 200);
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{1});
			// Its answer was lost, and it says so again: refused for good, so that it stops, by a status that is not one to wait after
			// (isFinal in station.js and print-helper.mjs). The document after it is untouched.
			for (const FRemote& Again : {Ends("front", true), Call(Eva, "ir.printer.job", "mark_printed", {One})})
			{
				CHECK(Again.Status >= 400 && Again.Status < 500);
				CHECK(!(std::set<int>{401, 408, 409, 429}).contains(Again.Status));
			}
			CHECK(WaitingFor(Printers.Desk) == 1 && Claims("front").empty());
			EndsIn(Two, 0);
			CHECK_EQ(Claims("front"), std::vector<st_id>{Two});
			const auto IsNothing = [&](const char* Method, const FJsonDoc& Args)
			{
				CHECK_EQ(Call(Eva, "ir.printer.job", Method, FJsonDoc::array(), Args).Body.at("result"), FJsonDoc(true));
			};
			IsNothing("renew_claim", FJsonDoc{"front"}); // of no document it is nothing
			IsNothing("end_claim", FJsonDoc{"front", true});
			IsNothing("mark_printed", FJsonDoc::array());
		});

		Run("printers: an account that does not work in the printer's company is refused, with why; a printer that is so already stays, through an upgrade too", []
		{
			const FLoginWorld World;
			st_id Eva = 0;
			st_id Main = 0;
			st_id Other = 0;
			st_id Left = 0;
			AsSystem([&](FEnv& Env)
			{
				Eva = Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = "eva"}}).Id();
				Main = Env.Ref("base.main_company").Id();
				Other = MakeElsewhere(Env);
				Left = AddLeftPrinter(Env, "Far away", Eva, Other);
				Env.Commit();
			});
			// Why it is refused; nothing when it is not.
			const auto Refusal = [](const std::function<void(FEnv&)>& Does)
			{
				std::string Why;
				AsSystem([&](FEnv& Env)
				{
					try
					{
						Does(Env);
						Env.Commit();
					}
					catch (const FError& Problem)
					{
						Why = Problem.what();
					}
				});
				return Why;
			};
			const auto Sets = [&](st_id Printer, const char* Field, const FValue& Value)
			{
				return Refusal([&](FEnv& Env)
				{ Base::Write(Env["ir.printer"].Browse({Printer}), Env.Vals({{Field, Value}})); });
			};
			const std::string Why = Refusal([&](FEnv& Env)
			{ AddPrinter(Env, "Counter", Eva, Other); });
			CHECK(Has(Why, "Counter: the printing account") && Has(Why, "does not work in Elsewhere") && Has(Why, "Add the company to the account"));
			st_id Desk = 0;
			CHECK_EQ(Refusal([&](FEnv& Env)
			{ Desk = AddPrinter(Env, "Desk", Eva, Main); }),
			         "");
			CHECK(Has(Sets(Desk, "company_id", FValue::Ref(Other)), "does not work in Elsewhere"));
			// One that is so already: whatever else of it is changed, and an upgrade, go through; chosen again, it is refused.
			CHECK_EQ(Sets(Left, "name", "Farther away"), "");
			std::string Problems;
			CHECK(Host::Upgrade({"base"}, Problems));
			CHECK_EQ(Problems, "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(std::string(Env["ir.printer"].Browse({Left}).Get("name").AsStr()), std::string("Farther away")); });
			CHECK(Has(Sets(Left, "station_user_id", FValue::Ref(Administrator())), "does not work in Elsewhere"));
			CHECK_EQ(Sets(Left, "company_id", FValue::Ref(Main)), "");
		});

		Run("printers: a printer or document kept from somebody is answered for as one that is not there", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			constexpr st_id None = 987654321;
			const st_id OfDesk = AddWaiting(Printers.Desk, "one");
			const st_id OfAdmins = AddWaiting(Printers.Admins, "two");
			const auto Said = [](const Server::FHeaders& Who, const char* Model, const char* Method, st_id Id, const FJsonDoc& Args)
			{
				const FRemote Got = Call(Who, Model, Method, {Id}, Args);
				std::string Text = std::to_string(Got.Status) + " " + Got.Body.dump();
				const std::string Named = "(" + std::to_string(Id) + ")"; // which record it was asked for
				const size_t At = Text.find(Named);
				return At == std::string::npos ? Text : Text.replace(At, Named.size(), "(#)");
			};
			// Sal sees no document but those sal sent, Eva those of her machine's printers; a printer of another company, nobody here.
			const std::vector<std::pair<const Server::FHeaders*, st_id>> HiddenJobs{{&Sal, OfDesk}, {&Sal, OfAdmins}, {&Eva, OfAdmins}};
			const std::vector<std::pair<const Server::FHeaders*, st_id>> HiddenPrinters{{&Sal, Printers.Closed}, {&Sal, Printers.Elsewhere}, {&Eva, Printers.Elsewhere}};
			const auto SameFor = [&](const char* Model, const char* Method, const FJsonDoc& Args, const std::vector<std::pair<const Server::FHeaders*, st_id>>& Hidden)
			{
				for (const auto& [Who, Id] : Hidden)
				{
					const std::string NotThere = Said(*Who, Model, Method, None, Args);
					CHECK(NotThere.starts_with("403 "));
					CHECK_EQ(Said(*Who, Model, Method, Id, Args), NotThere);
				}
			};
			SameFor("ir.printer", "claim_job", {"front"}, HiddenPrinters);
			SameFor("ir.printer", "take_jobs", FJsonDoc::array(), HiddenPrinters);
			SameFor("ir.printer.job", "renew_claim", {"front"}, HiddenJobs);
			SameFor("ir.printer.job", "end_claim", {"front", true}, HiddenJobs);
			SameFor("ir.printer.job", "mark_printed", FJsonDoc::array(), HiddenJobs);
			CHECK(WaitingFor(Printers.Desk) == 1 && WaitingFor(Printers.Admins) == 1);
		});

		Run("printers: a station has a name, and nobody but the printer's account asks, renews or ends, or reads the name", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FPrinters Printers(Sal);
			const st_id One = AddWaiting(Printers.Desk, "one");
			const auto Claims = [&](const Server::FHeaders& Who, const std::string& Station)
			{ return Call(Who, "ir.printer", "claim_job", {Printers.Desk}, {Station}); };
			CHECK(Has(Claims(Eva, "").Error(), "what it is called") && Has(Claims(Eva, std::string(65, 'x')).Error(), "what it is called"));
			CHECK(Claims(Sal, "front").Status >= 400 && Claims(Admin, "front").Status >= 400);
			CHECK_EQ(TakenJobs(Claims(Eva, std::string(64, 'x'))), std::vector<st_id>{One});
			for (const Server::FHeaders& Who : {std::cref(Sal), std::cref(Admin)})
			{ // even with the right name
				CHECK(Call(Who, "ir.printer.job", "renew_claim", {One}, {std::string(64, 'x')}).Status >= 400);
				CHECK(Call(Who, "ir.printer.job", "end_claim", {One}, {std::string(64, 'x'), true}).Status >= 400);
			}
			CHECK_EQ(On(Eva, "ir.printer.job", "read", {{"ids", {One}}, {"fields", {"station"}}}).Status, 400);
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{1});
		});

		Run("printers: two sessions of the station account asking at once are handed each waiting document only once", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no row lock to wait on while the station account is asking");
				return;
			}
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders First = LogIn("eva", EvaPw);
			const Server::FHeaders Second = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			const st_id One = AddWaiting(Printers.Desk, "one");
			const st_id Two = AddWaiting(Printers.Desk, "two");
			MakeClaimsLong();
			auto Holds = Host::NewEnv();
			Core::Owner(Holds.get())->Store().LockRow("ir_printer", Printers.Desk); // both wait to note that it asked
			FRemote Before{};
			FRemote After{};
			std::thread FirstCall([&]
			{ Before = Call(First, "ir.printer", "take_jobs", {Printers.Desk}); });
			std::thread SecondCall([&]
			{ After = Call(Second, "ir.printer", "take_jobs", {Printers.Desk}); });
			const bool bBothWait = Becomes([&]
			{ return HowManyWaitForALock(Program().Opened) >= 2; });
			Holds.reset();
			FirstCall.join();
			SecondCall.join();
			CHECK(bBothWait);
			CheckHandedOnce(Before, After, {One, Two});
		});

		Run("printers: a station that asks again as its time ends, and one that takes the document in that moment: only one is told it has it", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no lock that tells of who waits for it");
				return;
			}
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders First = LogIn("eva", EvaPw);
			const Server::FHeaders Second = LogIn("eva", EvaPw);
			const FPrinters Printers(Sal);
			MakeClaimsLong();
			for (const bool bRenewsFirst : {true, false})
			{
				const st_id One = AddWaiting(Printers.Desk, "one");
				CHECK_EQ(TakenJobs(Call(First, "ir.printer", "claim_job", {Printers.Desk}, {"front"})), std::vector<st_id>{One});
				EndsIn(One, 0);
				auto Holds = Host::NewEnv();
				Core::Owner(Holds.get())->Store().LockRow("ir_printer_job", One); // whoever comes first stops at the job, having looked at it
				FRemote Renewed{};
				FRemote Claimed{};
				const std::function<void()> Renews = [&]
				{ Renewed = Call(First, "ir.printer.job", "renew_claim", {One}, {"front"}); };
				const std::function<void()> Claims = [&]
				{ Claimed = Call(Second, "ir.printer", "claim_job", {Printers.Desk}, {"back"}); };
				const auto Wait = [](int Count)
				{ return Becomes([&]
				  { return HowManyWaitForALock(Program().Opened) >= Count; }); };
				std::thread Earlier(bRenewsFirst ? Renews : Claims);
				const bool bOneWaits = Wait(1);
				std::thread Later(bRenewsFirst ? Claims : Renews);
				const bool bBothWait = Wait(2);
				Holds.reset();
				Earlier.join();
				Later.join();
				CHECK(bOneWaits && bBothWait);
				CHECK_EQ(Claimed.Status, 200);
				CHECK_EQ(Renewed.Status == 200, bRenewsFirst); // who came first has it
				CHECK_EQ(TakenJobs(Claimed), bRenewsFirst ? std::vector<st_id>() : std::vector<st_id>{One});
				CHECK(bRenewsFirst || Renewed.Error() == "Another station has this document now.");
				CHECK_EQ(Call(First, "ir.printer.job", "end_claim", {One}, {bRenewsFirst ? "front" : "back", true}).Status, 200);
			}
		});

		Run("printers: with forty-nine documents waiting, two senders at once are let through one at a time", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no row lock and triggers to hold both senders between their count and their document");
				return;
			}
			FLoginWorld World;
			const FKeptFiles Files;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders First = LogIn("sal", SalPw);
			const Server::FHeaders Second = LogIn("sal", SalPw);
			const FPrinters Printers(Sal);
			for (int Index = 0; Index < 49; ++Index)
			{
				AddWaiting(Printers.Desk, "waiting");
			}
			RunByHand(Program().Opened, "CREATE FUNCTION t_printer_gate() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_advisory_xact_lock(hashtextextended(concat_ws(chr(31), current_schema(), 'strata printer senders'), 0)); RETURN NEW; END $$;"
			                            "CREATE TRIGGER t_printer_gate BEFORE INSERT ON ir_printer_job FOR EACH ROW EXECUTE FUNCTION t_printer_gate()");
			auto Holds = Host::NewEnv();
			Core::Owner(Holds.get())->Store().LockKey("strata printer senders"); // the first waits with its document, having counted; the second for the printer, or it counted the same
			FRemote FirstSent{};
			FRemote SecondSent{};
			std::thread FirstSend([&]
			{ FirstSent = Send(First, World.Own, Printers.Document, Printers.Desk); });
			std::thread SecondSend([&]
			{ SecondSent = Send(Second, World.Own, Printers.Document, Printers.Desk); });
			const bool bBothWait = Becomes([&]
			{ return HowManyWaitForALock(Program().Opened) >= 2; });
			Holds.reset();
			FirstSend.join();
			SecondSend.join();
			CHECK(bBothWait);
			CHECK_EQ(WaitingFor(Printers.Desk), int64_t{50});
			const int Allowed = (FirstSent.Status == 200 ? 1 : 0) + (SecondSent.Status == 200 ? 1 : 0);
			CHECK_EQ(Allowed, 1);
			const FRemote& Refused = FirstSent.Status == 200 ? SecondSent : FirstSent;
			CHECK(Has(Refused.Error(), "50 documents waiting"));
		});
	}

	void ServerPrinterTestsEach()
	{
		PrinterTests();
	}
} // namespace

extern const FArea ServerPrinterTests;
constinit const FArea ServerPrinterTests("printers", {}, ServerPrinterTestsEach);

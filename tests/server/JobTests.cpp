// Background jobs: who runs them and as whom, what comes of one that fails, is stopped or loses its server, and an
// import that runs as one.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/FairTurns.h"
#include "basics/Values.h"
#include "login/Auth.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include "worlds/OtherServer.h"

#include "basics/JobBell.h"
#include "jobs/Jobs.h"
#include "jobs/RunningJobs.h"
#include "mounting/AppsTurn.h"
#include "server/Gate.h"
#include "server/ServerJobs.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"
#include "swarm/Swarm.h"
#include "worlds/ServersWorld.h"
#include <access/AgentLimits.h>
#include <base/models/ir_cron.h>
#include <base/models/ir_job.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(const FEnv&)>> GInside; // what the test does in the middle of the job
	constinit TOfTest<FStrings> GToldOfJobs;                     // what an app beneath all others was told of jobs
	bool GTellingFails = false;                                  // whether that app fails when it is told of a failure
	std::atomic<int> GJobAttempts{0};                            // how often a job's method was called
	constinit TOfTest<std::function<void(st_id)>> GBeforeWrite;  // what the test does just before a note that was read is changed
	// What the test does once a job was made and is not saved yet.
	constinit TOfTest<std::function<void(const FEnv&)>> GWhenPlanned;
} // namespace

// Beneath the mail app, which tells the administrators of a job that failed: this is still asked. Apps are set up in the
// order of their names where nothing else decides, so this one is named to come before "mail".
struct FJobTold : TModel<FJobTold>
{
	STRATA_MODEL_CLASS(FJobTold)
	static constexpr auto _inherit = "ir.job";

	STRATA_METHOD("create", OnCreate)
	FRecordset OnCreate_Implementation(FSuper Super, FVals Vals)
	{
		FRecordset Made = Super(Vals);
		if (*GWhenPlanned)
		{
			(*GWhenPlanned)(Env());
		}
		return Made;
	}
	STRATA_METHOD("_tell_failed", TellFailed)
	void TellFailed_Implementation(FSuper Super)
	{
		Super();
		GToldOfJobs->emplace_back("failed");
		if (GTellingFails)
		{
			throw FError("nobody could be told");
		}
	}
	STRATA_METHOD("_tell_settled", TellSettled)
	void TellSettled_Implementation(FSuper Super)
	{
		Super();
		GToldOfJobs->emplace_back("settled");
	}
};

STRATA_STATIC_APP(AppBelowMail, "below_mail", "1.0", "")
{
	App.Register<FJobTold>();
}

// Notes that people leave: each job of these tests writes some.
struct FJobNote : TModel<FJobNote>
{
	STRATA_MODEL_CLASS(FJobNote)
	static constexpr auto _name = "tjob.note";
	static constexpr auto _description = "Note";
	FChar Text = Char("text").Required();
	FMany2one CompanyId = Many2one("company_id", "res.company").DefaultFrom("_default_company");
	FConstraint NotBad = Check("check_not_bad", FDomain{{.Field = "text", .OperatorCode = ST_NE, .Value = "bad"}}, "This is a bad note.");

	// Adds "seen" to these notes, and a note of who does it, where and how.
	STRATA_METHOD("_mark", Mark)
	void Mark_Implementation()
	{
		for (const FJobNote& Note : *this)
		{
			Base::Write(Note, Env().Vals({{"text", Env().Hold(std::string(Note.Get("text").AsStr()) + " seen")}}));
		}
		Create({{"text", Env().Hold("by " + std::to_string(Env().Uid()) + (Env().IsSudo() ? " sudo" : "") + " in " + std::to_string(Env().Company().Id()) + " " + Env().Lang())}});
		Base::NoteProgress(Env(), 1, 2);
		if (*GInside)
		{
			(*GInside)(Env());
		}
		Base::NoteProgress(Env(), 2, 2);
	}
	STRATA_METHOD("_fail", Fail)
	[[noreturn]] void Fail_Implementation()
	{
		Create({{"text", "must not stay"}});
		throw FError("no luck today");
	}
	// The same two, made to be run by a scheduled action.
	STRATA_METHOD("_cron_mark", CronMark)
	void CronMark_Implementation()
	{
		Mark();
	}
	STRATA_METHOD("_cron_fail", CronFail)
	void CronFail_Implementation()
	{
		Fail();
	}
	// Breaks as what the server did not write says it, and refuses with another program's words in what it says.
	STRATA_METHOD("_break", Break)
	[[noreturn]] void Break_Implementation()
	{
		throw std::runtime_error("cannot open C:\\Strata\\secret folder\\notes.txt\nwith password=hunter2");
	}
	STRATA_METHOD("_pass_on", PassOn)
	[[noreturn]] void PassOn_Implementation()
	{
		throw FError("the printer said:\n/srv/print/queue is full, token: hunter2");
	}
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		if (const std::function<void(st_id)> Before = std::exchange(*GBeforeWrite, nullptr))
		{
			(void)Get("text").AsStr(); // read, so that a change of somebody else's is a clash
			Before(Id());
			*GBeforeWrite = Before;
		}
		return Super(Vals);
	}
	// Changes the notes, with the test doing what it likes between their read and their write.
	STRATA_METHOD("_change", Change)
	void Change_Implementation()
	{
		++GJobAttempts;
		for (const FJobNote& Note : *this)
		{
			const std::string Before = std::string(Note.Get("text").AsStr());
			if (*GInside)
			{
				(*GInside)(Env());
			}
			Base::Write(Note, Env().Vals({{"text", Env().Hold(Before + " changed")}}));
		}
	}
	// Refuses for a reason that is no clash, and says how often it was run.
	STRATA_METHOD("_refuse", Refuse)
	[[noreturn]] void Refuse_Implementation()
	{
		++GJobAttempts;
		throw FError("no luck today");
	}
};

STRATA_STATIC_APP(AppTjob, "tjob", "1.0", "sale")
{
	App.Register<FJobNote>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "note_user,note,model_tjob_note,base.group_user,1,0,0,0\n"
	                                         "note_sales,note,model_tjob_note,sale.group_sale_salesman,1,1,1,1\n");
}

namespace
{
	struct FJobWorld : FLoginWorld
	{
		Server::FHeaders AsSal{}, AsNia{}, AsEva{}, AsAdmin{};
		FJobWorld() noexcept(false)
			: FLoginWorld(true, {"below_mail", "sale", "tjob"})
		{
			*GInside = nullptr;
			*GBeforeWrite = nullptr;
			GToldOfJobs->clear();
			GTellingFails = false;
			GJobAttempts = 0;
			Core::Jobs::GRowPatienceMs = 300000; // longer than any wait for a row on a busy computer
			GiveImportRole(Sal);                 // they import
			GiveImportRole(Eva);
			AsSal = LogIn("sal", SalPw);
			AsNia = LogIn("nia", NiaPw);
			AsEva = LogIn("eva", EvaPw);
			AsAdmin = LogIn("admin", AdminPw);
			AsSystem([](FEnv& Env) { // those Strata ships
				Base::Write(Base::Search(Env["ir.cron"], FDomain()), Env.Vals({{"active", false}}));
				Env.Commit();
			});
		}
		~FJobWorld()
		{
			Core::Jobs::GRowPatienceMs = 10000;
			TakeDown("letting go of what a test did to the jobs", []
			{
				*GInside = nullptr; // first: they use what this test had, and have to be gone whatever goes wrong below
				*GBeforeWrite = nullptr;
				Core::Jobs::LimitEach(Core::FTurnRules::NoBound);
			});
		}
		FJobWorld(const FJobWorld&) = delete;
		FJobWorld& operator=(const FJobWorld&) = delete;
		FJobWorld(FJobWorld&&) = delete;
		FJobWorld& operator=(FJobWorld&&) = delete;
	};

	[[noreturn]] void ThrowOfJob(std::string& /*unused*/)
	{
		throw FError("a job threw");
	}

	// A job of Sal's that calls this method of a new note.
	st_id Start(const FLoginWorld& World, const char* Method, bool bSudo = false)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
		const FEnv Env(Handle.get());
		const FRecordset Note = Base::Create(Env["tjob.note"], Env.Vals({{"text", "note"}}));
		const st_id Id = Base::Later(bSudo ? Note.Sudo() : Note, Method, "Notes").Id();
		Env.Commit();
		return Id;
	}
	// A job of this person's that calls this method of no notes, due so many seconds ago.
	st_id StartFor(st_id Person, int SecondsAgo, const char* Method = "_mark")
	{
		const Host::FEnvPtr Handle = (Person != 0) ? Host::NewEnvAs(Person) : Host::NewEnv();
		const FEnv Env(Handle.get());
		const FRecordset Job = Base::Later(Env["tjob.note"], Method, "Notes").Sudo();
		Base::Write(Job, Env.Vals({{"nextcall", Now().AddSeconds(-SecondsAgo)}}));
		Env.Commit();
		return Job.Id();
	}
	// Somebody's save that stays open and keeps a row, for as long as this lives.
	class FRowHeld
	{
	public:
		FRowHeld(const char* Table, st_id Id)
		{
			Core::Owner(Handle.get())->Store().LockRow(Table, Id);
		}
		FRowHeld(const FRowHeld&) = delete;
		FRowHeld& operator=(const FRowHeld&) = delete;
		FRowHeld(FRowHeld&&) = delete;
		FRowHeld& operator=(FRowHeld&&) = delete;
		~FRowHeld() = default;
		[[nodiscard]] const FEnv& Env() const noexcept
		{
			return Theirs;
		}

	private:
		const Host::FEnvPtr Handle = Host::NewEnv();
		const FEnv Theirs{Handle.get()};
	};
	// A job taken by this server that runs until this goes.
	class FTakenHere
	{
	public:
		explicit FTakenHere(const Core::Jobs::FTaken& Taken)
			: Job(std::make_shared<Core::Jobs::FRunningJob>(Taken.Id, Taken.Takes)), Turn(Job)
		{
		}
		FTakenHere(const FTakenHere&) = delete;
		FTakenHere& operator=(const FTakenHere&) = delete;
		FTakenHere(FTakenHere&&) = delete;
		FTakenHere& operator=(FTakenHere&&) = delete;
		~FTakenHere() = default;
		[[nodiscard]] bool IsToStop() const noexcept
		{
			return Job->IsToStop();
		}

	private:
		const std::shared_ptr<Core::Jobs::FRunningJob> Job;
		const Core::Jobs::FRunningJob::FTurn Turn;
	};
	// The note that Start made.
	st_id OnlyNote()
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{ Id = Base::Search(Env["tjob.note"], FDomain()).Id(); });
		return Id;
	}
	// Runs what is due; gives how many jobs ran and what went wrong.
	std::pair<int, std::string> RunDue()
	{
		std::string Problems;
		const int Ran = Host::RunDueJobs(Problems);
		return {Ran, Problems};
	}
	// A job as the system sees it.
	FJsonDoc Seen(st_id Id)
	{
		FJsonDoc Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Job = Env["ir.job"].Browse({Id});
			for (const char* Field : {"state", "problem", "name"})
			{
				Out[Field] = Job.Get(Field).IsNull() ? "" : std::string(Job.Get(Field).AsStr());
			}
			for (const char* Field : {"failures", "done_count", "total_count", "takes"})
			{
				Out[Field] = Job.Get(Field).AsInt();
			}
			Out["settled"] = Job.Get("settled").AsBool();
			Out["stopping"] = Job.Get("stopping").AsBool();
			Out["ended"] = !Job.Get("date_done").IsNull();
			Out["seen"] = Job.Get("seen_at").IsNull() ? -1 : (Now().Micros - Job.Get("seen_at").AsDatetime().Micros + 500000) / 1000000;
		});
		return Out;
	}
	FStrings Notes()
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Note : Base::Search(Env["tjob.note"], FDomain().OrderBy("id")))
			{
				Out.emplace_back(Note.Get("text").AsStr());
			}
		});
		return Out;
	}
	// Whether the job runs again so many seconds from a moment between `Before`, which was before it failed, and now, however
	// long that was.
	bool WaitsFrom(st_id Id, int64_t Seconds, const FDatetimeValue& Before)
	{
		int64_t Next = 0;
		AsSystem([&](FEnv& Env)
		{ Next = Env["ir.job"].Browse({Id}).Get("nextcall").AsDatetime().Micros - (Seconds * 1000000); });
		return Next >= Before.Micros && Next <= Now().Micros;
	}
	// Whether somebody said between `Before` and now, by the database's clock, that the job lives.
	bool IsSeenSince(st_id Id, const FDatetimeValue& Before)
	{
		const Core::Jobs::FSystemEnv System;
		const FDatetimeValue At = System.Job(Id).Get("seen_at").AsDatetime();
		return At > Before.AddSeconds(-1) && At <= System.DatabaseNow(); // kept in whole seconds
	}
	void Put(st_id Id, const char* Field, const FValue& Value)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["ir.job"].Browse({Id}), Env.Vals({{Field, Value}}));
			Env.Commit();
		});
	}
	// Its time has come, whatever it waits for.
	void MakeDue(st_id Id)
	{
		Put(Id, "nextcall", Now().AddSeconds(-5));
	}
	int64_t ToDo(st_id Person)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.job.activity"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}}); });
		return Count;
	}
	FRemote Call(const Server::FHeaders& Who, st_id Id, const std::string& Method)
	{
		return On(Who, "ir.job", "call/" + Method, {{"ids", {Id}}});
	}

	void RunningTests()
	{
		Run("jobs: one runs after what asked for it was saved, as the same person in the same language", []
		{
			const FJobWorld World;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				Base::Later(Env["tjob.note"], "_mark", "Never saved");
				Env.Rollback();
			}
			CHECK_EQ(RunDue().first, 0);
			st_id Id = 0;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FContextScope Lang = Env.WithContext({{"lang", "fr"}});
				Id = Base::Later(Cast<FJobNote>(Env["tjob.note"]).Create({{"text", "one"}}), "_mark", "Notes").Id();
				Env.Commit();
			}
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["ended"] == false);
			CHECK(RunDue() == std::pair(1, std::string()));
			const std::string By = "by " + std::to_string(World.Sal);
			const std::string In = " in " + std::to_string(World.Company) + " ";
			CHECK(Notes() == (FStrings{"one seen", By + In + "fr"}));
			const FJsonDoc Job = Seen(Id);
			CHECK(Job["state"] == "done" && Job["done_count"] == 2 && Job["total_count"] == 2 && Job["ended"] == true);
			CHECK_EQ(RunDue().first, 0);
			Start(World, "_mark", true);
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Notes().back(), By + " sudo" + In);
			AsSystem([&](FEnv& Env) { // the server's own work is the system's, and everybody's companies are its
				Base::Later(Env["tjob.note"], "_mark", "The server's");
				Env.Commit();
			});
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Notes().back(), "by 1 sudo" + In);
			CHECK(Seen(Id)["state"] == "done" && !Core::Jobs::FRunningJob::OnThisThread()); // only a scheduled action's earlier runs are forgotten
			AsSystem([](FEnv& Env)
			{ Base::NoteProgress(Env, 1, 2); }); // outside of a job it is nothing
		});
		Run("jobs: what waited or ran in a database when it was copied is not run in the copy, unless somebody asks; a delete in steps goes on", []
		{
			const FJobWorld World;
			const st_id Waits = Start(World, "_mark");
			const st_id Runs = Start(World, "_mark");
			const st_id Over = Start(World, "_mark");
			const st_id Deletes = Start(World, "_mark");
			Put(Runs, "state", "running");
			Put(Over, "state", "done");
			Put(Deletes, "saves_as_it_goes", FValue(true));
			AsSystem([](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"]).SettleCopy();
				Env.Commit();
			});
			for (const st_id Id : {Waits, Runs})
			{
				CHECK(Seen(Id)["state"] == "stopped" && Seen(Id)["ended"] == true && Has(Seen(Id)["problem"].get<std::string>(), "copied or backed up"));
			}
			CHECK(Seen(Over)["state"] == "done" && Seen(Over)["problem"] == FJsonDoc(""));
			CHECK(RunDue() == std::pair(1, std::string()) && Seen(Deletes)["state"] == "done");
			CHECK_EQ(Call(World.AsSal, Waits, "try_again").Status, 200);
			CHECK(RunDue().first == 1 && Seen(Waits)["state"] == "done" && Seen(Runs)["state"] == "stopped");
		});
		Run("jobs: one that fails is undone, tried again after longer waits, and then given up until somebody looks", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_fail");
			const st_id Admin = Administrator();
			FDatetimeValue Before = Now();
			const std::pair<int, std::string> Ran = RunDue();
			CHECK(Ran == std::pair(1, std::string("job 'Notes': no luck today")));
			CHECK(Notes() == (FStrings{"note"}));
			for (const int Wait : {60, 300, 1800, 7200})
			{
				const FJsonDoc Job = Seen(Id);
				CHECK(Job["state"] == "waiting" && Job["problem"] == "no luck today");
				CHECK(WaitsFrom(Id, Wait, Before));
				CHECK_EQ(RunDue().first, 0);
				CHECK_EQ(ToDo(Admin), int64_t{0});
				MakeDue(Id);
				Before = Now();
				CHECK_EQ(RunDue().first, 1);
			}
			CHECK(Seen(Id)["state"] == "failed" && Seen(Id)["failures"] == 5);
			MakeDue(Id);
			CHECK_EQ(RunDue().first, 0);
			CHECK(ToDo(Admin) == 1 && ToDo(World.Sal) == 0);
			CHECK_EQ(NoticesOf("job"), (FStrings{"1: The background job \"Notes\" failed: no luck today"}));
			CHECK_EQ(Call(World.AsSal, Id, "put_aside").Status, 200);
			CHECK(Seen(Id)["settled"] == true && ToDo(Admin) == 0);
			CHECK_EQ(*GToldOfJobs, (FStrings{"failed", "settled"}));
			CHECK_EQ(Call(World.AsSal, Id, "try_again").Status, 200);
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0 && Seen(Id)["settled"] == false && Seen(Id)["problem"] == FJsonDoc(""));
			CHECK_EQ(RunDue().first, 1);
			Put(Id, "most_tries", FValue(2));
			MakeDue(Id);
			RunDue();
			CHECK(Seen(Id)["state"] == "failed" && ToDo(Admin) == 1);
			CHECK_EQ(NoticesOf("job"), (FStrings{"2: The background job \"Notes\" failed: no luck today"})); // the same job, not seen to yet
			CHECK_EQ(Call(World.AsAdmin, Id, "try_again").Status, 200);
			CHECK_EQ(ToDo(Admin), int64_t{0});
			// One that waits for its next try is tried at once when somebody asks.
			const st_id Again = Start(World, "_fail");
			RunDue();
			Before = Now();
			CHECK_EQ(Call(World.AsSal, Again, "try_again").Status, 200);
			CHECK(Seen(Again)["failures"] == 0 && WaitsFrom(Again, 0, Before));
			// A job that was planned for something that is no longer there.
			const st_id Odd = Start(World, "_nothing");
			CHECK_EQ(RunDue().first, 2);
			CHECK(Strata::HasPart(Seen(Odd)["problem"].get<std::string>(), "_nothing"));
			// Fewer tries allowed while it waits: the try it waits for is still made.
			const st_id Fewer = Start(World, "_fail");
			CHECK_EQ(RunDue().first, 1);
			Put(Fewer, "most_tries", FValue(1));
			MakeDue(Fewer);
			CHECK(RunDue().first == 1 && Seen(Fewer)["state"] == "failed");
		});
		Run("jobs: when the apps cannot be told that one failed, that is said too, and the job stays failed", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_fail");
			Put(Id, "most_tries", FValue(1));
			GTellingFails = true;
			CHECK(RunDue() == std::pair(0, std::string("job 'Notes': no luck today\nnobody could be told")));
			GTellingFails = false;
			CHECK(Seen(Id)["state"] == "failed" && RunDue().first == 0);
		});
		Run("jobs: the work of somebody who was archived does not go on", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			RunDue();
			CHECK(Seen(Id)["state"] == "failed" && Seen(Id)["failures"] == 1);
			CHECK(Notes() == (FStrings{"note"}));
		});
		Run("jobs: one that gave up, or failed, between a look at it and its stop is stopped too, and one that is over stays as it is", []
		{
			const FJobWorld World;
			const st_id Waits = Start(World, "_mark");
			const st_id Over = Start(World, "_mark");
			Put(Over, "state", "failed");
			for (const st_id Id : {Waits, Over})
			{
				Core::Jobs::AskToStop(Id); // as Stop does for one that it saw running
			}
			CHECK(Seen(Waits)["state"] == "stopped" && Seen(Waits)["stopping"] == false && Seen(Waits)["ended"] == true);
			CHECK(Seen(Over)["state"] == "failed" && Seen(Over)["stopping"] == false);
			CHECK_EQ(RunDue().first, 0);
		});
		Run("jobs: one can be stopped while it waits and while it runs, and what it did is undone", []
		{
			const FJobWorld World;
			const st_id Waits = Start(World, "_mark");
			CHECK_EQ(Call(World.AsSal, Waits, "stop").Status, 200);
			CHECK_EQ(Seen(Waits)["state"], FJsonDoc("stopped"));
			CHECK_EQ(RunDue().first, 0);
			const st_id Runs = Start(World, "_mark");
			*GInside = [&](const FEnv&)
			{
				CHECK_EQ(Call(World.AsSal, Runs, "stop").Status, 200);
				CHECK_EQ(Seen(Runs)["state"], FJsonDoc("running"));
				Core::Jobs::Beat();
				CHECK(Seen(Runs)["done_count"] == 1 && Seen(Runs)["total_count"] == 2);
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Seen(Runs)["state"] == "stopped" && Seen(Runs)["stopping"] == false && Seen(Runs)["ended"] == true);
			CHECK(Notes() == (FStrings{"note", "note"}));
			*GInside = nullptr;
			CHECK_EQ(Call(World.AsSal, Runs, "try_again").Status, 200);
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Seen(Runs)["state"], FJsonDoc("done"));
			for (const char* Nothing : {"stop", "try_again"})
			{ // what is done stays done
				CHECK_EQ(Call(World.AsSal, Runs, Nothing).Status, 200);
				CHECK_EQ(Seen(Runs)["state"], FJsonDoc("done"));
			}
		});
		Run("jobs: one whose server has to do something else first starts over, and that is no failure", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			int Times = 0;
			*GInside = [&](const FEnv&)
			{ Core::Jobs::Interrupt(++Times == 1); };
			std::string Problems;
			Core::Jobs::RunTaken(MustBeThere(Core::Jobs::TakeNext()), Problems);
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0 && Problems.empty());
			CHECK(Notes() == (FStrings{"note"}));
			CHECK(!Core::Jobs::TakeNext().has_value()); // it is due, and waits until the server is done with the other thing
			Core::Jobs::Interrupt(false);
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Seen(Id)["state"], FJsonDoc("done"));
		});
		Run("jobs: one that uses more of the processor than it may is stopped for good, at the database or where it says how far it is", []
		{
			const FJobWorld World;
			const std::shared_ptr<void> Restored(nullptr, [](void*) noexcept
			{ Core::Jobs::LimitWork(std::chrono::milliseconds(0)); });
			// Works until it is stopped, or for long enough to show that nothing stopped it before it came to be saved.
			bool bUnstopped = false;
			const auto WorkBy = [&bUnstopped](std::function<void(const FEnv&)> Step) noexcept
			{
				return [EachTurn = std::move(Step), &bUnstopped](const FEnv& Env)
				{
					++GJobAttempts;
					const auto Begun = std::chrono::steady_clock::now();
					while (std::chrono::steady_clock::now() - Begun < std::chrono::seconds(20))
					{
						EachTurn(Env);
					}
					bUnstopped = true;
				};
			};
			for (const auto& Step : std::vector<std::function<void(const FEnv&)>>{[](const FEnv& Env)
			{ Base::Search(Env["tjob.note"], FDomain{{.Field = "text", .OperatorCode = ST_EQ, .Value = "none"}}); }, [](const FEnv& Env)
			{ Base::NoteProgress(Env, 1, 2); }})
			{
				Core::Jobs::LimitWork(std::chrono::milliseconds(200));
				GJobAttempts = 0;
				*GInside = WorkBy(Step);
				const st_id Long = Start(World, "_mark");
				CHECK_EQ(RunDue().first, 1);
				CHECK(Seen(Long)["state"] == "failed" && Has(Seen(Long)["problem"].get<std::string>(), "limit_time_cpu_cron"));
				CHECK(GJobAttempts.load() == 1 && !bUnstopped);
				*GInside = nullptr; // the next on the same thread has its own time
				const st_id Short = Start(World, "_mark");
				CHECK_EQ(RunDue().first, 1);
				CHECK_EQ(Seen(Short)["state"], FJsonDoc("done"));
			}
		});
		Run("jobs: with no limit a job uses as much of the processor as it likes", []
		{
			const FJobWorld World;
			CHECK_EQ(Core::Jobs::WorkLimit().count(), int64_t{0});
			*GInside = [](const FEnv& Env)
			{
				for (int Times = 0; Times < 2000; ++Times)
				{
					Base::Search(Env["tjob.note"], FDomain{{.Field = "text", .OperatorCode = ST_EQ, .Value = "none"}});
				}
			};
			const st_id Id = Start(World, "_mark");
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Seen(Id)["state"], FJsonDoc("done"));
		});
		Run("jobs: a statement of one is stopped past its time, and it is tried again", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no statement to stop");
				return;
			}
			const FJobWorld World;
			const std::shared_ptr<void> Restored(nullptr, [](void*) noexcept
			{ Core::Jobs::LimitWork(std::chrono::milliseconds(0)); });
			RunByHand(Program().Opened, "CREATE FUNCTION t_slow_note() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.5); RETURN NULL; END $$; "
			                            "CREATE TRIGGER t_slow_note BEFORE UPDATE ON tjob_note FOR EACH STATEMENT EXECUTE FUNCTION t_slow_note()");
			const st_id Id = Start(World, "_mark");
			Core::Jobs::LimitWork(std::chrono::seconds(1));
			CHECK_EQ(RunDue().first, 1);
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 1 && Notes() == FStrings{"note"});
			Core::Jobs::LimitWork(std::chrono::milliseconds(0));
			MakeDue(Id);
			CHECK_EQ(RunDue().first, 1);
			CHECK_EQ(Seen(Id)["state"], FJsonDoc("done"));
		});
		Run("jobs: while the server has something else to do first none is taken, and one that gave way is not taken again until after it", []
		{
			const FJobWorld World;
			const st_id First = Start(World, "_mark");
			const st_id Second = Start(World, "_mark");
			Core::Jobs::Interrupt(true);
			CHECK_EQ(RunDue().first, 0);
			CHECK_EQ(Seen(First)["takes"], FJsonDoc(0));
			Core::Jobs::Interrupt(false);
			*GInside = [](const FEnv&)
			{ Core::Jobs::Interrupt(true); };
			CHECK_EQ(RunDue().first, 1); // it ends: given back and taken again, it went on for as long as the server was busy
			CHECK(Seen(First)["state"] == "waiting" && Seen(First)["takes"] == 1 && Seen(First)["failures"] == 0);
			CHECK_EQ(Seen(Second)["takes"], FJsonDoc(0));
			*GInside = nullptr;
			// Whoever waits for a job looks at once when it is over: without the ring this waits past the time a test has.
			Core::JobBell::Wait(std::chrono::seconds(0));
			Core::Jobs::Interrupt(false);
			Core::JobBell::Wait(std::chrono::hours(24));
			CHECK_EQ(RunDue().first, 2);
			CHECK(Seen(First)["state"] == "done" && Seen(First)["takes"] == 2);
			CHECK(Seen(Second)["state"] == "done" && Seen(Second)["takes"] == 1);
		});
		Run("jobs: one of which it cannot be read what it is to work on is given up at once, and the next one runs (593)", []
		{
			const FJobWorld World;
			for (const char* const List : {"record_ids", "companies"})
			{
				for (const char* const Text : {"\"no list\"", "{}", R"(["1"])", "[1.5]", "[9223372036854775808]"})
				{
					const st_id Id = Start(World, "_mark");
					Put(Id, List, Text);
					const st_id Next = Start(World, "_mark");
					CHECK(RunDue() == std::pair(1, std::string()));
					const FJsonDoc Job = Seen(Id);
					CHECK(Job["state"] == "failed" && Job["takes"] == 1 && Job["ended"] == true && Has(Job.dump(), "What it was to work on cannot be read."));
					CHECK(Seen(Next)["state"] == "done");
				}
			}
		});
		Run("jobs: one whose server was lost is taken by another, and only the last to take it may finish it", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			CHECK(Core::Jobs::TakeNext().has_value()); // and this server is gone
			CHECK(!Core::Jobs::TakeNext().has_value());
			Put(Id, "seen_at", Now().AddSeconds(-100));
			CHECK(!Core::Jobs::TakeNext().has_value());
			Put(Id, "seen_at", Now().AddSeconds(-130));
			*GInside = [&](const FEnv&) { // it was only slow: another has taken its job meanwhile
				Put(Id, "seen_at", Now().AddSeconds(-130));
				CHECK_EQ(MustBeThere(Core::Jobs::TakeNext()).Takes, int64_t{3});
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Notes() == (FStrings{"note"}));
			CHECK(Seen(Id)["state"] == "running" && Seen(Id)["failures"] == 2);
			// One that takes every server down with it is given up in the end.
			Put(Id, "failures", FValue(4));
			Put(Id, "seen_at", Now().AddSeconds(-130));
			CHECK(!Core::Jobs::TakeNext().has_value());
			CHECK(Seen(Id)["state"] == "failed" && Seen(Id)["failures"] == 5 && ToDo(Administrator()) == 1);
			// It has an end, so that it is cleared after a quarter of a year, and is taken from the last that ran it (F42).
			CHECK(Seen(Id)["takes"] == 4 && Seen(Id)["ended"] == true);
		});
		Run("jobs: one that runs writes how far it is when that is news, and that it lives every thirty seconds", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			const Core::Jobs::FTaken Taken = MustBeThere(Core::Jobs::TakeNext());
			Core::Jobs::FRunningJob Here(Id, Taken.Takes);
			const auto BeatAt = [&](int64_t Second)
			{
				Put(Id, "seen_at", Now().AddSeconds(-100));
				const FDatetimeValue Before = Core::Jobs::FSystemEnv().DatabaseNow();
				Here.Beat(Core::Jobs::FRunningJob::FClock::time_point(std::chrono::seconds(Second)));
				return IsSeenSince(Id, Before);
			};
			CHECK(BeatAt(1000) && !Here.IsToStop()); // the first time
			CHECK(!BeatAt(1030));                    // nothing new
			Here.NoteProgress(1, 2, false);
			CHECK(BeatAt(1030) && Seen(Id)["done_count"] == 1 && Seen(Id)["total_count"] == 2); // news
			CHECK(!BeatAt(1060));
			CHECK(BeatAt(1061));
			// What has ended is not spoken for any more.
			std::string Problems;
			Core::Jobs::RunTaken(Taken, Problems);
			CHECK_EQ(Seen(Id)["state"], FJsonDoc("done"));
			Put(Id, "seen_at", Now().AddSeconds(-100));
			Core::Jobs::Beat();
			CHECK(Seen(Id)["seen"] >= 99);
		});
		Run("jobs: the heartbeat goes on for the others when a job's row is deleted or another server's (293)", []
		{
			const FJobWorld World;
			std::map<st_id, std::shared_ptr<Core::Jobs::FRunningJob>> Here;
			std::vector<std::unique_ptr<Core::Jobs::FRunningJob::FTurn>> Turns;
			for (int Count = 0; Count < 3; ++Count)
			{
				Start(World, "_mark");
				const Core::Jobs::FTaken Taken = MustBeThere(Core::Jobs::TakeNext());
				Here[Taken.Id] = std::make_shared<Core::Jobs::FRunningJob>(Taken.Id, Taken.Takes);
				Turns.push_back(std::make_unique<Core::Jobs::FRunningJob::FTurn>(Here[Taken.Id]));
			}
			const st_id Gone = Here.begin()->first;
			const st_id Other = std::next(Here.begin())->first;
			const st_id Lives = Here.rbegin()->first;
			{
				const Core::Jobs::FSystemEnv System;
				Base::Unlink(System.Job(Gone));
				System.Env.Commit();
			}
			Put(Other, "takes", FValue(int64_t{9}));
			for (const st_id Id : {Other, Lives})
			{
				Put(Id, "seen_at", Now().AddSeconds(-100));
				Put(Id, "stopping", FValue(true));
			}
			const FDatetimeValue Before = Core::Jobs::FSystemEnv().DatabaseNow();
			Core::Jobs::Beat();
			CHECK(IsSeenSince(Lives, Before) && Here[Lives]->IsToStop());
			CHECK(Seen(Other)["seen"] >= 99 && !Here[Other]->IsToStop()); // the other server speaks for it
			Turns.clear();
		});
		Run("jobs: one that another has taken, finished or is at work on is left alone, and is not waited for", []
		{
			const FJobWorld World;
			const st_id First = Start(World, "_mark");
			const st_id Taken = Start(World, "_mark");
			const st_id Finished = Start(World, "_mark");
			const st_id Free = Start(World, "_mark");
			const FRowHeld Held("ir_job", First);
			Base::Write(Held.Env()["ir.job"].Browse({First}), Held.Env().Vals({{"state", "done"}})); // not saved yet
			Put(Taken, "seen_at", Now());
			Put(Taken, "state", "running");
			Put(Finished, "state", "done");
			CHECK_EQ(MustBeThere(Core::Jobs::TakeNext()).Id, Free);
			CHECK(!Core::Jobs::TakeNext().has_value());
			Held.Env().Commit();
			CHECK(!Core::Jobs::TakeNext().has_value());
			for (const st_id Id : {First, Taken, Finished})
			{
				CHECK_EQ(Seen(Id)["takes"], FJsonDoc(0));
			}
		});
		Run("jobs: several who look at once take each job once", []
		{
			const FJobWorld World;
			constexpr size_t Many = 24;
			for (size_t Count = 0; Count < Many; ++Count)
			{
				Start(World, "_mark");
			}
			std::mutex Mutex;
			std::vector<st_id> Got;
			std::vector<std::thread> Looking;
			Looking.reserve(4);
			for (int Count = 0; Count < 4; ++Count)
			{
				Looking.emplace_back([&]
				{
					while (const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext())
					{
						const std::scoped_lock<std::mutex> Lock(Mutex);
						Got.push_back(Job->Id);
					}
				});
			}
			for (std::thread& One : Looking)
			{
				One.join();
			}
			CHECK_EQ(Got.size(), Many);
			CHECK_EQ(std::set<st_id>(Got.begin(), Got.end()).size(), Many);
			for (const st_id Id : Got)
			{
				CHECK_EQ(Seen(Id)["takes"], FJsonDoc(1));
			}
		});
		Run("jobs: one deleted while it runs is undone quietly, and a kept request fails for good where no server runs it", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			*GInside = [&](const FEnv&)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Unlink(Env["ir.job"].Browse({Id}));
					Env.Commit();
				});
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Notes() == (FStrings{"note"}));
			*GInside = nullptr;
			st_id Kept = 0;
			AsSystem([&](FEnv& Env)
			{
				Kept = Base::Create(Env["ir.job"], Env.Vals({{"name", "Kept"}, {"model_name", "tjob.note"}, {"method_name", "/import"}})).Id();
				Env.Commit();
			});
			CHECK(RunDue() == std::pair(1, std::string("job 'Kept': only a server runs this")));
			CHECK(Seen(Kept)["state"] == "failed" && Seen(Kept)["failures"] == 1);
		});
		Run("jobs: those of an app that is taken away go with it, and the others stay (612)", []
		{
			const FJobWorld World;
			const auto Left = []
			{
				std::vector<std::string> Names;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& Job : Base::Search(Env["ir.job"], FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = "Of "}}))
					{
						Names.emplace_back(Job.Get("name").AsStr());
					}
				});
				return Names;
			};
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["ir.job"], Env.Vals({{"name", "Of it"}, {"model_name", "tjob.note"}, {"method_name", "/import"}, {"state", "failed"}}));
				Base::Create(Env["ir.job"], Env.Vals({{"name", "Of another"}, {"model_name", "res.partner"}, {"method_name", "/import"}, {"state", "failed"}}));
				Env.Commit();
			});
			CHECK_EQ(Left().size(), size_t{2});
			std::string Why;
			CHECK(Host::Uninstall("tjob", Why));
			CHECK_EQ(Why, std::string());
			CHECK(Left() == (std::vector<std::string>{"Of another"}));
		});
		Run("jobs: one works in the companies it was planned in, and in all of theirs when none were chosen", []
		{
			const FJobWorld World;
			MultiCompany(true);
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				Second = Base::Create(Env["res.company"], Env.Vals({{"name", "Second"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids({World.Company, Second})}}));
				Env.Commit();
			});
			std::vector<st_id> WorkedIn{0};
			*GInside = [&](const FEnv& Env)
			{ WorkedIn = Core::Owner(Env.Raw())->Access.Companies(); };
			const auto Planned = [&](const std::vector<st_id>& In)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				Core::WorkIn(Core::Owner(Handle.get()), In);
				const FEnv Env(Handle.get());
				Base::Later(Cast<FJobNote>(Env["tjob.note"]).Create({{"text", "one"}}), "_mark", "Notes");
				Env.Commit();
				RunDue();
				return WorkedIn;
			};
			CHECK(Planned({Second}) == std::vector<st_id>{Second});
			CHECK(Planned({}).empty());
		});
		Run("jobs: one that another server takes over while it saves its end is left to that one", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			Host::FEnvPtr Handle;
			std::thread Saves;
			*GInside = [&](const FEnv&) { // the other server holds the job, and has not saved yet when this one comes to its end
				Handle = Host::NewEnv();
				Core::Owner(Handle.get())->Store().LockRow("ir_job", Id);
				const FEnv Other(Handle.get());
				Base::Write(Other["ir.job"].Browse({Id}), Other.Vals({{"takes", 2}, {"seen_at", Now()}}));
				Saves = std::thread([&]
				{
					std::this_thread::sleep_for(std::chrono::seconds(2)); // long after this one has come to its end
					FEnv(Handle.get()).Commit();
				});
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			Saves.join();
			CHECK(Seen(Id)["state"] == "running" && Seen(Id)["takes"] == 2);
			CHECK(Notes() == (FStrings{"note"}));
		});
		Run("jobs: one that fails or gives up after it is no longer this server's is left as the other made it (292)", []
		{
			const FJobWorld World;
			const auto EndsAfter = [&World](const char* Method, const char* State, int64_t MoreTakes)
			{
				const st_id Id = Start(World, Method);
				const Core::Jobs::FTaken Taken = MustBeThere(Core::Jobs::TakeNext());
				Put(Id, "takes", FValue(Taken.Takes + MoreTakes)); // taken over, or saved as done with the answer lost
				Put(Id, "state", FValue(State));
				std::string Problems;
				Core::Jobs::RunTaken(Taken, Problems);
				return std::pair(Seen(Id)["state"].get<std::string>(), Seen(Id)["failures"].get<int64_t>());
			};
			CHECK(EndsAfter("_fail", "running", 1) == std::pair(std::string("running"), int64_t{0}));
			CHECK(EndsAfter("_fail", "done", 0) == std::pair(std::string("done"), int64_t{0}));
			*GInside = [](const FEnv&)
			{ Core::Jobs::Interrupt(true); };
			CHECK(EndsAfter("_mark", "running", 1) == std::pair(std::string("running"), int64_t{0}));
			Core::Jobs::Interrupt(false);
		});
		Run("jobs: one that gives up while another server takes it over waits for that server's save, and leaves the job to it", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			Host::FEnvPtr Handle;
			std::thread Saves;
			*GInside = [&](const FEnv&)
			{
				Handle = Host::NewEnv();
				Core::Owner(Handle.get())->Store().LockRow("ir_job", Id);
				const FEnv Other(Handle.get());
				Base::Write(Other["ir.job"].Browse({Id}), Other.Vals({{"takes", 2}, {"seen_at", Now()}}));
				Saves = std::thread([&]
				{
					std::this_thread::sleep_for(std::chrono::seconds(2)); // long after this one has given up
					FEnv(Handle.get()).Commit();
				});
				Core::Jobs::Interrupt(true);
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			Saves.join();
			Core::Jobs::Interrupt(false);
			CHECK(Seen(Id)["state"] == "running" && Seen(Id)["takes"] == 2);
		});
		Run("jobs: the thread that says they live goes on after a trouble, so that nobody else takes one that runs", []
		{
			static std::atomic<int> Troubles;
			static std::atomic<bool> bAged;
			Troubles = 0;
			bAged = false;
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			std::atomic<bool> bLetGo = false;
			std::atomic<bool> bInside = false;
			*GInside = [&](const FEnv&)
			{
				bInside = true;
				static_cast<void>(Becomes([&]() noexcept
				{ return bLetGo.load(); }));
			};
			Server::FJobThreads::SetBeforeEachBeat([]
			{
				if (!bAged)
				{
					++Troubles;
					throw FError("a trouble on purpose");
				}
			});
			{
				const Server::FJobThreads Threads(3600, 3, []() noexcept {}); // two may do Sal's jobs: one that counts as lost is taken at once
				CHECK(Becomes([&]() noexcept
				{ return bInside && Troubles >= 1; }));
				Put(Id, "seen_at", Now().AddSeconds(-60)); // sixty more, and it counts as lost
				bAged = true;
				CHECK(Becomes([&]
				{ return IsSeenSince(Id, Now().AddSeconds(-40)); }));
				CHECK_EQ(Seen(Id)["takes"], FJsonDoc(1));
				bLetGo = true;
				CHECK(Becomes([&]
				{ return Seen(Id)["state"] == "done"; }));
			}
			Server::FJobThreads::SetBeforeEachBeat(nullptr);
			CHECK(Seen(Id)["takes"] == 1 && Seen(Id)["failures"] == 0);
		});
		Run("jobs: a trouble in what is done each hour does not end the planning", []
		{
			const FJobWorld World;
			std::atomic<int> Rounds = 0;
			Server::FJobThreads::SetHourlyWorkAfter(0);
			{
				const Server::FJobThreads Threads(3600, 0, [&Rounds]
				{
					if (++Rounds == 1)
					{
						throw FError("a trouble on purpose");
					}
				});
				CHECK(Becomes([&]() noexcept
				{ return Rounds >= 2; }));
			}
			Server::FJobThreads::SetHourlyWorkAfter(3600);
		});
		Run("jobs: a stop asked for while the server says that its jobs live is not taken back by that", []
		{
			static std::atomic<bool> bBeating;
			bBeating = false;
			const FJobWorld World;
			std::atomic<bool> bMayStop = false;
			std::atomic<bool> bKept = true;
			Server::FJobThreads::SetHourlyWorkAfter(0);
			Server::FJobThreads::SetBeforeEachBeat([]
			{
				bBeating = true;
				static_cast<void>(Becomes([]
				{ return Core::Jobs::IsInterrupted(); }));
			});
			{
				const Server::FJobThreads Threads(3600, 0, [&] { // the stop waits for this thread first: the beat goes on beside it
					static_cast<void>(Becomes([]() noexcept
					{ return bBeating.load(); }));
					bMayStop = true;
					static_cast<void>(Becomes([]
					{ return Core::Jobs::IsInterrupted(); }));
					for (int Look = 0; Look < 300; ++Look)
					{
						bKept = bKept && Core::Jobs::IsInterrupted();
						std::this_thread::sleep_for(std::chrono::milliseconds(1));
					}
				});
				CHECK(Becomes([&]() noexcept
				{ return bMayStop.load(); }));
			}
			Server::FJobThreads::SetBeforeEachBeat(nullptr);
			Server::FJobThreads::SetHourlyWorkAfter(3600);
			CHECK(bKept);
			CHECK(!Core::Jobs::IsInterrupted());
		});
		Run("jobs: the sum an app was given last is gone from the thread when the job is over, whether it went well or not", []
		{
			const FJobWorld World;
			st_str Given{};
			for (const bool bFails : {false, true})
			{
				static_cast<void>(StartFor(World.Sal, 1, "_mark"));
				std::string Taken;
				*GInside = [&](const FEnv&)
				{
					Given = Host::Api()->sha256_hex("abc", 3);
					Taken = std::string(Given.ptr, 8);
					if (bFails)
					{
						throw FError("on purpose");
					}
				};
				std::string Problems;
				CHECK(Host::RunDueJobs(Problems) >= 1);
				CHECK_EQ(Taken, "ba7816bf");
				CHECK_EQ(std::string(&RequirePointed(Given.ptr), 8), std::string(8, '\0')); // the thread's own room for it, which stays
			}
		});
		Run("jobs: threads run them beside the requests, and one that answers nobody runs them too", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(1, 1);
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "done"; }));
			Server.Stop();
			const st_id After = Start(World, "_mark");
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			CHECK_EQ(Seen(After)["state"], FJsonDoc("waiting"));
		});
		Run("jobs: one that clashes with another's change the first time is run again at once and ends done, with no failure counted", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_change");
			const st_id Note = OnlyNote();
			*GInside = [&](const FEnv&)
			{
				if (GJobAttempts.load() == 1) // only the first run meets somebody else's change
				{
					AsSystem([&](FEnv& Other)
					{
						Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", Other.Hold("changed elsewhere")}}));
						Other.Commit();
					});
				}
			};
			const std::pair<int, std::string> Ran = RunDue();
			CHECK(Ran.second.empty());
			CHECK_EQ(GJobAttempts.load(), 2);
			const FJsonDoc Job = Seen(Id);
			CHECK(Job["state"] == "done" && Job["failures"] == 0);
			CHECK(Notes() == (FStrings{"changed elsewhere changed"}));
		});
		Run("jobs: one that clashes every time is run three times in all, as a request is, then counts one failure and waits like any other", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_change");
			const st_id Note = OnlyNote();
			int Writes = 0;
			*GInside = [&](const FEnv&)
			{
				AsSystem([&](FEnv& Other)
				{
					++Writes;
					Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", Other.Hold("other " + std::to_string(Writes))}}));
					Other.Commit();
				});
			};
			RunDue();
			CHECK_EQ(GJobAttempts.load(), 3); // the limit of a request too: "clashes: a request that clashed ..." (AnswerTests.cpp)
			const FJsonDoc Job = Seen(Id);
			CHECK(Job["state"] == "waiting" && Job["failures"] == 1);
			CHECK_EQ(Job["problem"], FJsonDoc("Somebody else changed the same records at the same time: try again"));
			CHECK(Notes() == (FStrings{"other 3"})); // nothing of the three is left
			CHECK_EQ(RunDue().first, 0);
			CHECK_EQ(GJobAttempts.load(), 3);
		});
		Run("jobs: one that fails for another reason is not run again at once", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_refuse");
			const std::pair<int, std::string> Ran = RunDue();
			CHECK_EQ(GJobAttempts.load(), 1);
			CHECK(Ran == std::pair(1, std::string("job 'Notes': no luck today")));
			const FJsonDoc Job = Seen(Id);
			CHECK(Job["state"] == "waiting" && Job["failures"] == 1);
			CHECK_EQ(RunDue().first, 0);
		});
		Run("jobs: one that clashed is not run again when somebody wants it stopped or the server has to end", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_change");
			const st_id Note = OnlyNote();
			*GInside = [&](const FEnv&)
			{
				AsSystem([&](FEnv& Other)
				{
					Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", "other"}}));
					Other.Commit();
				});
				Core::Jobs::Interrupt(true);
			};
			std::string Problems;
			Core::Jobs::RunTaken(MustBeThere(Core::Jobs::TakeNext()), Problems);
			Core::Jobs::Interrupt(false);
			CHECK(GJobAttempts.load() == 1 && Problems.empty());
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0); // it gave way, and failed at nothing
			*GInside = nullptr;
			RunDue();
			CHECK(Seen(Id)["state"] == "done" && Notes() == (FStrings{"other changed"}));
		});
	}

	void SeeingTests()
	{
		Run("jobs: everybody sees and stops their own, who holds Settings all of them", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			const auto Count = [](const Server::FHeaders& Who)
			{ return On(Who, "ir.job", "search", {{"domain", FJsonDoc::array()}}).Body.at("ids").size(); };
			CHECK_EQ(Count(World.AsSal), size_t{1});
			CHECK_EQ(Count(World.AsEva), size_t{0});
			CHECK_EQ(On(World.AsNia, "ir.job", "search", {{"domain", FJsonDoc::array()}}).Status, 404); // without any role there is no such model
			CHECK_EQ(Count(World.AsAdmin), size_t{1});
			for (const char* Method : {"stop", "try_again", "put_aside"})
			{
				const FRemote Other = Call(World.AsEva, Id, Method);
				const FRemote None = Call(World.AsEva, Id + 100, Method);
				CHECK(Other.Status >= 400 && Other.Status == None.Status);
				CHECK_EQ(Call(World.AsAdmin, Id, Method).Body.at("result"), FJsonDoc(true)); // as Odoo's buttons answer
			}
			CHECK_EQ(On(World.AsSal, "ir.job", "write", {{"ids", {Id}}, {"values", {{"name", "x"}}}}).Status, 403);
			CHECK_EQ(On(World.AsSal, "ir.job", "create", {{"values", {{"name", "x"}}}}).Status, 403);
		});
		Run("jobs: good and stopped ones go after a week, failed ones after ninety days", []
		{
			const FJobWorld World;
			const auto Left = [&](const char* State, int Days)
			{
				const st_id Id = Start(World, "_mark");
				Put(Id, "state", State);
				Put(Id, "date_done", Now().AddSeconds(-86400.0 * Days));
				AsSystem([](FEnv& Env)
				{
					Cast<FIrJob>(Env["ir.job"]).ClearOld();
					Env.Commit();
				});
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.job"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}}); });
				return Count == 1;
			};
			CHECK(Left("done", 6) && !Left("done", 8) && Left("stopped", 6) && !Left("stopped", 8));
			CHECK(Left("failed", 89) && !Left("failed", 91) && Left("running", 91));
		});
	}

	void ScheduledTests()
	{
		Run("jobs: a scheduled action whose last job is not over is not planned again, and only its last good one is kept", []
		{
			const FJobWorld World;
			st_id Action = 0;
			const auto Due = [&]
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"nextcall", Now().AddSeconds(-30)}}));
					Env.Commit();
				});
			};
			const auto Jobs = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.job"], FDomain()); });
				return Count;
			};
			AsSystem([&](FEnv& Env)
			{
				Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_cron_mark"}, {"interval_type", "minutes"}, {"interval_number", 5}})).Id();
				Env.Commit();
			});
			Due();
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			Due();
			Core::Jobs::PlanDueActions(Problems);
			CHECK_EQ(Jobs(), int64_t{1});
			const Core::Jobs::FTaken Job = MustBeThere(Core::Jobs::TakeNext());
			Due();
			Core::Jobs::PlanDueActions(Problems);
			CHECK_EQ(Jobs(), int64_t{1});
			Core::Jobs::RunTaken(Job, Problems);
			Due();
			CHECK(RunDue().first == 1 && Jobs() == 1 && Problems.empty());
			CHECK_EQ(NoticesOf("schedule"), (FStrings{"2: The scheduled action \"Notes\" was due, but its run before had not ended: this turn was left out."}));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = Env["ir.cron"].Browse({Action});
				const int64_t Wait = (Row.Get("nextcall").AsDatetime().Micros - Now().Micros) / 1000000;
				CHECK(Wait > 260 && Wait <= 270); // thirty seconds late, and back in its own rhythm
				CHECK_EQ(Notes().size(), size_t{2});
			});
		});
	}

	// When a scheduled action that was due at `Due` is due next, once it was planned, in this rhythm.
	FDatetimeValue NextAfter(FDatetimeValue Due, const char* Unit, int64_t Every)
	{
		st_id Action = 0;
		AsSystem([&](FEnv& Env)
		{
			Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_cron_mark"}, {"interval_type", Unit}, {"interval_number", Every}, {"nextcall", Due}})).Id();
			Env.Commit();
		});
		std::string Problems;
		Core::Jobs::PlanDueActions(Problems);
		FDatetimeValue Next;
		AsSystem([&](FEnv& Env)
		{ Next = Env["ir.cron"].Browse({Action}).Get("nextcall").AsDatetime(); });
		return Next;
	}

	void RhythmTests()
	{
		Run("jobs: in a silent copy no scheduled action is started, and all are again once it is none", []
		{
			const FJobWorld World;
			const FDatetimeValue Due = Now().AddSeconds(-10);
			const auto MakeSilent = [](bool bSilent)
			{ AsSystem([&](FEnv& Env)
			  { Env.SetSetting("database_silent", bSilent); Env.Commit(); }); };
			MakeSilent(true);
			CHECK_EQ(NextAfter(Due, "hours", 1).Micros / 1000000, Due.Micros / 1000000);
			MakeSilent(false);
			CHECK(NextAfter(Due, "hours", 1).Micros > Due.Micros + 3'000'000'000);
		});
		Run("jobs: a scheduled action keeps its rhythm in minutes, hours, days, weeks and months", []
		{
			const FJobWorld World;
			const FDatetimeValue Due = Now().AddSeconds(-10);
			for (const auto& [Unit, Every, Seconds] : {std::tuple("minutes", 2, 120), std::tuple("hours", 1, 3600), std::tuple("days", 1, 86400), std::tuple("weeks", 1, 604800)})
			{
				CHECK_EQ((NextAfter(Due, Unit, Every).Micros - Due.Micros) / 1000000, int64_t(Seconds));
			}
			// Monthly from 31 January 2025, a year without a 29 February: the 28th of February, and the 28th of every month since.
			const FDateValue Today{Now().Micros / Detail::MicrosPerDay};
			const auto At = [](int Year, int Month, int Day)
			{ return (FDateValue::Of(Year, Month, Day).Days * Detail::MicrosPerDay) + int64_t{3600000000}; }; // an hour past midnight
			const int64_t ThisMonth = At(Today.Year(), Today.Month(), 28);
			const int64_t NextMonth = At(Today.Year() + (Today.Month() == 12), (Today.Month() % 12) + 1, 28);
			CHECK_EQ(NextAfter(FDatetimeValue{At(2025, 1, 31)}, "months", 1).Micros, ThisMonth > Now().Micros ? ThisMonth : NextMonth);
		});

		Run("jobs: a scheduled action repeats at least once in ten years, in every unit, so its next time can be worked out", []
		{
			const FJobWorld World;
			const FDatetimeValue Due = Now().AddSeconds(-10);
			for (const auto& [Unit, Most, Seconds] : {std::tuple("minutes", int64_t{5256000}, int64_t{60}), std::tuple("hours", int64_t{87600}, int64_t{3600}), std::tuple("days", int64_t{3650}, int64_t{86400}), std::tuple("weeks", int64_t{522}, int64_t{604800})})
			{
				CHECK_EQ((NextAfter(Due, Unit, Most).Micros - Due.Micros) / 1000000, Most * Seconds);
				AsSystem([&](FEnv& Env)
				{
					CHECK_ERROR("repeats at least once in ten years", Env.Atomic([&]
					{ Base::Create(Env["ir.cron"], Env.Vals({{"name", "Too rare"}, {"model", "tjob.note"}, {"method", "_cron_mark"}, {"interval_type", Unit}, {"interval_number", Most + 1}})); }));
				});
			}
			CHECK(NextAfter(Due, "months", 120).Micros > Now().Micros);
			AsSystem([&](FEnv& Env)
			{
				for (const int64_t Every : {int64_t{121}, int64_t{12} * 0x1'0000'0000, int64_t{0x8'0000'0000'0000}})
				{
					CHECK_ERROR("repeats at least once in ten years", Env.Atomic([&]
					{ Base::Create(Env["ir.cron"], Env.Vals({{"name", "Too rare"}, {"model", "tjob.note"}, {"method", "_cron_mark"}, {"interval_type", "months"}, {"interval_number", Every}})); }));
				}
				const FRecordset Kept = Base::Search(Env["ir.cron"], FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "days"}});
				CHECK_ERROR("repeats at least once in ten years", Env.Atomic([&]
				{ Base::Write(Kept, Env.Vals({{"interval_number", int64_t{0x8'0000'0000'0000}}})); }));
			});
		});
	}

	// A scheduled action that calls the notes' _cron_mark, next due in an hour.
	st_id MakeAction(bool bListens = false)
	{
		st_id Action = 0;
		AsSystem([&](FEnv& Env)
		{
			Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_cron_mark"}, {"interval_type", "hours"}, {"nextcall", Now().AddSeconds(3600)}, {"listens", bListens}})).Id();
			Env.Commit();
		});
		return Action;
	}

	void AskedTests()
	{
		Run("jobs: a scheduled action runs when it was asked to, once for all who asked, and again for who asked while it ran", []
		{
			const FJobWorld World;
			const st_id One = MakeAction();
			const st_id Two = MakeAction();
			const st_id Never = MakeAction();
			const auto Ask = [](st_id Action, int Seconds)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::RunAt(Env["ir.cron"].Browse({Action}), Now().AddSeconds(Seconds));
					Env.Commit();
				});
			};
			CHECK(!Core::Jobs::HasDueTrigger() && RunDue().first == 0);
			for (const st_id Action : {One, One, Two})
			{
				Ask(Action, -1);
			}
			Ask(Never, 600);
			CHECK(Core::Jobs::HasDueTrigger());
			CHECK_EQ(RunDue().first, 2);
			CHECK(!Core::Jobs::HasDueTrigger() && RunDue().first == 0);
			Ask(One, -1);
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			const Core::Jobs::FTaken Running = MustBeThere(Core::Jobs::TakeNext());
			Ask(One, -1);
			Core::Jobs::PlanDueActions(Problems); // it runs: this one is for after it
			CHECK(Core::Jobs::HasDueTrigger() && !Core::Jobs::TakeNext().has_value());
			CHECK(NoticesOf("schedule").empty()); // asked for while it runs: it runs once more after, no turn is missed
			Core::Jobs::RunTaken(Running, Problems);
			CHECK(RunDue().first == 1 && Problems.empty());
			Ask(One, -1);
			Core::Jobs::PlanDueActions(Problems);
			Ask(One, -1);
			Core::Jobs::PlanDueActions(Problems); // the job that waits is for both
			CHECK(!Core::Jobs::HasDueTrigger() && RunDue().first == 1 && RunDue().first == 0);
			AsSystem([&](FEnv& Env)
			{
				const int64_t Wait = (Env["ir.cron"].Browse({One}).Get("nextcall").AsDatetime().Micros - Now().Micros) / 1000000;
				CHECK(Wait > 3500 && Wait <= 3600); // its own rhythm goes on as it was
				CHECK_ERROR("expected one record", Base::RunAt(Env["ir.cron"].Browse({One, Two}), Now()));
			});
		});

		Run("jobs: of what broke only the log tells more, and a refusal names no folder and no password (463)", []
		{
			const FJobWorld World;
			const std::string Broke = "It could not be carried out. The server's log says why.";
			const std::string Refused = "the printer said: [path] is full, token: [hidden]";
			for (const auto& [Method, Shown, Logged] : std::vector<std::tuple<const char*, std::string, std::string>>{
					 {"_break", Broke, R"(job 'Notes': cannot open C:\Strata\secret folder\notes.txt with password=[hidden])"},
					 {"_pass_on", Refused, "job 'Notes': the printer said: /srv/print/queue is full, token: [hidden]"}})
			{
				const st_id Id = Start(World, Method);
				Put(Id, "most_tries", FValue(1));
				CHECK_EQ(RunDue().second, Logged);
				CHECK_EQ(Seen(Id)["problem"], FJsonDoc(Shown));
			}
			CHECK_EQ(NoticesOf("job"), (FStrings{"1: The background job \"Notes\" failed: " + Broke, "1: The background job \"Notes\" failed: " + Refused}));
		});
		Run("jobs: a scheduled action keeps how often in a row it failed, and its last problem after a good run", []
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			const auto Failed = [&] { // how often in a row, and the last problem
				std::pair<int64_t, std::string> Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Row = Env["ir.cron"].Browse({Action});
					Out = {Row.Get("failure_count").AsInt(), Row.Get("last_error").IsNull() ? "" : std::string(Row.Get("last_error").AsStr())};
				});
				return Out;
			};
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"method", "_cron_fail"}, {"nextcall", Now().AddSeconds(-10)}}));
				Env.Commit();
			});
			CHECK_EQ(RunDue().first, 1);
			CHECK(Failed() == std::pair(int64_t{1}, std::string("no luck today")));
			st_id Job = 0;
			AsSystem([&](FEnv& Env)
			{ Job = Base::Search(Env["ir.job"], FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Action)}}).Id(); });
			Put(Job, "method_name", "_cron_mark");
			MakeDue(Job);
			CHECK_EQ(RunDue().first, 1);
			CHECK(Failed() == std::pair(int64_t{0}, std::string("no luck today")));
		});
		Run("jobs: an action that another server is planning is planned once", []
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"nextcall", Now().AddSeconds(-10)}}));
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnv();
			Core::Owner(Handle.get())->Store().LockRow("ir_cron", Action);
			const FEnv Other(Handle.get());
			std::thread Saves([&] { // long after this server has come to the action, however busy the computer is, the other has planned it
				std::this_thread::sleep_for(std::chrono::seconds(2));
				Base::Write(Other["ir.cron"].Browse({Action}), Other.Vals({{"nextcall", Now().AddSeconds(3600)}}));
				Other.Commit();
			});
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			Saves.join();
			int64_t Jobs = 0;
			AsSystem([&](FEnv& Env)
			{ Jobs = Base::SearchCount(Env["ir.job"], FDomain()); });
			CHECK(Jobs == 0 && Problems.empty());
		});
		Run("jobs: an action that only listens has a thread of its own and holds up no other work", []
		{
			const FJobWorld World;
			const st_id Listening = MakeAction(true);
			AsSystem([&](FEnv& Env)
			{
				Base::RunAt(Env["ir.cron"].Browse({Listening}), Now());
				Env.Commit();
			});
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			CHECK(!Core::Jobs::TakeNext(false).has_value());
			const st_id Other = Start(World, "_mark");
			CHECK_EQ(MustBeThere(Core::Jobs::TakeNext(false)).Id, Other);
			CHECK_EQ(MustBeThere(Core::Jobs::TakeNext(true)).Cron, Listening);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.cron"].Browse({Listening}), Env.Vals({{"nextcall", Now().AddSeconds(-30)}}));
				Env.Commit();
			});
			Core::Jobs::PlanDueActions(Problems);
			CHECK(NoticesOf("schedule").empty()); // it listens on beyond its turn on purpose
			const st_id Third = Start(World, "_mark");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["ir.job"], FDomain{{.Field = "listens", .OperatorCode = ST_EQ, .Value = true}}), Env.Vals({{"state", "waiting"}}));
				Env.Commit();
			});
			Server::FServer Server;
			Server.StartJobs(1, 1);
			const auto BothDone = [&]
			{
				bool bHeard = false;
				AsSystem([&](FEnv& Env)
				{ bHeard = Base::Search(Env["ir.job"], FDomain{{.Field = "listens", .OperatorCode = ST_EQ, .Value = true}}).Get("state").AsStr() == "done"; });
				return bHeard && Seen(Third)["state"] == "done";
			};
			CHECK(Becomes(BothDone));
		});
	}

	// How many jobs there are, of one state or all.
	int64_t JobsIn(const char* State = nullptr)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.job"], State ? FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = State}} : FDomain()); });
		return Count;
	}
	// The scheduled action's time has come, half a minute ago.
	void ActionDue(st_id Action)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"nextcall", Now().AddSeconds(-30)}}));
			Env.Commit();
		});
	}
	// Somebody asks for the scheduled action to run now.
	void AskFor(st_id Action)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::RunAt(Env["ir.cron"].Browse({Action}), Now().AddSeconds(-1));
			Env.Commit();
		});
	}
	// Steps of a job that goes on for ten minutes, unless it is told to give up: longer than any wait for it on a busy computer,
	// so a test that sees it end early sees that it was told (315).
	void TakeLong(const FEnv& Env)
	{
		for (int Steps = 0; Steps < 6000; ++Steps)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			Base::NoteProgress(Env, 1, 2);
		}
	}

	void ImportTests()
	{
		const auto Import = [](const Server::FHeaders& Who, const FJsonDoc& Rows, const char* Mode = "good")
		{ return On(Who, "tjob.note", "import", {{"fields", FJsonDoc::array({"text", nullptr})}, {"rows", Rows}, {"mode", Mode}, {"heads", FJsonDoc::array({"Text", "Why"})}, {"later", "Import into Notes"}}); };
		Run("jobs: an import runs as one, says how far it is, and keeps the lines that were not saved", [=]
		{
			const FJobWorld World;
			FJsonDoc Rows = FJsonDoc::array();
			for (int Row = 0; Row < 1200; ++Row)
			{
				Rows.push_back(FJsonDoc::array({Row == 700 ? "bad" : "note " + std::to_string(Row), "because " + std::to_string(Row)}));
			}
			const FRemote Kept = Import(World.AsSal, Rows);
			const st_id Id = Kept.Body["job"];
			CHECK_EQ(Notes().size(), size_t{0});
			CHECK(Seen(Id)["name"] == "Import into Notes");
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Seen(Id)["state"] == "done" && Seen(Id)["done_count"] == 1200 && Seen(Id)["total_count"] == 1200);
			const FJsonDoc Result = On(World.AsSal, "ir.job", "read", {{"ids", {Id}}, {"fields", {"result"}}}).Body.at("records").at(0).at("result");
			CHECK_EQ(Result["created"], FJsonDoc(1199));
			CHECK_EQ(Result["failed"], FJsonDoc::array({700}));
			CHECK_EQ(Result["lines"], (FJsonDoc{{"heads", FJsonDoc::array({"Text", "Why"})}, {"rows", FJsonDoc::array({FJsonDoc::array({"bad", "because 700"})})}}));
			CHECK_EQ(Notes().size(), size_t{1199});
			const st_id Tried = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"one more", ""})}), "test").Body.at("job");
			RunDue();
			CHECK(Seen(Tried)["state"] == "done" && Notes().size() == 1199);
			CHECK(On(World.AsSal, "ir.job", "read", {{"ids", {Tried}}, {"fields", {"result"}}}).Body.at("records").at(0).at("result").contains("lines") == false);
		});
		Run("jobs: an import that clashes with somebody else's change is done again, and no line is said to have failed for it", []
		{
			const FJobWorld World;
			st_id Spoilt = 0;
			st_id Note = 0;
			AsSystem([&](FEnv& Env)
			{
				Spoilt = Base::Create(Env["tjob.note"], Env.Vals({{"text", "spoilt"}})).Id();
				Note = Base::Create(Env["tjob.note"], Env.Vals({{"text", "note"}})).Id();
				Env.Commit();
			});
			// The first line is refused, so each is saved by itself, and somebody changes the second one's note the first `Most` times.
			const auto ImportClashing = [&](int Most, int& Tries)
			{
				const FJsonDoc Rows = FJsonDoc::array({FJsonDoc::array({std::to_string(Spoilt), "bad"}), FJsonDoc::array({std::to_string(Note), "imported"})});
				const st_id Job = On(World.AsSal, "tjob.note", "import", {{"fields", FJsonDoc::array({".id", "text"})}, {"rows", Rows}, {"mode", "good"}, {"later", "Import into Notes"}}).Body.at("job");
				*GBeforeWrite = [&](st_id Written)
				{
					if (Written == Note && ++Tries <= Most)
					{
						AsSystem([&](FEnv& Other)
						{
							Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", Other.Hold("other " + std::to_string(Tries))}}));
							Other.Commit();
						});
					}
				};
				RunDue();
				*GBeforeWrite = nullptr;
				return Job;
			};
			int Tries = 0;
			const st_id Once = ImportClashing(1, Tries);
			CHECK_EQ(Tries, 2);
			CHECK(Seen(Once)["state"] == "done" && Seen(Once)["failures"] == 0);
			const FJsonDoc Result = On(World.AsSal, "ir.job", "read", {{"ids", {Once}}, {"fields", {"result"}}}).Body.at("records").at(0).at("result");
			CHECK_EQ(Result["updated"], FJsonDoc(1));
			CHECK_EQ(Result["failed"], FJsonDoc::array({0})); // the bad one alone
			CHECK(Sorted(Notes()) == (FStrings{"imported", "spoilt"}));
			// Every time: it is the job that has failed, not the line, and it is run again later.
			Tries = 0;
			const st_id Always = ImportClashing(100, Tries);
			CHECK_EQ(Tries, 3);
			CHECK(Seen(Always)["state"] == "waiting" && Seen(Always)["failures"] == 1);
			CHECK_EQ(Seen(Always)["problem"], FJsonDoc("Somebody else changed the same records at the same time: try again"));
		});
		Run("jobs: an import whose lines clash all together is done again from its reading on, and saves none of them by itself (446)", []
		{
			const FJobWorld World;
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				for (const char* Text : {"one", "two"})
				{
					Ids.push_back(Base::Create(Env["tjob.note"], Env.Vals({{"text", Text}})).Id());
				}
				Env.Commit();
			});
			FJsonDoc Rows = FJsonDoc::array();
			for (const st_id Id : Ids)
			{
				Rows.push_back(FJsonDoc::array({std::to_string(Id), "imported"}));
			}
			// No line is at fault, and somebody changes the second one's note under it, the first `Most` times.
			std::vector<st_id> Written;
			const auto ImportClashing = [&](size_t Most)
			{
				const st_id Job = On(World.AsSal, "tjob.note", "import", {{"fields", FJsonDoc::array({".id", "text"})}, {"rows", Rows}, {"mode", "good"}, {"later", "Import into Notes"}}).Body.at("job");
				Written.clear();
				*GBeforeWrite = [&, Most](st_id Id)
				{
					Written.push_back(Id);
					if (Id == Ids.at(1) && Written.size() <= 2 * Most)
					{
						AsSystem([&](FEnv& Other)
						{
							Base::Write(Other["tjob.note"].Browse({Id}), Other.Vals({{"text", Other.Hold("other " + std::to_string(Written.size()))}}));
							Other.Commit();
						});
					}
				};
				RunDue();
				*GBeforeWrite = nullptr;
				return Job;
			};
			// Every time: both lines are written once at each of the three tries. Saved by themselves after the clash, they were written twice.
			const st_id Always = ImportClashing(100);
			CHECK(Written == std::vector<st_id>({Ids.at(0), Ids.at(1), Ids.at(0), Ids.at(1), Ids.at(0), Ids.at(1)}));
			CHECK(Seen(Always)["state"] == "waiting" && Seen(Always)["failures"] == 1);
			CHECK(Sorted(Notes()) == (FStrings{"one", "other 6"}));
			const st_id Job = ImportClashing(1);
			CHECK(Written == std::vector<st_id>({Ids.at(0), Ids.at(1), Ids.at(0), Ids.at(1)}));
			CHECK(Seen(Job)["state"] == "done" && Seen(Job)["takes"] == 1);
			CHECK(Notes() == (FStrings{"imported", "imported"}));
		});
		Run("jobs: a request's statement is stopped past limit_time_real; a background job's goes on as long as it needs", [=]
		{
			if (!OnPostgres())
			{
				Skip("memory has no statement to stop");
				return;
			}
			const FJobWorld World;
			RunByHand(Program().Opened, "CREATE FUNCTION t_slow() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.5); RETURN NULL; END $$; "
			                            "CREATE TRIGGER t_slow BEFORE INSERT ON tjob_note FOR EACH STATEMENT EXECUTE FUNCTION t_slow()");
			const auto Make = [&]
			{ return On(World.AsSal, "tjob.note", "create", {{"values", {{"text", "slow"}}}}); };
			const std::shared_ptr<void> Restored(nullptr, [](void*) noexcept
			{ Server::GRequestSeconds = 120; });
			Server::GRequestSeconds = 1;
			const FRemote Stopped = Make();
			CHECK(Stopped.Status != 200 && Has(Stopped.Error(), "This took too long and was stopped"));
			CHECK_EQ(Notes().size(), size_t{0});
			Server::GRequestSeconds = 120; // asking for it is no slow statement: on a busy computer it may take its time
			const st_id Job = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"slow too", ""})})).Body.at("job");
			Server::GRequestSeconds = 1;
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Seen(Job)["state"] == "done" && Notes().size() == 1);
			Server::GRequestSeconds = 0;
			CHECK_EQ(Make().Status, 200);
			Server::GRequestSeconds = 120;
			CHECK_EQ(Make().Status, 200);
			CHECK_EQ(Notes().size(), size_t{3});
		});
		Run("jobs: an import that runs later is checked as the person who asked for it, then", [=]
		{
			const FJobWorld World;
			const FRemote Hers = Import(World.AsEva, FJsonDoc::array({FJsonDoc::array({"not hers to make", ""})}));
			const st_id Id = Hers.Body["job"];
			RunDue();
			CHECK(Seen(Id)["state"] != "done" && Notes().empty());
			const FRemote Unnamed = On(World.AsSal, "tjob.note", "import", {{"fields", FJsonDoc::array({"text"})}, {"rows", FJsonDoc::array()}, {"later", 5}});
			CHECK(Unnamed.Status == 400 && Has(Unnamed.Error(), "\"later\" is what the job is called, like"));
			// What was asked wrongly does not get better by trying.
			const FRemote Asked = On(World.AsSal, "tjob.note", "import", {{"fields", 5}, {"rows", FJsonDoc::array()}, {"later", "Wrong"}});
			const st_id Wrong = Asked.Body["job"];
			RunDue();
			CHECK(Seen(Wrong)["state"] == "failed" && Seen(Wrong)["failures"] == 1);
			// The role taken away between asking and running: the job is refused when it runs, and saves nothing.
			const st_id Taken = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"no longer hers", ""})})).Body.at("job");
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_allow_import").Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			RunDue();
			CHECK(Seen(Taken)["state"] != "done" && Notes().empty());
		});
		Run("jobs: an import that runs later and would take from its maker the right to change access saves nothing, and says why (732)", []
		{
			const FJobWorld World;
			st_id Roles = 0;
			st_id Admins = 0;
			AsSystem([&](FEnv& Env)
			{
				Roles = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}}).Id();
				Admins = Base::Create(Env["res.groups"], Env.Vals({{"name", "Held by the administrator"}, {"user_ids", FValue::Ids({Administrator()})}})).Id();
				Env.Commit();
			});
			const auto ImportAccess = [&](const char* Name, const char* Mode)
			{
				return On(World.AsAdmin, "ir.model.access", "import", {{"fields", {"name", "model_id/.id", "group_id/.id", "mode", "perm_write"}}, {"rows", FJsonDoc::array({FJsonDoc::array({Name, std::to_string(Roles), std::to_string(Admins), Mode, "1"})})}, {"mode", "good"}, {"later", "Import into Access"}}).Body.at("job").get<st_id>();
			};
			const auto Rows = [](const char* Name)
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.model.access"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); });
				return Count;
			};
			const st_id Losing = ImportAccess("losing", "Forbid");
			const st_id Keeping = ImportAccess("keeping", "Allow");
			RunDue();
			CHECK(Seen(Losing)["state"] == "failed" && Has(Seen(Losing)["problem"].get<std::string>(), "no longer change roles and access yourself"));
			CHECK_EQ(Rows("losing"), 0);
			CHECK(Seen(Keeping)["state"] == "done" && Rows("keeping") == 1); // a change of access that takes nothing goes through
		});
		Run("jobs: an import that runs later works in the companies its login had chosen", [=]
		{
			const FJobWorld World;
			MultiCompany(true);
			st_id South = 0;
			AsSystem([&](FEnv& Env)
			{
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids({World.Company, South})}}));
				Env.Commit();
			});
			CHECK_EQ(AskAs(World.AsSal, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({South})}}).Status, 200);
			CHECK_EQ(Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"in the south", ""})})).Status, 200);
			RunDue();
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{ Made = Base::Search(Env["tjob.note"], FDomain{{.Field = "text", .OperatorCode = ST_EQ, .Value = "in the south"}}).Related("company_id").Id(); });
			CHECK_EQ(Made, South);
		});
		Run("jobs: an agent's work is never left to run on after it, neither a request nor what an app's method leaves for later (564)", []
		{
			const FJobWorld World;
			Core::Auth::FWho Who;
			Who.Uid = World.Sal;
			Who.Agent = std::make_shared<Core::FAgentLimits>();
			Server::FRequest ClientRequest(Who);
			Core::FModelClass* const NoteModel = ClientRequest.Env()->ModelRegistry->Get(Core::FindPermanentName("tjob.note"));
			CHECK_ACCESS("an agent does its work at once", Server::KeepForLater(ClientRequest, NoteModel, "/import", "Import into Notes", FJsonDoc::object()));
			const FEnv Env(ClientRequest.Env()->Raw());
			CHECK_ACCESS("an agent does its work at once", Base::Later(Env["tjob.note"], "_mark", "Notes"));
			CHECK_ACCESS("an agent does its work at once", Base::Later(Env["tjob.note"].Sudo(), "_mark", "Notes")); // the app's own sudo neither
			CHECK_EQ(JobsIn(), int64_t{0});
		});
	}

	void ThreadTests()
	{
		using FClock = std::chrono::steady_clock;
		Run("jobs: the threads plan what is due every so often, and at once what somebody asked for", []
		{
			const FJobWorld World;
			const st_id Due = MakeAction();
			const st_id Asked = MakeAction();
			ActionDue(Due);
			{
				Server::FServer Server;
				Server.StartJobs(1, 3600);
				std::this_thread::sleep_for(std::chrono::milliseconds(1500));
				CHECK_EQ(JobsIn(), int64_t{0}); // due, but what is due is planned once an hour
			}
			Server::FJobThreads::SetLookAgainAfter(3600); // by itself a worker would look again in an hour: only being told is sooner
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			AskFor(Asked);
			CHECK(Becomes([]
			{ return !Notes().empty(); }));
			Server.Stop();
		});
		Run("jobs: what is due is planned again only once its time has passed again", []
		{
			const FJobWorld World;
			const st_id First = MakeAction();
			const st_id Second = MakeAction();
			ActionDue(First);
			constexpr int64_t Every = 5; // seconds from one planning to the next
			const int64_t Started = Now().Micros;
			Server::FServer Server;
			Server.StartJobs(1, Every);
			CHECK(Becomes([]
			{ return JobsIn() >= 1; }));
			ActionDue(Second);
			CHECK(Becomes([]
			{ return JobsIn() >= 2; }));
			Server.Stop();
			std::vector<int64_t> Made; // when each was planned, by the planner's clock
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Jobs = Base::Search(Env["ir.job"], FDomain().OrderBy("id"));
				for (uint32_t At = 0; At < Jobs.Num(); ++At)
				{
					Made.push_back(Jobs[At].Get("create_date").AsDatetime().Micros);
				}
			});
			// The planner plans the first when it has worked for that long, and the second as long after that, not at its next look.
			// Counted from its start, not from when the first was made: on a busy computer the planner's first round, the first of
			// the process, may be slower than its second by more than any allowance (404).
			CHECK(Made.size() == 2 && Made.at(1) - Started >= 2 * Every * 1'000'000);
		});
		Run("jobs: a change of the apps does not wait for a long one, which starts over after it", []
		{
			const FJobWorld World;
			std::atomic<int> Runs{0};
			*GInside = [&](const FEnv& Env)
			{
				if (++Runs == 1)
				{
					TakeLong(Env);
				}
			};
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(1, 1);
			CHECK(Becomes([&]() noexcept
			{ return Runs.load() == 1; }));
			Server::SetGatePatience(300'000); // far less than the job's ten minutes, and more than a busy computer takes
			bool bAlone = true;
			try
			{
				const Server::FAlone Change(Server::Gate());
			}
			catch (const Server::FProblem&)
			{ // the job kept it waiting
				bAlone = false;
			}
			Server::SetGatePatience(Server::GatePatience);
			CHECK(bAlone);
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "done"; }));
			CHECK(Runs.load() == 2 && Seen(Id)["failures"] == 0);
			Server.Stop();
		});
		Run("jobs: one that meets classes another server made starts over with nothing counted, and ends badly when something of it was saved", []
		{
			const FJobWorld World;
			int Runs = 0;
			bool bSaves = false;
			*GInside = [&](const FEnv& Env)
			{
				if (++Runs > 1)
				{
					return;
				}
				if (bSaves)
				{
					Env.Commit();
				}
				ChangeClassesElsewhere();
				AsSystem([](FEnv& Beside)
				{ static_cast<void>(Base::Search(Beside["tjob.note"], FDomain().Limit(1))); });
			};
			const st_id Id = Start(World, "_mark");
			CHECK_EQ(RunDue().second, "");
			RunDue();
			CHECK_EQ(Runs, 2);
			CHECK(Seen(Id)["state"] == "done" && Seen(Id)["failures"] == 0);
			CHECK_EQ(Notes().size(), size_t{2}); // its note and the one it makes: nothing of the first run

			Runs = 0;
			bSaves = true;
			const st_id Half = Start(World, "_mark");
			RunDue();
			Server::TakeUpClasses();
			CHECK(Seen(Half)["state"] == "failed" && Has(Seen(Half)["problem"].get<std::string>(), "saved in part"));
			MakeDue(Half);
			RunDue();
			CHECK_EQ(Runs, 1);
		});
		Run("jobs: a server whose apps are not the database's does none, and one it is at starts over once they are (531)", []
		{
			const FJobWorld World;
			int Done = 0;
			const auto Try = [&]
			{
				Server::TryJobInside([&](std::string&) noexcept
				{ ++Done; });
			};
			Core::NoteLeftBehind(true);
			Try();
			CHECK_EQ(Done, 0);
			Core::NoteLeftBehind(false);
			Try();
			CHECK_EQ(Done, 1);
			std::atomic<int> Runs{0};
			*GInside = [&](const FEnv& Env)
			{
				if (++Runs == 1)
				{
					TakeLong(Env);
				}
			};
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(1, 1);
			CHECK(Becomes([&]() noexcept
			{ return Runs.load() == 1; }));
			CHECK(Becomes([&]
			{
				Core::NoteLeftBehind(true); // each time anew: the planner's own look finds nothing wrong with this database
				return Seen(Id)["state"] != "running";
			}));
			Core::NoteLeftBehind(false);
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "done"; }));
			CHECK(Runs.load() == 2 && Seen(Id)["failures"] == 0);
			Server.Stop();
		});
		Run("jobs: on the threads one says how far it is while it runs, and stops when it is asked to", []
		{
			const FJobWorld World;
			*GInside = TakeLong;
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(1, 1);
			CHECK(Becomes([&]
			{ return Seen(Id)["done_count"] == 1; })); // written down while it runs, not only when it ends
			CHECK_EQ(Call(World.AsSal, Id, "stop").Status, 200);
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "stopped"; })); // long before its ten minutes
			Server.Stop();
		});
		Run("jobs: a server stops at once, also while one runs, which starts over with the next", []
		{
			const FJobWorld World;
			Server::FJobThreads::SetLookAgainAfter(3600);
			{
				Server::FServer Idle;
				Idle.StartJobs(1, 1);
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				const FClock::time_point From = FClock::now();
				Idle.Stop();
				CHECK(FClock::now() - From < std::chrono::minutes(5)); // the workers wait no longer for a job: they would for an hour
			}
			std::atomic<int> Runs{0};
			*GInside = [&](const FEnv& Env)
			{
				if (++Runs == 1)
				{
					TakeLong(Env);
				}
			};
			const st_id Id = Start(World, "_mark");
			{
				Server::FServer Busy;
				Busy.StartJobs(1, 1);
				CHECK(Becomes([&]() noexcept
				{ return Runs.load() == 1; }));
				Busy.Stop();
			}
			CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0); // its ten minutes were not waited for: it was stopped
			CHECK_EQ(RunDue().first, 1);                                        // nothing tells it to give up any more
			CHECK(Runs.load() == 2 && Seen(Id)["state"] == "done");
		});
		Run("jobs: those waiting when the threads start run one after another, without a pause", []
		{
			const FJobWorld World;
			for (int Count = 0; Count < 3; ++Count)
			{
				Start(World, "_mark");
			}
			Server::FJobThreads::SetLookAgainAfter(3600); // a pause after each would be an hour
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			CHECK(Becomes([]
			{ return JobsIn("done") == 3; }));
			Server.Stop();
		});
		Run("jobs: a server told to run none here runs none, not even those that only listen", []
		{
			const FJobWorld World;
			AskFor(MakeAction(true));
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(0, 1);
			std::this_thread::sleep_for(std::chrono::milliseconds(1500));
			Server.Stop();
			CHECK(Seen(Id)["state"] == "waiting" && Notes() == FStrings{"note"});
		});
		Run("jobs: an import kept before this server ran is carried out by its threads", []
		{
			const FJobWorld World;
			st_id Id = 0;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FRecordset Job = Base::Later(Env["tjob.note"], "/import", "Import into Notes").Sudo();
				Base::Write(Job, Env.Vals({{"given", Env.Hold(R"({"fields": ["text"], "rows": [["kept before"]], "mode": "good"})")}}));
				Env.Commit();
				Id = Job.Id();
			}
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "done"; }));
			CHECK(Notes() == FStrings{"kept before"});
			Server.Stop();
		});
		Run("jobs: a kept request that would take more than it may to read is given up at once, and says so", []
		{
			const FJobWorld World;
			const std::shared_ptr<void> Restored(nullptr, [](void*) noexcept
			{ Host::SetMemoryLimit(0); });
			const auto Keep = [&](size_t Lines)
			{
				std::string Given = R"({"fields": ["text"], "mode": "good", "rows": [["kept"])";
				for (size_t Index = 1; Index < Lines; ++Index)
				{
					Given += ",[]";
				}
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FRecordset Job = Base::Later(Env["tjob.note"], "/import", "Import into Notes").Sudo();
				Base::Write(Job, Env.Vals({{"given", Env.Hold(Given + "]}")}}));
				Env.Commit();
				return Job.Id();
			};
			const st_id Small = Keep(1);
			const st_id Large = Keep(30000);
			Host::SetMemoryLimit(1);
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			CHECK(Becomes([&]
			{ return Seen(Small)["state"] == "done" && Seen(Large)["state"] == "failed"; }));
			Server.Stop();
			CHECK(Has(Seen(Large)["problem"].get<std::string>(), "MB of memory to read"));
			CHECK(Notes() == FStrings{"kept"});
		});
		Run("jobs: a server that answers nobody runs them until it is asked to stop", []
		{
			const FJobWorld World;
			Server::FServer Nothing;
			Nothing.Wait(); // neither answers nor runs jobs: there is nothing to wait for
			const st_id Id = Start(World, "_mark");
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			std::atomic<bool> bOver{false};
			std::thread Waiting([&]
			{
				Server.Wait();
				bOver = true;
			});
			CHECK(Becomes([&]
			{ return Seen(Id)["state"] == "done"; }));
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			CHECK(!bOver);
			Server.RequestStop();
			Waiting.join();
			CHECK(bOver);
		});
		Run("jobs: what goes wrong with the server's own work is written to its log, and nothing else is", []
		{
			std::ostringstream const Log;
			std::streambuf* const Usual = std::cerr.rdbuf(Log.rdbuf());
			Server::TryJob([](std::string&) noexcept {});
			Server::TryJob([](std::string& Problems)
			{ Problems = "a job said so"; });
			Server::TryJob(ThrowOfJob);
			std::cerr.rdbuf(Usual);
			CHECK_EQ(Log.str(), std::string("[strata error] a job said so\n[strata error] a job threw\n"));
		});
	}

	// Rows that somebody keeps in a save that stays open: nothing here waits for them for good (521).
	void KeptRowTests()
	{
		Run("jobs: one whose row somebody keeps is passed over, and taken when it is let go", []
		{
			const FJobWorld World;
			const st_id First = Start(World, "_mark");
			const st_id Second = Start(World, "_mark");
			{
				const FRowHeld Held("ir_job", First);
				CHECK_EQ(MustBeThere(Core::Jobs::TakeNext()).Id, Second);
				CHECK(!Core::Jobs::TakeNext().has_value());
			}
			CHECK_EQ(MustBeThere(Core::Jobs::TakeNext()).Id, First);
		});
		Run("jobs: while somebody keeps the row of one that runs the others are said to live, and it is too once it is let go", []
		{
			const FJobWorld World;
			const st_id Kept = Start(World, "_mark");
			const st_id Other = Start(World, "_mark");
			const FTakenHere One(MustBeThere(Core::Jobs::TakeNext()));
			const FTakenHere Two(MustBeThere(Core::Jobs::TakeNext()));
			for (const st_id Id : {Kept, Other})
			{
				Put(Id, "seen_at", Now().AddSeconds(-100));
			}
			const FDatetimeValue Before = Core::Jobs::FSystemEnv().DatabaseNow();
			{
				const FRowHeld Held("ir_job", Kept);
				Core::Jobs::Beat();
				CHECK(IsSeenSince(Other, Before) && !IsSeenSince(Kept, Before));
			}
			Core::Jobs::Beat(); // what was not saved is not taken for saved: no thirty seconds are waited for
			CHECK(IsSeenSince(Kept, Before));
		});
		Run("jobs: one that this server lost and took again is still said to live when its first run ends", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			std::optional<FTakenHere> First(std::in_place, MustBeThere(Core::Jobs::TakeNext()));
			Put(Id, "seen_at", Now().AddSeconds(-130));
			const FTakenHere Second(MustBeThere(Core::Jobs::TakeNext()));
			First.reset();
			Put(Id, "seen_at", Now().AddSeconds(-100));
			const FDatetimeValue Before = Core::Jobs::FSystemEnv().DatabaseNow();
			Core::Jobs::Beat();
			CHECK(IsSeenSince(Id, Before));
		});
		Run("jobs: the end of one is saved when whoever keeps its row lets go of it", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			std::unique_ptr<FRowHeld> Held;
			std::thread LetsGo;
			*GInside = [&](const FEnv&)
			{
				Held = std::make_unique<FRowHeld>("ir_job", Id);
				LetsGo = std::thread([&]
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(500));
					Held.reset();
				});
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			LetsGo.join();
			CHECK(Seen(Id)["state"] == "done" && Seen(Id)["takes"] == 1 && Seen(Id)["failures"] == 0);
		});
		Run("jobs: one whose row somebody goes on keeping holds up no thread: it is undone, and run again once it counts as lost", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			Core::Jobs::GRowPatienceMs = 50;
			std::unique_ptr<FRowHeld> Held;
			*GInside = [&](const FEnv&)
			{ Held = std::make_unique<FRowHeld>("ir_job", Id); };
			CHECK(RunDue() == std::pair(1, std::string("job 'Notes': Somebody else is working on the same records: try again when they are done")));
			Held.reset();
			*GInside = nullptr;
			CHECK(Seen(Id)["state"] == "running" && Seen(Id)["failures"] == 0 && Notes() == (FStrings{"note"}));
			CHECK_EQ(RunDue().first, 0);
			Put(Id, "seen_at", Now().AddSeconds(-130));
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK(Seen(Id)["state"] == "done" && Seen(Id)["failures"] == 1);
		});
		Run("jobs: a wish to stop one that runs is saved at once, so an open save keeps no row of one that runs", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			const Core::Jobs::FTaken Taken = MustBeThere(Core::Jobs::TakeNext());
			const FTakenHere Here(Taken);
			Put(Id, "seen_at", Now().AddSeconds(-100));
			const FDatetimeValue Before = Core::Jobs::FSystemEnv().DatabaseNow();
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			CHECK(Cast<FIrJob>(Env["ir.job"].Browse({Id})).PutAside()); // nothing to put aside, and nothing is kept
			Core::Jobs::Beat();
			CHECK(IsSeenSince(Id, Before) && !Here.IsToStop());
			CHECK(Cast<FIrJob>(Env["ir.job"].Browse({Id})).Stop());
			CHECK_EQ(Seen(Id)["stopping"], FJsonDoc(true));
			Core::Jobs::Beat();
			CHECK(Here.IsToStop());
			Env.Rollback();
			CHECK(Seen(Id)["stopping"] == true && Seen(Id)["settled"] == false);
			// Somebody keeps its row: that is said, and not waited for without end.
			Core::Jobs::GRowPatienceMs = 0;
			const FRowHeld Held("ir_job", Id);
			CHECK_ERROR("Somebody else is working on the same records", Cast<FIrJob>(Env["ir.job"].Browse({Id})).Stop());
		});
		Run("jobs: an old one whose row somebody keeps is cleared away the next time, and the others now", []
		{
			const FJobWorld World;
			std::vector<st_id> Old;
			for (const char* State : {"done", "failed", "done", "failed"})
			{
				Old.push_back(Start(World, "_mark"));
				Put(Old.back(), "state", State);
				Put(Old.back(), "date_done", Now().AddSeconds(-86400.0 * 100));
			}
			const auto Clear = []
			{
				AsSystem([](FEnv& Env)
				{
					Cast<FIrJob>(Env["ir.job"]).ClearOld();
					Env.Commit();
				});
				return JobsIn();
			};
			{
				const FRowHeld Done("ir_job", Old.at(0));
				const FRowHeld Failed("ir_job", Old.at(1));
				CHECK_EQ(Clear(), int64_t{2});
			}
			CHECK_EQ(Clear(), int64_t{0});
		});
		Run("jobs: a scheduled action whose row somebody keeps is planned at the next look, and its job ends without it", []
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			ActionDue(Action);
			std::string Problems;
			{
				const FRowHeld Held("ir_cron", Action);
				Core::Jobs::PlanDueActions(Problems);
				CHECK_EQ(JobsIn(), int64_t{0});
			}
			Core::Jobs::PlanDueActions(Problems);
			CHECK(JobsIn() == 1 && Problems.empty());
			Core::Jobs::GRowPatienceMs = 0;
			const auto LastRan = [&]
			{
				bool bRan = false;
				AsSystem([&](FEnv& Env)
				{ bRan = !Env["ir.cron"].Browse({Action}).Get("lastcall").IsNull(); });
				return bRan;
			};
			{
				const FRowHeld Held("ir_cron", Action);
				CHECK_EQ(RunDue().first, 1);
			}
			CHECK(JobsIn("done") == 1 && !LastRan());
			ActionDue(Action);
			CHECK_EQ(RunDue().first, 1);
			CHECK(LastRan());
		});
		Run("jobs: an action that was archived while its job waited still keeps what came of it", []
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			ActionDue(Action);
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			int64_t Failures = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"active", false}}));
				Base::Write(Base::Search(Env["ir.job"], FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Action)}}), Env.Vals({{"method_name", "_cron_fail"}}));
				Env.Commit();
			});
			CHECK_EQ(RunDue().first, 1);
			AsSystem([&](FEnv& Env)
			{ Failures = Env["ir.cron"].Browse({Action}).Get("failure_count").AsInt(); });
			CHECK_EQ(Failures, int64_t{1});
		});
	}

	// Everybody's turn, and how much one person may have kept (545).
	void ShareTests()
	{
		Run("jobs: the server's own work goes first, then people take turns, however many jobs one of them has", []
		{
			const FJobWorld World;
			const st_id SalOne = StartFor(World.Sal, 60);
			const st_id SalTwo = StartFor(World.Sal, 50);
			const st_id SalThree = StartFor(World.Sal, 40);
			const st_id Nia = StartFor(World.Nia, 30);
			const st_id Own = StartFor(0, 20);
			std::vector<st_id> Order;
			while (const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext())
			{
				Order.push_back(Job->Id);
			}
			CHECK(Order == (std::vector<st_id>{Own, SalOne, Nia, SalTwo, SalThree}));
		});
		Run("jobs: a person has as many at the same time on one server as they may, and the server's own work is not counted", []
		{
			const FJobWorld World;
			Core::Jobs::LimitEach(1);
			const st_id SalOne = StartFor(World.Sal, 60);
			const st_id SalTwo = StartFor(World.Sal, 50);
			const st_id Nia = StartFor(World.Nia, 30);
			std::optional<Core::Jobs::FTaken> First = Core::Jobs::TakeNext();
			std::optional<Core::Jobs::FTaken> const Second = Core::Jobs::TakeNext();
			CHECK(MustBeThere(First).Id == SalOne && MustBeThere(Second).Id == Nia);
			CHECK(!Core::Jobs::TakeNext().has_value());
			StartFor(0, 20);
			StartFor(0, 10);
			const std::optional<Core::Jobs::FTaken> Own = Core::Jobs::TakeNext();
			const std::optional<Core::Jobs::FTaken> OwnToo = Core::Jobs::TakeNext();
			CHECK(MustBeThere(Own).User == 0 && MustBeThere(OwnToo).User == 0);
			First.reset(); // it is over
			CHECK_EQ(MustBeThere(Core::Jobs::TakeNext()).Id, SalTwo);
		});
		Run("jobs: one person's long ones leave a thread of the server to everybody else's", []
		{
			const FJobWorld World;
			std::atomic<int> Inside{0};
			std::atomic<bool> bGoOn{false};
			*GInside = [&](const FEnv& Env)
			{
				if (Env.Uid() != World.Sal)
				{
					return;
				}
				++Inside;
				while (!bGoOn)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
				--Inside;
			};
			for (int Count = 0; Count < 3; ++Count)
			{
				StartFor(World.Sal, 60);
			}
			Server::FServer Server;
			Server.StartJobs(3, 3600);
			CHECK(Becomes([&]() noexcept
			{ return Inside.load() == 2; }));
			const st_id Own = StartFor(0, 0);
			CHECK(Becomes([&]
			{ return Seen(Own)["state"] == "done"; }));
			CHECK_EQ(Inside.load(), 2);
			bGoOn = true;
			CHECK(Becomes([]
			{ return JobsIn("done") == 4; }));
			Server.Stop();
		});
		// Rows as requests that were kept have them, so many of this person's in this state.
		const auto Keep = [](st_id Person, const char* State, int64_t Count, int64_t Bytes)
		{
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				for (int64_t At = 0; At < Count; ++At)
				{
					Ids.push_back(Base::Create(Env["ir.job"], Env.Vals({{"name", "Kept"}, {"user_id", FValue::Ref(Person)}, {"model_name", "tjob.note"}, {"method_name", "/import"}, {"state", State}, {"given", "{}"}, {"given_bytes", Bytes}})).Id());
				}
				Env.Commit();
			});
			return Ids;
		};
		Run("jobs: a person has only so many requests kept for later, the running ones among them, and others are not held up by that", [=]
		{
			const FJobWorld World;
			const auto Import = [](const Server::FHeaders& Who)
			{ return On(Who, "tjob.note", "import", {{"fields", {"text"}}, {"rows", FJsonDoc::array({FJsonDoc::array({"one"})})}, {"mode", "good"}, {"later", "Import into Notes"}}); };
			Keep(World.Sal, "running", 1, 2);
			Keep(World.Sal, "waiting", Core::Jobs::MostKeptRequests - 2, 2);
			const st_id Stopped = Keep(World.Sal, "stopped", 3, 2).front();
			Keep(World.Sal, "done", 3, 0);
			Start(World, "_mark"); // an app's own work is not a kept request
			CHECK_EQ(Import(World.AsSal).Status, 200);
			const FRemote Refused = Import(World.AsSal);
			CHECK(Refused.Status == 429 && Has(Refused.Error(), "Too much of yours is waiting"));
			CHECK_EQ(Import(World.AsEva).Status, 200);
			// Those that are over come back by the same count.
			const FRemote Again = Call(World.AsSal, Stopped, "try_again");
			CHECK(Again.Status == 422 && Has(Again.Error(), "Too much of yours is waiting") && Seen(Stopped)["state"] == "stopped");
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.job"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}}));
				Env.Commit();
			});
			CHECK_EQ(Call(World.AsSal, Stopped, "try_again").Status, 200);
			CHECK_EQ(Call(World.AsSal, Stopped, "try_again").Status, 200); // it waits already: nothing more is kept
			CHECK_EQ(Import(World.AsSal).Status, 429);
		});
		Run("jobs: what was sent with a person's kept requests has a limit too, and the oldest that failed let go of theirs for new ones", [=]
		{
			const FJobWorld World;
			Keep(World.Sal, "waiting", 1, Core::Jobs::MostKeptBytes - 300);
			const st_id Old = Keep(World.Sal, "failed", 1, 100).front();
			const st_id Newer = Keep(World.Sal, "stopped", 1, 100).front();
			const auto HasRoom = [&](int64_t Bytes)
			{
				bool bRoom = false;
				AsSystem([&](FEnv& Env)
				{
					bRoom = Core::Jobs::HasRoomToKeep(Env, World.Sal, Bytes);
					Env.Commit();
				});
				return bRoom;
			};
			const auto BytesOf = [](st_id Id)
			{
				int64_t Bytes = 0;
				AsSystem([&](FEnv& Env)
				{ Bytes = Env["ir.job"].Browse({Id}).Get("given_bytes").AsInt(); });
				return Bytes;
			};
			CHECK(HasRoom(100) && BytesOf(Old) == 100);
			CHECK(!HasRoom(301) && BytesOf(Old) == 100); // not even without them: then nothing is let go of
			CHECK(HasRoom(101) && BytesOf(Old) == 0 && BytesOf(Newer) == 100);
			CHECK(HasRoom(300) && BytesOf(Newer) == 0);
			CHECK_EQ(Call(World.AsSal, Old, "try_again").Status, 200);
		});
		Run("jobs: what came of a person's kept requests counts too, and the oldest that is done lets go of it, and says so", [=]
		{
			const FJobWorld World;
			const st_id Old = Keep(World.Sal, "done", 1, 100).front();
			const st_id Newer = Keep(World.Sal, "done", 1, 100).front();
			const st_id Theirs = Keep(World.Eva, "done", 1, 100).front();
			for (const st_id Id : {Old, Newer, Theirs})
			{
				Put(Id, "result", "{\"created\":1}");
			}
			const st_id Failed = Keep(World.Sal, "failed", 1, Core::Jobs::MostKeptBytes - 200).front(); // together as much as there may be
			const auto HasRoom = [&](int64_t Bytes, st_id Again)
			{
				bool bRoom = false;
				AsSystem([&](FEnv& Env)
				{
					bRoom = Core::Jobs::HasRoomToKeep(Env, World.Sal, Bytes, Again);
					Env.Commit();
				});
				return bRoom;
			};
			// What is kept of one, and what its person is told.
			const auto KeptOf = [](st_id Id)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Job = Env["ir.job"].Browse({Id});
					Out = std::to_string(Job.Get("given_bytes").AsInt()) + (Job.Get("result").IsNull() ? " none" : " result") + (Job.Get("given").IsNull() ? " none" : " given") + (Job.Get("problem").IsNull() ? "" : " told");
				});
				return Out;
			};
			CHECK(HasRoom(0, 0) && KeptOf(Old) == "100 result given");
			CHECK(HasRoom(1, 0) && KeptOf(Old) == "0 none none told" && KeptOf(Newer) == "100 result given");
			CHECK(Has(Seen(Old)["problem"].get<std::string>(), "the lines that were left out, was let go of"));
			CHECK(!HasRoom(201, Failed) && KeptOf(Newer) == "100 result given"); // the one to be done again keeps what was sent with it
			CHECK(HasRoom(200, Failed) && KeptOf(Newer) == "0 none none told" && KeptOf(Failed) == std::to_string(Core::Jobs::MostKeptBytes - 200) + " none given");
			CHECK(HasRoom(201, 0) && KeptOf(Failed) == "0 none none"); // one that failed says why it did, and is started anew
			CHECK_EQ(KeptOf(Theirs), "100 result given");
		});
		Run("jobs: one that is tried again keeps what was sent with it, though what came of others takes too much", [=]
		{
			const FJobWorld World;
			const st_id Failed = Keep(World.Sal, "failed", 1, 100).front();
			const st_id Done = Keep(World.Sal, "done", 1, Core::Jobs::MostKeptBytes).front();
			CHECK_EQ(Call(World.AsSal, Failed, "try_again").Status, 200);
			int64_t OfFailed = 0;
			int64_t OfDone = 0;
			AsSystem([&](FEnv& Env)
			{
				OfFailed = Env["ir.job"].Browse({Failed}).Get("given_bytes").AsInt();
				OfDone = Env["ir.job"].Browse({Done}).Get("given_bytes").AsInt();
			});
			CHECK(OfFailed == 100 && OfDone == 0);
		});
		Run("jobs: a kept request says how long what was sent with it is, until it is done; one that let go of it is to be started anew", []
		{
			const FJobWorld World;
			const st_id Id = On(World.AsSal, "tjob.note", "import", {{"fields", {"text"}}, {"rows", FJsonDoc::array({FJsonDoc::array({"one"})})}, {"mode", "good"}, {"later", "Import into Notes"}}).Body.at("job");
			const auto Given = [](st_id Job)
			{
				std::pair<int64_t, int64_t> Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Row = Env["ir.job"].Browse({Job});
					Out = {Row.Get("given_bytes").AsInt(), Row.Get("given").IsNull() ? 0 : static_cast<int64_t>(Row.Get("given").AsStr().size())};
				});
				return Out;
			};
			CHECK(Given(Id).first > 0 && Given(Id).second > 0);
			RunDue();
			// Then what came of it counts, the lines it left out may be as many as were sent.
			CHECK(Seen(Id)["state"] == "done" && Given(Id).first > 0 && Given(Id).second == 0);
			const st_id Empty = StartFor(World.Sal, 0, "/import");
			RunDue();
			CHECK(Seen(Empty)["state"] == "failed" && Seen(Empty)["failures"] == 1 && Has(Seen(Empty)["problem"].get<std::string>(), "start it anew"));
		});
	}

	// What a scheduled action may run, and who writes the rows of jobs (464).
	void ReachTests()
	{
		const std::string Refused = "whose name starts with _cron_";
		Run("jobs: a scheduled action names a method an app made for it, whoever saves it", [=]
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			for (const auto& [Model, Method] : std::vector<std::pair<const char*, const char*>>{{"tjob.note", "_mark"}, {"tjob.note", "unlink"}, {"tjob.note", "/import"}, {"tjob.note", "_cron_none"}, {"tjob.note", "_cron_clear"}, {"tjob.none", "_cron_mark"}, {"none at all", "_cron_mark"}})
			{
				const FRemote Made = On(World.AsAdmin, "ir.cron", "create", {{"values", {{"name", "Odd"}, {"model", Model}, {"method", Method}}}});
				CHECK(Made.Status == 422 && Has(Made.Error(), Refused));
				const FRemote Changed = On(World.AsAdmin, "ir.cron", "write", {{"ids", {Action}}, {"values", {{"model", Model}, {"method", Method}}}});
				CHECK(Changed.Status == 422 && Has(Changed.Error(), Refused));
				AsSystem([&](FEnv& Env)
				{
					CHECK_ERROR(Refused, Env.Atomic([&]
					{ Base::Create(Env["ir.cron"], Env.Vals({{"name", "Odd"}, {"model", Model}, {"method", Method}})); }));
				});
			}
			CHECK_EQ(On(World.AsAdmin, "ir.cron", "write", {{"ids", {Action}}, {"values", {{"method", "_cron_fail"}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "ir.cron", "write", {{"ids", {Action}}, {"values", {{"model", "ir.job"}, {"method", "_cron_clear"}}}}).Status, 200);
		});
		Run("jobs: an action saved before that was asked runs nothing, and says why", [=]
		{
			const FJobWorld World;
			for (const char* Method : {"_mark", "/import"})
			{
				const st_id Action = MakeAction();
				ActionDue(Action);
				std::string Problems;
				Core::Jobs::PlanDueActions(Problems);
				st_id Job = 0;
				AsSystem([&](FEnv& Env)
				{ Job = Base::Search(Env["ir.job"], FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Action)}}).Id(); });
				Put(Job, "method_name", Method);
				RunDue();
				CHECK(Seen(Job)["state"] == "failed" && Seen(Job)["failures"] == 1 && Has(Seen(Job)["problem"].get<std::string>(), Refused));
			}
			CHECK(Notes().empty());
		});
		Run("jobs: nobody writes the row of one by hand, an administrator who was given every right neither", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "jobs"}, {"model_id", FValue::Ref(Env.Ref("base.model_ir_job").Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_system").Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
				Env.Commit();
			});
			CHECK_EQ(On(World.AsAdmin, "ir.job", "read", {{"ids", {Id}}, {"fields", {"name"}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "ir.job", "write", {{"ids", {Id}}, {"values", {{"user_id", Administrator()}}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "ir.job", "create", {{"values", {{"name", "Mine"}, {"model_name", "res.users"}, {"method_name", "unlink"}}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "ir.job", "unlink", {{"ids", {Id}}}).Status, 403);
			CHECK(Seen(Id)["state"] == "waiting" && JobsIn() == 1);
		});
	}

	// Does the work in a transaction of its own, as a server does that beats, joins or leaves (FSwarm::FInTransaction).
	void InOwnTransaction(const std::function<void(Core::IStore&)>& Work)
	{
		AsSystem([&](FEnv& Env)
		{
			Work(Core::Owner(Env.Raw())->Store());
			Env.Commit();
		});
	}
	// The servers that work with the test's database, by their marks.
	FStrings ServersNow()
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{ Out = ServersListed(Program().Opened, Core::Owner(Env.Raw())->Store()); });
		return Out;
	}
	// Plans what is due as a server with this place does; gives how many jobs there are then.
	int64_t PlanAs(const Core::FSwarm* Swarm)
	{
		std::string Problems;
		Core::Jobs::PlanDueActions(Problems, Swarm);
		CHECK_EQ(Problems, "");
		return JobsIn();
	}

	void SeveralServersTests()
	{
		Run("jobs: of several servers the Dom alone plans what is due, and the first Sub once it left; a script plans by itself", []
		{
			const FJobWorld World;
			Core::FSwarm First(AnHour);
			Core::FSwarm Second(AnHour);
			ActionDue(MakeAction());
			CHECK_EQ(PlanAs(&First), int64_t{0}); // it has not joined
			First.Beat(InOwnTransaction);
			Second.Beat(InOwnTransaction);
			CHECK_EQ(PlanAs(&Second), int64_t{0});
			CHECK_EQ(PlanAs(&First), int64_t{1});
			// Each is told whether it plans, also when nothing is due.
			std::string Problems;
			CHECK(!Core::Jobs::PlanDueActions(Problems, &Second));
			CHECK(Core::Jobs::PlanDueActions(Problems, &First));
			CHECK(Core::Jobs::PlanDueActions(Problems));
			ActionDue(MakeAction());
			ActionDue(MakeAction());
			CHECK_EQ(PlanAs(&Second), int64_t{1});
			First.Leave(InOwnTransaction);
			CHECK_EQ(PlanAs(&First), int64_t{1});
			CHECK_EQ(PlanAs(&Second), int64_t{3});
			ActionDue(MakeAction());
			CHECK_EQ(PlanAs(nullptr), int64_t{4});
		});
		Run("jobs: a Dom that freezes while it plans loses what it had begun, and the next Dom plans that very action", []
		{
			if (!OnPostgres())
			{
				Skip("only there a transaction that stands still is ended");
				return;
			}
			const FJobWorld World;
			const st_id Action = MakeAction();
			ActionDue(Action);
			Core::FSwarm First(AnHour);
			Core::FSwarm Second(AnHour);
			First.Beat(InOwnTransaction);
			Second.Beat(InOwnTransaction);
			Core::EndServersIdleAfter(500);
			Host::FEnvPtr Frozen;
			// A computer may be so busy that it is ended before it has done anything: then once more.
			CHECK(Becomes([&]
			{
				try
				{
					Frozen = Host::NewEnv();
					Core::IStore& Store = Core::Owner(Frozen.get())->Store();
					const bool bFirst = First.HoldFirstPlace(Store);
					Store.Update("ir_cron", {Action}, {{"nextcall", Core::FVal::From(FValue(Now().AddSeconds(3600)).Raw)}});
					return bFirst;
				}
				catch (const FError&)
				{
					return false;
				}
			}));
			Core::EndServersIdleAfter(0);
			const bool bEnded = Becomes([]
			{ return HowManyStandStill() == 0; });
			if (!bEnded)
			{
				throw std::runtime_error("the Dom that stands still was not ended");
			}
			CHECK_EQ(PlanAs(&Second), int64_t{0}); // it still counts as one that lives
			AsSystem([&](FEnv& Env)
			{ SetLastBeat(Program().Opened, Core::Owner(Env.Raw())->Store(), ServersNow().at(0), TwoHours); });
			InOwnTransaction([](Core::IStore& Store)
			{ Store.RemoveSilentServers(AnHour.count()); });
			CHECK_EQ(PlanAs(&Second), int64_t{1});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.job"], FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Action)}}), int64_t{1}); });
			CHECK_ERROR("", FEnv(Frozen.get()).Commit());
			CHECK_EQ(JobsIn(), int64_t{1});
		});
		Run("jobs: the Dom holds the first place in the very transaction that plans, until the job is saved", []
		{
			const FJobWorld World;
			Core::EndServersIdleAfter(0);
			Core::FSwarm First(AnHour);
			Core::FSwarm Second(AnHour);
			First.Beat(InOwnTransaction);
			Second.Beat(InOwnTransaction);
			const FStrings Both = ServersNow();
			ActionDue(MakeAction());
			// Meanwhile whoever holds nothing is taken out.
			*GWhenPlanned = [](const FEnv& Env)
			{
				InTransactionOf(*Core::Owner(Env.Raw())->Store().Connect(), [](Core::IStore& Beside)
				{ Beside.RemoveSilentServers(0); });
			};
			CHECK_EQ(PlanAs(&First), int64_t{1});
			CHECK_EQ(ServersNow(), FStrings{Both.at(0)});
		});
		Run("jobs: the threads of a Sub plan nothing until it is the Dom, and leave no server behind when they end", []
		{
			const FJobWorld World;
			const st_id Action = MakeAction();
			std::atomic<int> Rounds = 0;
			Server::FJobThreads::SetHourlyWorkAfter(0);
			Core::FSwarm Other(AnHour);
			Other.Beat(InOwnTransaction);
			std::optional<FServersKept> Kept; // else the threads would take it out as silent on a very busy computer
			AsSystem([&](FEnv& Env)
			{ Kept.emplace(Program().Opened, Core::Owner(Env.Raw())->Store()); });
			{
				const Server::FJobThreads Threads(0, 0, [&Rounds]() noexcept
				{ ++Rounds; });
				CHECK(Becomes([]
				{ return ServersNow().size() == 2; }));
				ActionDue(Action);
				CHECK(Becomes([&, Wanted = Rounds + 3]() noexcept
				{ return Rounds >= Wanted; }));
				CHECK_EQ(JobsIn(), int64_t{0});
				Kept.reset();
				Other.Leave(InOwnTransaction);
				CHECK(Becomes([]
				{ return JobsIn() == 1; }));
				CHECK_EQ(ServersNow().size(), size_t{1});
			}
			CHECK(ServersNow().empty());
			Server::FJobThreads::SetHourlyWorkAfter(3600);
		});
		Run("jobs: a Sub whose time to plan came while another was the Dom plans at its next second once it is the Dom, and then no more often than before", []
		{
			using FClock = std::chrono::steady_clock;
			constexpr std::chrono::seconds Each{4};
			const FJobWorld World;
			const st_id Next = MakeAction();
			ActionDue(MakeAction());
			Core::FSwarm Other(AnHour);
			Other.Beat(InOwnTransaction);
			std::optional<FServersKept> Kept; // else the threads would take it out as silent on a very busy computer
			AsSystem([&](FEnv& Env)
			{ Kept.emplace(Program().Opened, Core::Owner(Env.Raw())->Store()); });
			std::vector<FClock::time_point> Rounds; // when each round of the planning thread was over; that thread's alone, as is the next
			size_t Left = 0;                        // the round in which the other server left
			std::atomic<int64_t> RoundAfter = -1;   // how many jobs there were one round after it
			std::atomic<bool> bTooEarly = false;
			std::atomic<bool> bOver = false;
			Server::FJobThreads::SetHourlyWorkAfter(0);
			{
				const Server::FJobThreads Threads(NumberAs<int>(Each.count()), 0, [&]
				{
					Rounds.push_back(FClock::now());
					if (Left == 0)
					{ // a round begins a second after the one before it: this one began four seconds after the thread did, and was due
						if (Rounds.size() > 1 && Rounds.at(Rounds.size() - 2) - Rounds.front() >= Each - std::chrono::seconds(2))
						{
							Kept.reset();
							Other.Leave(InOwnTransaction);
							Left = Rounds.size();
						}
					}
					else if (Rounds.size() == Left + 1)
					{
						RoundAfter = JobsIn();
						ActionDue(Next);
					}
					else if (Rounds.size() == Left + 2)
					{
						bTooEarly = JobsIn() > 1 && Rounds.back() - Rounds.at(Left - 1) < Each; // on a very busy computer it may be time again
						bOver = true;
					}
				});
				CHECK(Becomes([&]() noexcept
				{ return bOver.load(); }));
			}
			Server::FJobThreads::SetHourlyWorkAfter(3600);
			CHECK_EQ(RoundAfter.load(), int64_t{1});
			CHECK(!bTooEarly);
		});
		Run("jobs: a server that stops leaves the others at once, and goes on saying that its jobs live until the last of them has ended", []
		{
			const FJobWorld World;
			const st_id Id = Start(World, "_mark");
			std::atomic<bool> bInside = false;
			std::atomic<bool> bLetGo = false;
			*GInside = [&](const FEnv&)
			{
				bInside = true;
				static_cast<void>(Becomes([&]() noexcept
				{ return bLetGo.load(); }));
			};
			std::optional<Server::FJobThreads> Threads;
			Threads.emplace(3600, 3, []() noexcept {});
			CHECK(Becomes([&]
			{ return bInside && ServersNow().size() == 1; }));
			std::thread Stop([&]
			{ Threads.reset(); });
			const bool bLeft = Becomes([]
			{ return ServersNow().empty(); });
			Put(Id, "seen_at", Now().AddSeconds(-60)); // sixty more, and another server runs it too
			const bool bSeen = Becomes([&]
			{ return IsSeenSince(Id, Now().AddSeconds(-40)); });
			const FJsonDoc Meanwhile = Seen(Id);
			bLetGo = true;
			Stop.join();
			CHECK(bLeft && bSeen);
			CHECK_EQ(Meanwhile["takes"], FJsonDoc(1));
		});
	}

	void ServerJobTestsEach()
	{
		RunningTests();
		SeeingTests();
		ScheduledTests();
		RhythmTests();
		AskedTests();
		ImportTests();
		ThreadTests();
		KeptRowTests();
		ShareTests();
		ReachTests();
		SeveralServersTests();
	}
} // namespace

extern const FArea ServerJobTests;
constinit const FArea ServerJobTests("jobs", {&AppBelowMail, &AppTjob}, ServerJobTestsEach);

// Background jobs: who runs them and as whom, what comes of one that fails, is stopped or loses its server, and an
// import that runs as one.
#include "worlds/LoginWorld.h"

#include <base/models/ir_cron.h>
#include <base/models/ir_job.h>
#include "basics/JobBell.h"
#include "jobs/Jobs.h"
#include "jobs/RunningJobs.h"
#include "login/Agents.h"
#include "server/Gate.h"
#include "server/ServerJobs.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include <access/AgentLimits.h>

#include <functional>
#include <map>
#include <memory>
#include <sstream>

using namespace Strata;

namespace
{
	std::function<void(const FEnv&)> GInside; // what the test does in the middle of the job
	FStrings GToldOfJobs;                     // what an app beneath all others was told of jobs
	bool GTellingFails = false;               // whether that app fails when it is told of a failure
	std::atomic<int> GJobAttempts{0};         // how often a job's method was called
	std::function<void(st_id)> GBeforeWrite;  // what the test does just before a note that was read is changed
} // namespace

// Beneath the mail app, which tells the administrators of a job that failed: this is still asked. Apps are set up in the
// order of their names where nothing else decides, so this one is named to come before "mail".
struct FJobTold : TModel<FJobTold>
{
	static constexpr auto _inherit = "ir.job";

	STRATA_METHOD("_tell_failed", TellFailed)
	void TellFailed_Implementation(FSuper Super)
	{
		Super();
		GToldOfJobs.push_back("failed");
		if (GTellingFails)
		{
			throw FError("nobody could be told");
		}
	}
	STRATA_METHOD("_tell_settled", TellSettled)
	void TellSettled_Implementation(FSuper Super)
	{
		Super();
		GToldOfJobs.push_back("settled");
	}
};

STRATA_STATIC_APP(AppBelowMail, "below_mail", "1.0", "")
{
	App.Register<FJobTold>();
}

// Notes that people leave: each job of these tests writes some.
struct FJobNote : TModel<FJobNote>
{
	static constexpr auto _name = "tjob.note";
	static constexpr auto _description = "Note";
	FChar Text = Char("text").Required();
	FMany2one CompanyId = Many2one("company_id", "res.company").DefaultFrom("_default_company");
	FConstraint NotBad = Check("check_not_bad", FDomain{{"text", ST_NE, "bad"}}, "This is a bad note.");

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
		if (GInside)
		{
			GInside(Env());
		}
		Base::NoteProgress(Env(), 2, 2);
	}
	STRATA_METHOD("_fail", Fail)
	void Fail_Implementation()
	{
		Create({{"text", "must not stay"}});
		throw FError("no luck today");
	}
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		if (const std::function<void(st_id)> Before = std::exchange(GBeforeWrite, nullptr))
		{
			(void)Get("text").AsStr(); // read, so that a change of somebody else's is a clash
			Before(Id());
			GBeforeWrite = Before;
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
			if (GInside)
			{
				GInside(Env());
			}
			Base::Write(Note, Env().Vals({{"text", Env().Hold(Before + " changed")}}));
		}
	}
	// Refuses for a reason that is no clash, and says how often it was run.
	STRATA_METHOD("_refuse", Refuse)
	void Refuse_Implementation()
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
		Server::FHeaders AsSal, AsNia, AsEva, AsAdmin;
		FJobWorld()
			: FLoginWorld(true, {"below_mail", "sale", "tjob"})
		{
			GInside = nullptr;
			GBeforeWrite = nullptr;
			GToldOfJobs.clear();
			GTellingFails = false;
			GJobAttempts = 0;
			GiveImportRole(Sal); // they import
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
			GInside = nullptr;
			GBeforeWrite = nullptr;
		}
		FJobWorld(const FJobWorld&) = delete;
		FJobWorld& operator=(const FJobWorld&) = delete;
	};

	// A job of Sal's that calls this method of a new note.
	st_id Start(const FLoginWorld& World, const char* Method, bool bSudo = false)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
		const FEnv Env(Handle.get());
		const FRecordset Note = Cast<FJobNote>(Env["tjob.note"]).Create({{"text", "note"}});
		const st_id Id = Base::Later(bSudo ? Note.Sudo() : Note, Method, "Notes").Id();
		Env.Commit();
		return Id;
	}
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
			for (const FRecordset Note : Base::Search(Env["tjob.note"], FDomain().OrderBy("id")))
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
		{ Next = Env["ir.job"].Browse({Id}).Get("nextcall").AsDatetime().Micros - Seconds * 1000000; });
		return Next >= Before.Micros && Next <= Now().Micros;
	}
	// Whether somebody said between `Before` and now, by the database's clock, that the job lives.
	bool IsSeenSince(st_id Id, const FDatetimeValue& Before)
	{
		const Core::Jobs::FSystemEnv System;
		const int64_t At = System.Job(Id).Get("seen_at").AsDatetime().Micros;
		return At > Before.Micros - 1000000 && At <= System.DatabaseNow().Micros; // kept in whole seconds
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
		{ Count = Base::SearchCount(Env["ir.job.activity"], FDomain{{"user_id", ST_EQ, FValue::Ref(Person)}}); });
		return Count;
	}
	// The notices for the operator of this kind, as "<times>: <notice>".
	FStrings NoticesOf(const char* Kind)
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset Notice : Base::Search(Env["ir.notice"], FDomain{{"kind", ST_EQ, Kind}}.OrderBy("id")))
			{
				Out.push_back(std::to_string(Notice.Get("times").AsInt()) + ": " + std::string(Notice.Get("name").AsStr()));
			}
		});
		return Out;
	}
	FRemote Call(const Server::FHeaders& Who, st_id Id, const std::string& Method)
	{
		return On(Who, "ir.job", "call/" + Method, {{"ids", {Id}}});
	}
} // namespace

static void RunningTests()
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
		const std::string By = "by " + std::to_string(World.Sal), In = " in " + std::to_string(World.Company) + " ";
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
	Run("jobs: one that fails is undone, tried again after longer waits, and then given up until somebody looks", []
	{
		const FJobWorld World;
		const st_id Id = Start(World, "_fail"), Admin = Administrator();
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
			CHECK_EQ(ToDo(Admin), int64_t(0));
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
		CHECK_EQ(GToldOfJobs, (FStrings{"failed", "settled"}));
		CHECK_EQ(Call(World.AsSal, Id, "try_again").Status, 200);
		CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0 && Seen(Id)["settled"] == false && Seen(Id)["problem"] == "");
		CHECK_EQ(RunDue().first, 1);
		Put(Id, "most_tries", FValue(2));
		MakeDue(Id);
		RunDue();
		CHECK(Seen(Id)["state"] == "failed" && ToDo(Admin) == 1);
		CHECK_EQ(NoticesOf("job"), (FStrings{"2: The background job \"Notes\" failed: no luck today"})); // the same job, not seen to yet
		CHECK_EQ(Call(World.AsAdmin, Id, "try_again").Status, 200);
		CHECK_EQ(ToDo(Admin), int64_t(0));
		// One that waits for its next try is tried at once when somebody asks.
		const st_id Again = Start(World, "_fail");
		RunDue();
		Before = Now();
		CHECK_EQ(Call(World.AsSal, Again, "try_again").Status, 200);
		CHECK(Seen(Again)["failures"] == 0 && WaitsFrom(Again, 0, Before));
		// A job that was planned for something that is no longer there.
		const st_id Odd = Start(World, "_nothing");
		CHECK_EQ(RunDue().first, 2);
		CHECK(Seen(Odd)["problem"].get<std::string>().find("_nothing") != std::string::npos);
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
	Run("jobs: one can be stopped while it waits and while it runs, and what it did is undone", []
	{
		const FJobWorld World;
		const st_id Waits = Start(World, "_mark");
		CHECK_EQ(Call(World.AsSal, Waits, "stop").Status, 200);
		CHECK_EQ(Seen(Waits)["state"], FJsonDoc("stopped"));
		CHECK_EQ(RunDue().first, 0);
		const st_id Runs = Start(World, "_mark");
		GInside = [&](const FEnv&)
		{
			CHECK_EQ(Call(World.AsSal, Runs, "stop").Status, 200);
			CHECK_EQ(Seen(Runs)["state"], FJsonDoc("running"));
			Core::Jobs::Beat();
			CHECK(Seen(Runs)["done_count"] == 1 && Seen(Runs)["total_count"] == 2);
		};
		CHECK(RunDue() == std::pair(1, std::string()));
		CHECK(Seen(Runs)["state"] == "stopped" && Seen(Runs)["stopping"] == false && Seen(Runs)["ended"] == true);
		CHECK(Notes() == (FStrings{"note", "note"}));
		GInside = nullptr;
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
		GInside = [&](const FEnv&)
		{ Core::Jobs::Interrupt(++Times == 1); };
		std::string Problems;
		Core::Jobs::RunTaken(*Core::Jobs::TakeNext(), Problems);
		CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0 && Problems.empty());
		CHECK(Notes() == (FStrings{"note"}));
		CHECK(!Core::Jobs::TakeNext().has_value()); // it is due, and waits until the server is done with the other thing
		Core::Jobs::Interrupt(false);
		CHECK_EQ(RunDue().first, 1);
		CHECK_EQ(Seen(Id)["state"], FJsonDoc("done"));
	});
	Run("jobs: while the server has something else to do first none is taken, and one that gave way is not taken again until after it", []
	{
		const FJobWorld World;
		const st_id First = Start(World, "_mark"), Second = Start(World, "_mark");
		Core::Jobs::Interrupt(true);
		CHECK_EQ(RunDue().first, 0);
		CHECK_EQ(Seen(First)["takes"], FJsonDoc(0));
		Core::Jobs::Interrupt(false);
		GInside = [](const FEnv&)
		{ Core::Jobs::Interrupt(true); };
		CHECK_EQ(RunDue().first, 1); // it ends: given back and taken again, it went on for as long as the server was busy
		CHECK(Seen(First)["state"] == "waiting" && Seen(First)["takes"] == 1 && Seen(First)["failures"] == 0);
		CHECK_EQ(Seen(Second)["takes"], FJsonDoc(0));
		GInside = nullptr;
		// Whoever waits for a job looks at once when it is over: without the ring this waits past the time a test has.
		Core::JobBell::Wait(std::chrono::seconds(0));
		Core::Jobs::Interrupt(false);
		Core::JobBell::Wait(std::chrono::hours(24));
		CHECK_EQ(RunDue().first, 2);
		CHECK(Seen(First)["state"] == "done" && Seen(First)["takes"] == 2);
		CHECK(Seen(Second)["state"] == "done" && Seen(Second)["takes"] == 1);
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
		GInside = [&](const FEnv&) { // it was only slow: another has taken its job meanwhile
			Put(Id, "seen_at", Now().AddSeconds(-130));
			CHECK_EQ(Core::Jobs::TakeNext()->Takes, int64_t(3));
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
		const std::optional<Core::Jobs::FTaken> Taken = Core::Jobs::TakeNext();
		Core::Jobs::FRunningJob Here(Id, Taken->Takes);
		const auto BeatAt = [&](int64_t Second)
		{
			Put(Id, "seen_at", Now().AddSeconds(-100));
			const Core::Jobs::FSystemEnv System;
			const FDatetimeValue Before = System.DatabaseNow();
			Here.Beat(System, Second * 1000000LL);
			System.Env.Commit();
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
		Core::Jobs::RunTaken(*Taken, Problems);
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
			const std::optional<Core::Jobs::FTaken> Taken = Core::Jobs::TakeNext();
			Here[Taken->Id] = std::make_shared<Core::Jobs::FRunningJob>(Taken->Id, Taken->Takes);
			Turns.push_back(std::make_unique<Core::Jobs::FRunningJob::FTurn>(Here[Taken->Id]));
		}
		const st_id Gone = Here.begin()->first, Other = std::next(Here.begin())->first, Lives = Here.rbegin()->first;
		{
			const Core::Jobs::FSystemEnv System;
			Base::Unlink(System.Job(Gone));
			System.Env.Commit();
		}
		Put(Other, "takes", FValue(int64_t(9)));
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
	Run("jobs: one that another took or finished since it was found is left alone", []
	{
		const FJobWorld World;
		const st_id First = Start(World, "_mark"), Taken = Start(World, "_mark"), Finished = Start(World, "_mark");
		std::optional<Core::Jobs::FTaken> Got;
		std::thread Other;
		{
			auto Handle = Host::NewEnv();
			Core::FEnv* const Holds = Core::Owner(Handle.get());
			Holds->Store().LockRow("ir_job", First);
			Other = std::thread([&Got]
			{ Got = Core::Jobs::TakeNext(); });
			std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it has found all three, and waits for the first
			Put(Taken, "seen_at", Now());
			Put(Taken, "state", "running");
			Put(Finished, "state", "done");
			FEnv Env(Handle.get());
			Base::Write(Env["ir.job"].Browse({First}), Env.Vals({{"state", "done"}}));
			Env.Commit();
		}
		Other.join();
		CHECK(!Got.has_value());
		CHECK(Seen(Taken)["takes"] == 0 && Seen(Finished)["state"] == "done");
	});
	Run("jobs: one deleted while it runs is undone quietly, and a kept request fails for good where no server runs it", []
	{
		const FJobWorld World;
		const st_id Id = Start(World, "_mark");
		GInside = [&](const FEnv&)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["ir.job"].Browse({Id}));
				Env.Commit();
			});
		};
		CHECK(RunDue() == std::pair(1, std::string()));
		CHECK(Notes() == (FStrings{"note"}));
		GInside = nullptr;
		st_id Kept = 0;
		AsSystem([&](FEnv& Env)
		{
			Kept = Base::Create(Env["ir.job"], Env.Vals({{"name", "Kept"}, {"model_name", "tjob.note"}, {"method_name", "/import"}})).Id();
			Env.Commit();
		});
		CHECK(RunDue() == std::pair(1, std::string("job 'Kept': only a server runs this")));
		CHECK(Seen(Kept)["state"] == "failed" && Seen(Kept)["failures"] == 1);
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
		GInside = [&](const FEnv& Env)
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
		GInside = [&](const FEnv&) { // the other server holds the job, and has not saved yet when this one comes to its end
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
			const std::optional<Core::Jobs::FTaken> Taken = Core::Jobs::TakeNext();
			Put(Id, "takes", FValue(Taken->Takes + MoreTakes)); // taken over, or saved as done with the answer lost
			Put(Id, "state", FValue(State));
			std::string Problems;
			Core::Jobs::RunTaken(*Taken, Problems);
			return std::pair(std::string(Seen(Id)["state"].get<std::string>()), Seen(Id)["failures"].get<int64_t>());
		};
		CHECK(EndsAfter("_fail", "running", 1) == std::pair(std::string("running"), int64_t(0)));
		CHECK(EndsAfter("_fail", "done", 0) == std::pair(std::string("done"), int64_t(0)));
		GInside = [](const FEnv&)
		{ Core::Jobs::Interrupt(true); };
		CHECK(EndsAfter("_mark", "running", 1) == std::pair(std::string("running"), int64_t(0)));
		Core::Jobs::Interrupt(false);
	});
	Run("jobs: one that gives up while another server takes it over waits for that server's save, and leaves the job to it", []
	{
		const FJobWorld World;
		const st_id Id = Start(World, "_mark");
		Host::FEnvPtr Handle;
		std::thread Saves;
		GInside = [&](const FEnv&)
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
		const st_id Id = Start(World, "_change"), Note = OnlyNote();
		GInside = [&](const FEnv&)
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
		const st_id Id = Start(World, "_change"), Note = OnlyNote();
		int Writes = 0;
		GInside = [&](const FEnv&)
		{
			AsSystem([&](FEnv& Other)
			{
				Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", Other.Hold("other " + std::to_string(++Writes))}}));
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
		const st_id Id = Start(World, "_change"), Note = OnlyNote();
		GInside = [&](const FEnv&)
		{
			AsSystem([&](FEnv& Other)
			{
				Base::Write(Other["tjob.note"].Browse({Note}), Other.Vals({{"text", "other"}}));
				Other.Commit();
			});
			Core::Jobs::Interrupt(true);
		};
		std::string Problems;
		Core::Jobs::RunTaken(Core::Jobs::TakeNext().value(), Problems);
		Core::Jobs::Interrupt(false);
		CHECK(GJobAttempts.load() == 1 && Problems.empty());
		CHECK(Seen(Id)["state"] == "waiting" && Seen(Id)["failures"] == 0); // it gave way, and failed at nothing
		GInside = nullptr;
		RunDue();
		CHECK(Seen(Id)["state"] == "done" && Notes() == (FStrings{"other changed"}));
	});
}

static void SeeingTests()
{
	Run("jobs: everybody sees and stops their own, who holds Settings all of them", []
	{
		const FJobWorld World;
		const st_id Id = Start(World, "_mark");
		const auto Count = [](const Server::FHeaders& Who)
		{ return On(Who, "ir.job", "search", {{"domain", FJsonDoc::array()}}).Body["ids"].size(); };
		CHECK_EQ(Count(World.AsSal), size_t(1));
		CHECK_EQ(Count(World.AsNia), size_t(0));
		CHECK_EQ(Count(World.AsEva), size_t(0));
		CHECK_EQ(Count(World.AsAdmin), size_t(1));
		for (const char* Method : {"stop", "try_again", "put_aside"})
		{
			const FRemote Other = Call(World.AsEva, Id, Method), None = Call(World.AsEva, Id + 100, Method);
			CHECK(Other.Status >= 400 && Other.Status == None.Status);
			CHECK_EQ(Call(World.AsAdmin, Id, Method).Body["result"], FJsonDoc(true)); // as Odoo's buttons answer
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
			Put(Id, "date_done", Now().AddSeconds(-86400 * Days));
			AsSystem([](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"]).ClearOld();
				Env.Commit();
			});
			int64_t Count = 0;
			AsSystem([&](FEnv& Env)
			{ Count = Base::SearchCount(Env["ir.job"], FDomain{{"id", ST_EQ, Id}}); });
			return Count == 1;
		};
		CHECK(Left("done", 6) && !Left("done", 8) && Left("stopped", 6) && !Left("stopped", 8));
		CHECK(Left("failed", 89) && !Left("failed", 91) && Left("running", 91));
	});
}

static void ScheduledTests()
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
			Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_mark"}, {"interval_type", "minutes"}, {"interval_number", 5}})).Id();
			Env.Commit();
		});
		Due();
		std::string Problems;
		Core::Jobs::PlanDueActions(Problems);
		Due();
		Core::Jobs::PlanDueActions(Problems);
		CHECK_EQ(Jobs(), int64_t(1));
		const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext();
		Due();
		Core::Jobs::PlanDueActions(Problems);
		CHECK_EQ(Jobs(), int64_t(1));
		Core::Jobs::RunTaken(*Job, Problems);
		Due();
		CHECK(RunDue().first == 1 && Jobs() == 1 && Problems.empty());
		CHECK_EQ(NoticesOf("schedule"), (FStrings{"2: The scheduled action \"Notes\" was due, but its run before had not ended: this turn was left out."}));
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Row = Env["ir.cron"].Browse({Action});
			const int64_t Wait = (Row.Get("nextcall").AsDatetime().Micros - Now().Micros) / 1000000;
			CHECK(Wait > 260 && Wait <= 270); // thirty seconds late, and back in its own rhythm
			CHECK_EQ(Notes().size(), size_t(2));
		});
	});
}

// When a scheduled action that was due at `Due` is due next, once it was planned, in this rhythm.
static FDatetimeValue NextAfter(FDatetimeValue Due, const char* Unit, int64_t Every)
{
	st_id Action = 0;
	AsSystem([&](FEnv& Env)
	{
		Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_mark"}, {"interval_type", Unit}, {"interval_number", Every}, {"nextcall", Due}})).Id();
		Env.Commit();
	});
	std::string Problems;
	Core::Jobs::PlanDueActions(Problems);
	FDatetimeValue Next;
	AsSystem([&](FEnv& Env)
	{ Next = Env["ir.cron"].Browse({Action}).Get("nextcall").AsDatetime(); });
	return Next;
}

static void RhythmTests()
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
		{ return FDateValue::Of(Year, Month, Day).Days * Detail::MicrosPerDay + 3600000000LL; }; // an hour past midnight
		const int64_t ThisMonth = At(Today.Year(), Today.Month(), 28), NextMonth = At(Today.Year() + (Today.Month() == 12), Today.Month() % 12 + 1, 28);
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
				{ Base::Create(Env["ir.cron"], Env.Vals({{"name", "Too rare"}, {"model", "tjob.note"}, {"method", "_mark"}, {"interval_type", Unit}, {"interval_number", Most + 1}})); }));
			});
		}
		CHECK(NextAfter(Due, "months", 120).Micros > Now().Micros);
		AsSystem([&](FEnv& Env)
		{
			for (const int64_t Every : {int64_t{121}, int64_t{12} << 32, int64_t{1} << 51})
			{
				CHECK_ERROR("repeats at least once in ten years", Env.Atomic([&]
				{ Base::Create(Env["ir.cron"], Env.Vals({{"name", "Too rare"}, {"model", "tjob.note"}, {"method", "_mark"}, {"interval_type", "months"}, {"interval_number", Every}})); }));
			}
			const FRecordset Kept = Base::Search(Env["ir.cron"], FDomain{{"interval_type", ST_EQ, "days"}});
			CHECK_ERROR("repeats at least once in ten years", Env.Atomic([&]
			{ Base::Write(Kept, Env.Vals({{"interval_number", int64_t{1} << 51}})); }));
		});
	});
}

// A scheduled action that calls the notes' _mark, next due in an hour.
static st_id MakeAction(bool bListens = false)
{
	st_id Action = 0;
	AsSystem([&](FEnv& Env)
	{
		Action = Base::Create(Env["ir.cron"], Env.Vals({{"name", "Notes"}, {"model", "tjob.note"}, {"method", "_mark"}, {"interval_type", "hours"}, {"nextcall", Now().AddSeconds(3600)}, {"listens", bListens}})).Id();
		Env.Commit();
	});
	return Action;
}

static void AskedTests()
{
	Run("jobs: a scheduled action runs when it was asked to, once for all who asked, and again for who asked while it ran", []
	{
		const FJobWorld World;
		const st_id One = MakeAction(), Two = MakeAction(), Never = MakeAction();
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
		const std::optional<Core::Jobs::FTaken> Running = Core::Jobs::TakeNext();
		Ask(One, -1);
		Core::Jobs::PlanDueActions(Problems); // it runs: this one is for after it
		CHECK(Core::Jobs::HasDueTrigger() && !Core::Jobs::TakeNext().has_value());
		CHECK(NoticesOf("schedule").empty()); // asked for while it runs: it runs once more after, no turn is missed
		Core::Jobs::RunTaken(*Running, Problems);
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
			Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"method", "_fail"}, {"nextcall", Now().AddSeconds(-10)}}));
			Env.Commit();
		});
		CHECK_EQ(RunDue().first, 1);
		CHECK(Failed() == std::pair(int64_t(1), std::string("no luck today")));
		st_id Job = 0;
		AsSystem([&](FEnv& Env)
		{ Job = Base::Search(Env["ir.job"], FDomain{{"cron_id", ST_EQ, FValue::Ref(Action)}}).Id(); });
		Put(Job, "method_name", "_mark");
		MakeDue(Job);
		CHECK_EQ(RunDue().first, 1);
		CHECK(Failed() == std::pair(int64_t(0), std::string("no luck today")));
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
		CHECK_EQ(Core::Jobs::TakeNext(false)->Id, Other);
		CHECK_EQ(Core::Jobs::TakeNext(true)->Cron, Listening);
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
			Base::Write(Base::Search(Env["ir.job"], FDomain{{"listens", ST_EQ, true}}), Env.Vals({{"state", "waiting"}}));
			Env.Commit();
		});
		Server::FServer Server;
		Server.StartJobs(1, 1);
		const auto BothDone = [&]
		{
			bool bHeard = false;
			AsSystem([&](FEnv& Env)
			{ bHeard = Base::Search(Env["ir.job"], FDomain{{"listens", ST_EQ, true}}).Get("state").AsStr() == "done"; });
			return bHeard && Seen(Third)["state"] == "done";
		};
		CHECK(Becomes(BothDone));
	});
}

// How many jobs there are, of one state or all.
static int64_t JobsIn(const char* State = nullptr)
{
	int64_t Count = 0;
	AsSystem([&](FEnv& Env)
	{ Count = Base::SearchCount(Env["ir.job"], State ? FDomain{{"state", ST_EQ, State}} : FDomain()); });
	return Count;
}
// The scheduled action's time has come, half a minute ago.
static void ActionDue(st_id Action)
{
	AsSystem([&](FEnv& Env)
	{
		Base::Write(Env["ir.cron"].Browse({Action}), Env.Vals({{"nextcall", Now().AddSeconds(-30)}}));
		Env.Commit();
	});
}
// Somebody asks for the scheduled action to run now.
static void AskFor(st_id Action)
{
	AsSystem([&](FEnv& Env)
	{
		Base::RunAt(Env["ir.cron"].Browse({Action}), Now().AddSeconds(-1));
		Env.Commit();
	});
}
// Steps of a job that goes on for ten minutes, unless it is told to give up: longer than any wait for it on a busy computer,
// so a test that sees it end early sees that it was told (315).
static void TakeLong(const FEnv& Env)
{
	for (int Steps = 0; Steps < 6000; ++Steps)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		Base::NoteProgress(Env, 1, 2);
	}
}

static void ImportTests()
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
		CHECK_EQ(Notes().size(), size_t(0));
		CHECK(Seen(Id)["name"] == "Import into Notes");
		CHECK(RunDue() == std::pair(1, std::string()));
		CHECK(Seen(Id)["state"] == "done" && Seen(Id)["done_count"] == 1200 && Seen(Id)["total_count"] == 1200);
		const FJsonDoc Result = On(World.AsSal, "ir.job", "read", {{"ids", {Id}}, {"fields", {"result"}}}).Body["records"][0]["result"];
		CHECK_EQ(Result["created"], FJsonDoc(1199));
		CHECK_EQ(Result["failed"], FJsonDoc::array({700}));
		CHECK_EQ(Result["lines"], (FJsonDoc{{"heads", FJsonDoc::array({"Text", "Why"})}, {"rows", FJsonDoc::array({FJsonDoc::array({"bad", "because 700"})})}}));
		CHECK_EQ(Notes().size(), size_t(1199));
		const st_id Tried = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"one more", ""})}), "test").Body["job"];
		RunDue();
		CHECK(Seen(Tried)["state"] == "done" && Notes().size() == 1199);
		CHECK(On(World.AsSal, "ir.job", "read", {{"ids", {Tried}}, {"fields", {"result"}}}).Body["records"][0]["result"].contains("lines") == false);
	});
	Run("jobs: an import that clashes with somebody else's change is done again, and no line is said to have failed for it", []
	{
		const FJobWorld World;
		st_id Spoilt = 0, Note = 0;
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
			const st_id Job = On(World.AsSal, "tjob.note", "import", {{"fields", FJsonDoc::array({".id", "text"})}, {"rows", Rows}, {"mode", "good"}, {"later", "Import into Notes"}}).Body["job"];
			GBeforeWrite = [&](st_id Written)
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
			GBeforeWrite = nullptr;
			return Job;
		};
		int Tries = 0;
		const st_id Once = ImportClashing(1, Tries);
		CHECK_EQ(Tries, 2);
		CHECK(Seen(Once)["state"] == "done" && Seen(Once)["failures"] == 0);
		const FJsonDoc Result = On(World.AsSal, "ir.job", "read", {{"ids", {Once}}, {"fields", {"result"}}}).Body["records"][0]["result"];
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
			const st_id Job = On(World.AsSal, "tjob.note", "import", {{"fields", FJsonDoc::array({".id", "text"})}, {"rows", Rows}, {"mode", "good"}, {"later", "Import into Notes"}}).Body["job"];
			Written.clear();
			GBeforeWrite = [&, Most](st_id Id)
			{
				Written.push_back(Id);
				if (Id == Ids[1] && Written.size() <= 2 * Most)
				{
					AsSystem([&](FEnv& Other)
					{
						Base::Write(Other["tjob.note"].Browse({Id}), Other.Vals({{"text", Other.Hold("other " + std::to_string(Written.size()))}}));
						Other.Commit();
					});
				}
			};
			RunDue();
			GBeforeWrite = nullptr;
			return Job;
		};
		// Every time: both lines are written once at each of the three tries. Saved by themselves after the clash, they were written twice.
		const st_id Always = ImportClashing(100);
		CHECK(Written == std::vector<st_id>({Ids[0], Ids[1], Ids[0], Ids[1], Ids[0], Ids[1]}));
		CHECK(Seen(Always)["state"] == "waiting" && Seen(Always)["failures"] == 1);
		CHECK(Sorted(Notes()) == (FStrings{"one", "other 6"}));
		const st_id Job = ImportClashing(1);
		CHECK(Written == std::vector<st_id>({Ids[0], Ids[1], Ids[0], Ids[1]}));
		CHECK(Seen(Job)["state"] == "done" && Seen(Job)["takes"] == 1);
		CHECK(Notes() == (FStrings{"imported", "imported"}));
	});
	Run("jobs: a request's statement is stopped past limit_time_real; a background job's goes on as long as it needs", [=]
	{
		if (!OnPostgres())
		{
			return Skip("memory has no statement to stop");
		}
		const FJobWorld World;
		RunByHand(GOpened, "CREATE FUNCTION t_slow() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.5); RETURN NULL; END $$; "
		                   "CREATE TRIGGER t_slow BEFORE INSERT ON tjob_note FOR EACH STATEMENT EXECUTE FUNCTION t_slow()");
		const auto Make = [&]
		{ return On(World.AsSal, "tjob.note", "create", {{"values", {{"text", "slow"}}}}); };
		const std::shared_ptr<void> Restored(nullptr, [](void*)
		{ Server::GRequestSeconds = 120; });
		Server::GRequestSeconds = 1;
		const FRemote Stopped = Make();
		CHECK(Stopped.Status != 200 && Has(Stopped.Error(), "This took too long and was stopped"));
		CHECK_EQ(Notes().size(), size_t(0));
		Server::GRequestSeconds = 120; // asking for it is no slow statement: on a busy computer it may take its time
		const st_id Job = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"slow too", ""})})).Body["job"];
		Server::GRequestSeconds = 1;
		CHECK(RunDue() == std::pair(1, std::string()));
		CHECK(Seen(Job)["state"] == "done" && Notes().size() == 1);
		Server::GRequestSeconds = 0;
		CHECK_EQ(Make().Status, 200);
		Server::GRequestSeconds = 120;
		CHECK_EQ(Make().Status, 200);
		CHECK_EQ(Notes().size(), size_t(3));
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
		const st_id Taken = Import(World.AsSal, FJsonDoc::array({FJsonDoc::array({"no longer hers", ""})})).Body["job"];
		AsSystem([&](FEnv& Env)
		{
			const st_id Role = Env.Ref("base.group_allow_import").Id();
			Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_REMOVE)}}));
			Env.Commit();
		});
		RunDue();
		CHECK(Seen(Taken)["state"] != "done" && Notes().empty());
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
		{ Made = Base::Search(Env["tjob.note"], FDomain{{"text", ST_EQ, "in the south"}}).Related("company_id").Id(); });
		CHECK_EQ(Made, South);
	});
	Run("jobs: an agent's work is never left to run on after it", []
	{
		const FJobWorld World;
		Core::Auth::FWho Who;
		Who.Uid = World.Sal;
		Who.Agent = std::make_shared<Core::FAgentLimits>();
		Server::FRequest ClientRequest(Who);
		Core::FModelClass* const NoteModel = ClientRequest.Env()->ModelRegistry->Get(Core::FindPermanentName("tjob.note"));
		bool bRefused = false;
		try
		{
			Server::KeepForLater(ClientRequest, NoteModel, "/import", "Import into Notes", FJsonDoc::object());
		}
		catch (const Server::FProblem& Problem)
		{
			bRefused = Problem.Status == 403;
		}
		CHECK(bRefused && JobsIn() == 0);
	});
}

static void ThreadTests()
{
	using FClock = std::chrono::steady_clock;
	Run("jobs: the threads plan what is due every so often, and at once what somebody asked for", []
	{
		const FJobWorld World;
		const st_id Due = MakeAction(), Asked = MakeAction();
		ActionDue(Due);
		{
			Server::FServer Server;
			Server.StartJobs(1, 3600);
			std::this_thread::sleep_for(std::chrono::milliseconds(1500));
			CHECK_EQ(JobsIn(), int64_t(0)); // due, but what is due is planned once an hour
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
		const st_id First = MakeAction(), Second = MakeAction();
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
		CHECK(Made.size() == 2 && Made[1] - Started >= 2 * Every * 1'000'000);
	});
	Run("jobs: a change of the apps does not wait for a long one, which starts over after it", []
	{
		const FJobWorld World;
		std::atomic<int> Runs{0};
		GInside = [&](const FEnv& Env)
		{
			if (++Runs == 1)
			{
				TakeLong(Env);
			}
		};
		const st_id Id = Start(World, "_mark");
		Server::FServer Server;
		Server.StartJobs(1, 1);
		CHECK(Becomes([&]
		{ return Runs.load() == 1; }));
		Server::SetGatePatience(300'000); // far less than the job's ten minutes, and more than a busy computer takes
		bool bAlone = false;
		try
		{
			const Server::FAlone Change;
			bAlone = true;
		}
		catch (const Server::FProblem&)
		{ // the job kept it waiting
		}
		Server::SetGatePatience(Server::GatePatience);
		CHECK(bAlone);
		CHECK(Becomes([&]
		{ return Seen(Id)["state"] == "done"; }));
		CHECK(Runs.load() == 2 && Seen(Id)["failures"] == 0);
		Server.Stop();
	});
	Run("jobs: on the threads one says how far it is while it runs, and stops when it is asked to", []
	{
		const FJobWorld World;
		GInside = TakeLong;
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
		GInside = [&](const FEnv& Env)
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
			CHECK(Becomes([&]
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
		std::ostringstream Log;
		std::streambuf* const Usual = std::cerr.rdbuf(Log.rdbuf());
		Server::TryJob([](std::string&) {});
		Server::TryJob([](std::string& Problems)
		{ Problems = "a job said so"; });
		Server::TryJob([](std::string&)
		{ throw FError("a job threw"); });
		std::cerr.rdbuf(Usual);
		CHECK_EQ(Log.str(), std::string("[strata error] a job said so\n[strata error] a job threw\n"));
	});
}

static const FArea GArea("jobs", {&AppBelowMail, &AppTjob}, []
{
	RunningTests();
	SeeingTests();
	ScheduledTests();
	RhythmTests();
	AskedTests();
	ImportTests();
	ThreadTests();
});

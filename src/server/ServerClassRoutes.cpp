// Calls the routes of apps that change the classes of the database (ServerClassRoutes.h).
#include "server/ServerClassRoutes.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "jobs/Jobs.h"
#include "live/ChangeLog.h"
#include "mounting/ClassesChange.h"
#include "mounting/ClassesTries.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "server/Gate.h"
#include "server/SenderCounts.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <Strata/Server.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Server
{
	namespace
	{
		// One call of such a route: its two functions, each called in the request that is there as its turn comes, and what the
		// app answered last.
		class FClassCall
		{
		public:
			FClassCall(const FClassRoute& InFound, const std::string& InPath, const std::string& InBody, const FHeaders& InHeaders) noexcept
				: Found(InFound), Path(InPath), Body(InBody), Headers(InHeaders)
			{
			}
			// Whoever has the classes changed, as far as it is the same for a request and a job. `MayThey` throws where they may
			// not (any more). This is there for as long as what it gives is used.
			Core::FClassesAsker Asker(const Core::Auth::FWho& Who, const std::function<void(FRequest&)>& MayThey)
			{
				Core::FClassesAsker Out;
				Out.App = Found.App;
				Out.InTheirName = [this, Who, MayThey](const std::function<void(Core::FEnv&)>& Work)
				{
					FRequest Request(Who);
					Current = &Request;
					MayThey(Request);
					Work(*Request.Env());
				};
				Out.Before = [this](Core::FEnv& /*Env*/)
				{ return Calls(RequirePointed(Found.Route).FunctionPointer); };
				Out.After = [this](Core::FEnv& Env)
				{
					bool bKeep = true;
					RequirePointed(Current).WorkIn(Env, [&]
					{
						const st_route_fn After = RequirePointed(Found.Route).After;
						bKeep = After == nullptr || Calls(After);
					});
					return bKeep;
				};
				return Out;
			}
			// Throws where the app went or was changed since the route was looked for: asked once nobody else is inside the gate.
			void RequireSameRoute() const
			{
				const FClassRoute Now = FindClassRoute(Path);
				if (Now.Route != Found.Route || Now.App != Found.App)
				{
					throw Core::FClassesBusy("the app was changed a moment ago, so nothing was changed: try again");
				}
			}
			[[nodiscard]] const FReply& Said() const noexcept
			{
				return Answer;
			}

		private:
			// Whether what it did is to be kept.
			bool Calls(st_route_fn Function)
			{
				bool bKeep = false;
				const FRequest& Request = RequirePointed(Current);
				Answer = CallRoute({.Function = Function, .Access = ST_ROUTE_USER}, Request.Env()->Raw(), "POST", Path, Body, Headers, [&]
				{
					Request.AskBeforeLosingAccess();
					bKeep = true;
				});
				return bKeep;
			}

			const FClassRoute& Found;
			const std::string& Path;
			const std::string& Body;
			const FHeaders& Headers;
			FRequest* Current = nullptr; // the last that was made: there for as long as either function is called
			FReply Answer{};
		};

		// Has the classes changed by whoever is inside the gate, or outside as a job of a program without a server is: alone, in
		// `Most` at the latest, and inside again on every way out.
		// review: that whoever calls holds nothing another request could wait for: no environment, no transaction. Its turn among
		// the requests of its person it keeps, as every change of apps does
		bool ChangeAlone(const FClassCall& Call, const Core::FClassesAsker& Asker, std::chrono::milliseconds Most)
		{
			Core::FClassesTry Try; // it goes last, and is noted then where the change never began
			const FInside::FAway Away;
			const Core::FWholeWork Own; // other classes are met here and said here: whoever asked would only be told that somebody tried a moment ago
			const Core::FWorkMeasure::FSooner Ends(Most, "the models of a database are changed in a minute at the most, or in ten by a background job");
			std::optional<FAlone> Alone;
			try
			{
				Alone.emplace(Gate(), Core::FWorkMeasure::AtMost(std::chrono::milliseconds(Core::ClassesChangeLimits().Patience)));
			}
			catch (const FProblem& Busy)
			{
				throw Core::FClassesBusy(Busy.what());
			}
			Call.RequireSameRoute();
			return Core::ChangeClasses(Asker, Try);
		}

		void SayInLog(st_id User, const FClassRoute& Found)
		{
			Live::Changes().NoteSaver(User);
			std::cerr << "strata server: user " << User << ": the models of the database changed, through app '" << Found.App << "'\n";
		}

		int64_t WaitOf(const FRequest& Request)
		{
			return Core::SecondsToNextTry(Request.Env()->Store());
		}

		// Asked again wherever time has passed: of whoever may not any more, and of whoever comes too soon after another.
		void RequireStillMay(const FRequest& Request)
		{
			if (!IsAdministrator())
			{
				throw FAccessError("only an administrator has the models of the database changed");
			}
			if (WaitOf(Request) > 0)
			{
				throw Core::FClassesBusy("somebody else tried to change the models a moment ago, so nothing was changed: try again in a moment");
			}
		}
	} // namespace

	std::optional<FReply> AnswerClassRoute(const Core::Auth::FWho& Who, const FClassRoute& Found, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		if (Method != "POST" || Found.Route == nullptr) // untested (the route): looked for a moment before, inside the same gate
		{
			return std::nullopt;
		}
		{
			const FRequest Request(Who);
			if (!IsAdministrator())
			{
				return std::nullopt;
			}
			if (const int64_t Wait = WaitOf(Request))
			{
				return TooOften("the models of the database were changed a moment ago, or often in the last hour", Wait);
			}
		}
		FClassCall Call(Found, Path, Body, In);
		Core::FClassesAsker Asker = Call.Asker(Who, RequireStillMay);
		Asker.MostValues = Core::ClassesChangeLimits().ValuesOfRequest;
		const std::shared_ptr<Core::FRegistry> OfCode = Core::ClassesOfCode();
		bool bKeep = false;
		try
		{
			Asker.InTheirName([&](Core::FEnv& Env)
			{ bKeep = Core::RehearseClasses(Env, OfCode, Asker); });
			bKeep = bKeep && ChangeAlone(Call, Asker, std::chrono::milliseconds(Core::ClassesChangeLimits().TimeOfRequest));
		}
		catch (const Core::FClassesBusy& Busy)
		{
			return ComeAgain(Busy.what());
		}
		if (bKeep)
		{
			SayInLog(Who.Uid, Found);
		}
		return Call.Said();
	}

	namespace
	{
		// What a route refused a job with, for whoever reads why it failed.
		std::string WordsOf(const FReply& Answer)
		{
			// not fuzzed: an app of this server wrote it
			const FJson Said = FJson::parse(Answer.Body, nullptr, false);
			const FJson Words = Said.is_object() ? Said.value("error", FJson()) : FJson();
			const FJson Message = Words.is_object() ? Words.value("message", FJson()) : Words;
			return Message.is_string() ? Message.get<std::string>() : "the app refused it with the status " + std::to_string(Answer.Status);
		}

		// Does `Work` in the language the job was planned in.
		bool InItsLanguage(const Core::Jobs::FTaken& Job, Core::FEnv& Env, const std::function<bool(Core::FEnv&)>& Work)
		{
			const Strata::FEnv Here(Env.Raw());
			const FContextScope Lang = Here.WithContext({{"lang", Job.Lang.empty() ? FValue() : FValue(Here.Hold(Job.Lang))}});
			return Work(Env);
		}

		// The change as a job makes it. Throws where it was not made: FNoUse, where another try would end the same.
		void ChangeOrSayWhy(const FClassCall& Call, const Core::FClassesAsker& Asker)
		{
			try
			{
				if (ChangeAlone(Call, Asker, std::chrono::milliseconds(Core::ClassesChangeLimits().TimeOfJob)))
				{
					return;
				}
			}
			catch (const Core::FClassesBusy&)
			{
				Core::Jobs::NoteProgress(0, 0); // where somebody stopped it meanwhile it is not tried again
				throw;
			}
			catch (const Core::FClassesRefused& Refused)
			{
				throw Core::Jobs::FNoUse(Refused.what());
			}
			catch (const FProblem& Refused) // nobody is there to be asked, as whether they want to lose their own rights
			{
				throw Core::Jobs::FNoUse(Refused.what());
			}
			const int Status = Call.Said().Status;
			const std::string Why = WordsOf(Call.Said());
			if (Status >= 400 && Status < 500)
			{
				throw Core::Jobs::FNoUse(Why);
			}
			throw FError(Why);
		}
	} // namespace

	// review: the thread that says that the running jobs live waits for its share of the classes while they are held alone here, as
	// does every server that would take this job for lost; whoever does so after a failure finds it as it was, as nothing was saved
	void ChangeClassesAsJob(const Core::Jobs::FTaken& Job)
	{
		const FJson Given = ReadBody(Job.Given, true); // written by this server's own (ClassesLater.cpp)
		const std::string Asked = Given.value("path", "");
		const size_t Query = Asked.find('?');
		const std::string Path = Asked.substr(0, Query);
		const std::string Body = Given.value("body", "");
		const FHeaders Headers{{QueryString, Query == std::string::npos ? "" : Asked.substr(Query + 1)}};
		const FClassRoute Found = FindClassRoute(Path);
		if (Found.Route == nullptr)
		{
			throw Core::Jobs::FNoUse("no app has a route that changes the models at '" + NameForMessage(Path) + "'");
		}
		Core::Jobs::GoOnThroughInterrupts(); // the others end for this very change, and this one is not to wait for itself
		Core::Auth::FWho Who;
		Who.Uid = Job.User;
		Who.Companies = Job.Companies;
		Who.bKey = Job.Companies.empty(); // planned with a key, which works in all of the person's companies and names none
		FClassCall Call(Found, Path, Body, Headers);
		Core::FClassesAsker Asker = Call.Asker(Who, [](const FRequest& Request)
		{
			if (!IsAdministrator())
			{
				throw Core::Jobs::FNoUse("whoever planned this is no administrator any more");
			}
			RequireStillMay(Request);
			Core::Jobs::NoteProgress(0, 0); // nothing is written yet, and nobody can stop it from here on: who did while it waited is heard
		});
		Asker.Before = [&Job, Before = Asker.Before](Core::FEnv& Env)
		{ return InItsLanguage(Job, Env, Before); };
		Asker.After = [&Job, After = Asker.After](Core::FEnv& Env)
		{
			const bool bKeep = InItsLanguage(Job, Env, After);
			if (bKeep)
			{
				Core::Jobs::WriteDone(Job, Env, "");
			}
			return bKeep;
		};
		ChangeOrSayWhy(Call, Asker);
		SayInLog(Job.User, Found);
	}
} // namespace Strata::Server

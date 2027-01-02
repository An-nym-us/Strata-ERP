// One request to the remote interface: its environment, and what it may see (ServerRequest.h).
#include "server/ServerRequest.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "basics/WorkMeasure.h"
#include "jobs/Jobs.h"
#include "live/ChangeLog.h"
#include "login/Auth.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Environment.h"
#include "server/DeprecatedUse.h"
#include "server/LongAnswer.h"
#include "server/ServerReply.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"
#include <Strata/Server.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	constinit std::atomic<int> GRequestSeconds{120};

	thread_local Core::FEnv* FRequest::Asking = nullptr;

	FRequest::FRequest(const Core::Auth::FWho& Who, bool bOnlyReads)
		: Handle(Host::NewEnvAs(Who.Uid)), OwnEnv(Owner(Handle.get())), bAtReader(bOnlyReads)
	{
		if (bOnlyReads)
		{
			OwnEnv->Transaction.OnlyRead();
		}
		OwnEnv->Who.Agent = Who.Agent;
		if (!Who.bKey)
		{ // a session works in the companies it kept, or in the user's own until it chooses; a key in all of the user's
			Core::WorkIn(OwnEnv, Who.Companies, true);
		}
		LimitToRequestTime(OwnEnv);
		RightsAtStart = Core::RightsOverAccess(OwnEnv);
		Asking = OwnEnv; // last: if the above throws, the destructor does not run to take it back
	}

	void FRequest::LimitAsJob()
	{
		OwnEnv->Transaction.LimitTime(NumberAs<int>(Core::Jobs::WorkLimit().count()));
	}

	void LimitToRequestTime(Core::FEnv* Env)
	{
		if (const int Seconds = GRequestSeconds.load(); Seconds > 0)
		{
			Env->Transaction.LimitTime(Seconds * 1000);
		}
	}

	void LimitRequestTime(int Seconds) noexcept
	{
		GRequestSeconds = Seconds;
	}

	FRequest::~FRequest()
	{
		Core::WithoutThrowing("forgetting the last digest", Core::Crypto::ForgetLastDigest);
		Asking = nullptr; // untested: requests are not made inside one another, and nothing asks outside one; it only leaves no pointer behind
	}

	FRecordset FRequest::All(FModelClass* Model) const
	{
		return FRecordset(OwnEnv->Raw(), st_rs{.cache = &OwnEnv->Cache(Model)->Abi, .rows = nullptr, .n = 0, .reserved = 0});
	}

	const std::string& FRequest::DisplayName(FModelClass* Model, st_id Id)
	{
		auto [FoundEntry, Fresh] = Names.try_emplace({Model, Id});
		if (Fresh) // untested (always so): it only saves asking for the same name twice
		{
			try
			{
				// access: the name of a linked record is shown also when the record itself is out of the
				// user's reach (Odoo reads it under sudo too): a link is not left as a bare number.
				FoundEntry->second = std::string(Base::DisplayName(FRecordset(OwnEnv->Raw(), Browse(OwnEnv, OwnEnv->Cache(Model), &Id, 1)).Sudo()));
			}
			catch (const FMissingError&)
			{ // the record is gone: the link is shown without a name
				FoundEntry->second.clear();
			}
			catch (const FError&)
			{ // the name could not be made, which keeps nobody from the rest
				Core::TellInLog("making the name of a record");
			}
		}
		return FoundEntry->second;
	}

	void FRequest::KnowNames(FModelClass* Model, const std::vector<st_id>& Ids)
	{
		std::vector<st_id> Unknown;
		for (const st_id Id : Ids)
		{
			if (!Names.contains({Model, Id}))
			{
				Unknown.push_back(Id);
			}
		}
		if (Unknown.empty())
		{
			return;
		}
		// One recordset: the first name read loads the names of all of them. access: under sudo, as DisplayName
		const FRecordset Records = FRecordset(OwnEnv->Raw(), Browse(OwnEnv, OwnEnv->Cache(Model), Unknown.data(), NumberAs<uint32_t>(Unknown.size()))).Sudo();
		size_t Length = 0;
		for (uint32_t Index = 0; Index < Records.Num() && Length < TextPerPiece; ++Index) // the others are asked for one by one (DisplayName)
		{
			try
			{
				const std::string_view Name = Base::DisplayName(Records[Index]);
				Length += Name.size();
				Names[{Model, Unknown.at(Index)}] = std::string(Name);
			}
			catch (const FError&)
			{          // untested: a record gone since its group was counted; DisplayName asks for it alone
				break; // untested: as above
			}
		}
	}

	// review: while the work is done elsewhere, every question of what the person may see is asked of that environment, which has
	// the same person, companies, agent and context; and the request has its own again however the work ends.
	void FRequest::WorkIn(Core::FEnv& Other, const std::function<void()>& Work)
	{
		struct FMoved
		{
			FRequest& Request;
			Core::FEnv* const Before;
			FNames NamesBefore;
			FMoved(FRequest& InRequest, Core::FEnv* To)
				: Request(InRequest), Before(std::exchange(InRequest.OwnEnv, To)), NamesBefore(std::exchange(InRequest.Names, {}))
			{
				Asking = To;
			}
			~FMoved()
			{
				Request.Names = std::move(NamesBefore);
				Request.OwnEnv = Asking = Before;
			}
			FMoved(const FMoved&) = delete;
			FMoved& operator=(const FMoved&) = delete;
			FMoved(FMoved&&) = delete;
			FMoved& operator=(FMoved&&) = delete;
		} const Moved(*this, &Other);
		Work();
	}

	void FRequest::WorkBeside(const std::function<void()>& Work)
	{
		Core::FEnv Other(OwnEnv->OwningDatabase, OwnEnv->ModelRegistry);
		Core::WorkInTransactionOf(*OwnEnv, Other, [&]
		{ WorkIn(Other, Work); });
		for (const auto& Cache : Other.Caches)
		{
			if (Cache)
			{
				NoteManyRead(Cache->ModelClass);
			}
		}
	}

	std::vector<st_id>& FRequest::NewIds()
	{
		return Lists.emplace_back();
	}

	std::vector<st_value>& FRequest::NewValues()
	{
		return ValueLists.emplace_back();
	}

	FDomain& FRequest::NewDomain()
	{
		return Domains.emplace_back();
	}

	const st_domain* FRequest::Keep(const st_domain& Domain)
	{
		return &RawDomains.emplace_back(Domain);
	}

	std::string FRequest::LosingOwnAccess()
	{
		return NSLOCTEXT("Access", "LosesOwnAccess", "After this you can no longer change roles and access yourself: a role of yours forbids it. Save anyway only if someone else can undo it.").ToString();
	}

	void FRequest::AskBeforeLosingAccess() const
	{
		// The rights are asked again of the access as this transaction changed it; whoever changed none keeps them.
		if (OwnEnv->Access.IsWritten() && !bMayLoseOwnAccess && (Core::RightsOverAccess(OwnEnv) & RightsAtStart) != RightsAtStart)
		{
			throw FProblem(409, LosingOwnAccess(), "LosesOwnAccess");
		}
	}

	void FRequest::KeepChanges()
	{
		AskBeforeLosingAccess();
		try
		{
			OwnEnv->Commit();
		}
		catch (const FFault&)
		{ // the database or a bug in an app, not a refusal: for the operator, and the person is told no more than that it failed
			throw;
		}
		catch (const FError& Exception)
		{
			if (Core::IsNoConnection(Exception) || Core::IsOtherClasses(Exception.what()))
			{ // no refusal either: the same may be asked again
				throw;
			}
			RefuseRequest(409, Exception.what());
		}
		if (OwnEnv->ChangeCount() != 0) // what batches changed, or an app kept by itself, the log hears of (FAfterCommit::TellScreens)
		{
			Live::Changes().NoteSaver(OwnEnv->Who.Uid);
		}
	}

	[[noreturn]] void FRequest::ThrowPendingError()
	{
		OwnEnv->Rethrow();
	}

	namespace
	{
		std::atomic<int64_t> DoneOnMain{0};

		// Whether what is being caught says that the server itself stopped the work: nobody waits for a long answer any more, or a
		// change of the apps does (StopWhenInVain in LongAnswer.cpp), or a statement took all the time a request has for one.
		bool IsStopped()
		{
			try
			{
				throw;
			}
			catch (const FProblem& Refusal)
			{
				return Refusal.Kind() == "busy";
			}
			catch (const FError& Refusal)
			{
				return Refusal.what() == Core::RefusalWords("57014");
			}
			catch (...)
			{
				return false;
			}
		}

		// Does `Work` at a database that is only read from. False: something went wrong, whatever it was, and nothing of it is left:
		// an answer leaves the server only once all of it is made. What the server itself stopped is thrown, and so is the end of
		// the time of the whole request.
		// review: that whatever an app's method makes of a refusal there comes out as one at the latest when the work is kept (IStore::Commit)
		bool IsDoneByReader(const Core::Auth::FWho& Who, const std::function<void(FRequest&)>& Work)
		{
			const size_t AnsweredBefore = Core::FWorkMeasure::Answer();
			try
			{
				FRequest ClientRequest(Who, true);
				Work(ClientRequest);
				return true;
			}
			catch (...)
			{
				if (IsStopped())
				{
					throw;
				}
			}
			Core::FWorkMeasure::CheckTime();
			Core::FWorkMeasure::AnswerIs(AnsweredBefore);
			++DoneOnMain;
			return false;
		}

		// Whether what is being caught says that nothing was done, and that the same may be asked again.
		bool SaysToAskAgain()
		{
			const auto Says = [](std::string_view Words)
			{ return Core::IsClash(Words) || Words == Core::NoTurnCame || Words == Core::NoMemoryNow; };
			try
			{
				throw;
			}
			catch (const FProblem& Refusal)
			{
				return Refusal.Kind() == "busy" || Says(Refusal.what());
			}
			catch (const Core::FMemoryRefused&)
			{
				return true;
			}
			catch (const FError& Refusal)
			{
				return Says(Refusal.what()) || Core::IsNoConnection(Refusal);
			}
			catch (...)
			{
				return false;
			}
		}
	} // namespace

	void WorkInRequest(const Core::Auth::FWho& Who, bool bOnlyReads, const std::function<void(FRequest&)>& Work)
	{
		// A program with a key keeps no cookie that says what it saved at another server: it is always answered by the main one.
		if (bOnlyReads && !Who.bKey && Core::TheRuntime().OwningDatabase().Connections.HasReaders() && !Who.bJustSaved && !Live::Changes().HasJustSaved(Who.Uid) && IsDoneByReader(Who, Work))
		{
			return;
		}
		FRequest ClientRequest(Who);
		NeverKeepTwice(RequirePointed(ClientRequest.Env()), [&]
		{ Work(ClientRequest); });
	}

	void NeverKeepTwice(const Core::FEnv& Env, const std::function<void()>& Work)
	{
		try
		{
			Work();
		}
		catch (...)
		{
			if (Env.bHasKept && SaysToAskAgain())
			{ // done again from the start, what an app kept in the middle of it would be there twice
				throw FProblem(500, "a part of this was done and kept before the rest was stopped: look at what is there before you ask for it again", "connection_lost");
			}
			throw;
		}
	}

	int64_t TimesDoneOnMain() noexcept
	{
		return DoneOnMain;
	}

	FSpoken::FSpoken(const FJson& In)
	{
		const auto Context = In.find("context");
		if (Context != In.end() && Context->is_object())
		{
			const auto Lang = Context->find("lang");
			if (Lang != Context->end() && Lang->is_string())
			{
				Core::SetLanguage(Lang->get<std::string>());
			}
		}
	}

	FSpoken::~FSpoken()
	{
		Core::GLang = Before;
	}

	bool IsAdministrator()
	{
		Core::FEnv* const Asking = FRequest::AskingEnv();
		return (Asking != nullptr) && !Asking->Who.Agent && Core::HoldsNamed(Asking, {"base.group_system"});
	}

	FModelClass* FindModel(const FRequest& ClientRequest, const std::string& Name)
	{
		const st_name NameId = FindPermanentName(Name);
		FModelClass* Model = (NameId != 0U) ? ClientRequest.Env()->ModelRegistry->Get(NameId) : nullptr;
		if ((Model == nullptr) || !Core::KnowsModel(ClientRequest.Env(), Model))
		{ // a model the user is allowed nothing on is answered as one that does not exist
			RefuseRequest(404, "there is no model '" + NameForMessage(Name) + "'");
		}
		NoteUse("model", Name);
		return Model;
	}

	bool IsVisibleToUser(const FModelClass* Model, const Core::FField& Field)
	{
		return Core::FieldShown(FRequest::AskingEnv(), Model, Field);
	}

	const Core::FField& FieldOf(const FModelClass* Model, std::string_view Name)
	{
		const Core::FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Name));
		if ((Field == nullptr) || !IsVisibleToUser(Model, *Field))
		{ // every name a request gives comes through here: a secret field (a password, a key, a
			// token's hash) and one kept for other roles are answered as a field that does not exist
			RefuseRequest(400, Core::NoSuchField(Model, NameForMessage(Name)));
		}
		NoteUse("field", Model->NameText + "." + std::string(Name));
		return *Field;
	}

	FModelClass* TargetOf(const FRequest& ClientRequest, const Core::FField& Field)
	{
		if (Field.LinkedModel != nullptr)
		{
			return Field.LinkedModel;
		}
		return (Field.Comodel != 0U) ? ClientRequest.Env()->ModelRegistry->Get(Field.Comodel) : nullptr;
	}

} // namespace Strata::Server

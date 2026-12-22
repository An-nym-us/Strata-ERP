// One request to the remote interface: whose it is, the environment it works in, and which models and fields are there
// for the person asking.
#pragma once
#include "Strata/Host.h"
#include "access/Access.h"
#include "basics/Texts.h"
#include "login/Auth.h"
#include "records/Environment.h"
#include "server/ServerReply.h"

#include <Strata/Sdk.h>

#include <atomic>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	using namespace Strata::Core;

	// LimitRequestTime's seconds (Strata/Server.h); background jobs have none (FRequest::LiftTimeLimit).
	inline std::atomic<int> GRequestSeconds{120};
	// A statement of `Env` that takes longer than GRequestSeconds is stopped: a request's, signed in or a stranger's.
	void LimitToRequestTime(Core::FEnv* Env);

	// A request's environment is its user's: there is no way to make one without saying who
	// it is for, and none for the system (Host::NewEnvAs refuses user 1 and no one).
	class FRequest
	{
	public:
		explicit FRequest(const Core::Auth::FWho& Who);
		// The work of a background job, which takes as long as it needs: what is long is sent there for that.
		void LiftTimeLimit()
		{
			OwnEnv->Transaction.LimitTime(0);
		}
		~FRequest();
		FRequest(const FRequest&) = delete;
		FRequest& operator=(const FRequest&) = delete;

		Core::FEnv* Env() const
		{
			return OwnEnv;
		}
		// The environment of the request this thread is answering, or none: what tells whether a model or a
		// field is there for the person asking (Core::KnowsModel, Core::FieldShown).
		static Core::FEnv* AskingEnv()
		{
			return Asking;
		}
		// No records of a model yet: what a search, a create or a method of all of them starts from.
		FRecordset All(FModelClass* Model) const;
		// What a record is called, also one that is out of the user's reach. Asked of the storage once.
		const std::string& DisplayName(FModelClass* Model, st_id Id);
		// Looks up the names of many records of a model at once, for DisplayName to find: the groups of a list can be thousands,
		// and one question each took a second for every two thousand of them.
		void KnowNames(FModelClass* Model, const std::vector<st_id>& Ids);

		// Room for what values and domains only point at; it lasts as long as the request.
		std::vector<st_id>& NewIds();
		FDomain& NewDomain();
		const st_domain* Keep(const st_domain& Domain);

		// Nothing a request did is kept unless this succeeds. A change that takes from the user a right over access they had
		// (Core::RightsOverAccess) is refused, so that they are asked first, unless they said to save it anyway.
		void KeepChanges();
		// What the person is told before such a save.
		static std::string LosingOwnAccess();
		// {"context": {"lose_own_access": true}}: the person was asked and saves anyway.
		void LetLoseOwnAccess()
		{
			bMayLoseOwnAccess = true;
		}
		// Throws what went wrong in the environment, where a call through the interface only said that something did.
		[[noreturn]] void ThrowPendingError();

		// For as long as this lives the values given are a form still being filled in: all it holds, nothing to save.
		class FFillingIn
		{
		public:
			explicit FFillingIn(FRequest& InRequest)
				: Request(InRequest)
			{
				Request.bForm = true;
			}
			~FFillingIn()
			{
				Request.bForm = false; // a batch goes on with the same request
			}
			FFillingIn(const FFillingIn&) = delete;
			FFillingIn& operator=(const FFillingIn&) = delete;

		private:
			FRequest& Request;
		};
		bool IsForm() const
		{
			return bForm;
		}

	private:
		static thread_local Core::FEnv* Asking;

		Core::FRequestNamesScope RequestNames; // what the request names that no code knows; before all that may hold such a name
		Host::FEnvPtr Handle;
		Core::FEnv* OwnEnv;
		bool bForm = false;
		uint8_t RightsAtStart = 0; // over access (Core::RightsOverAccess), before anything was changed
		bool bMayLoseOwnAccess = false;
		std::deque<std::vector<st_id>> Lists;
		std::deque<FDomain> Domains;
		std::deque<st_domain> RawDomains;
		std::map<std::pair<const FModelClass*, st_id>, std::string> Names; // display names looked up so far
	};

	// The language a request asks for with {"context": {"lang": "fr"}}, for the routes that are not about one model.
	class FSpoken
	{
	public:
		explicit FSpoken(const FJson& In);
		~FSpoken();
		FSpoken(const FSpoken&) = delete;
		FSpoken& operator=(const FSpoken&) = delete;

	private:
		const std::string Before = Core::GLang;
	};

	// Whether the person asking administers the database (Settings). Only they are told which apps
	// there are, and which app gave a field or a method.
	bool IsAdministrator();

	FModelClass* FindModel(const FRequest& ClientRequest, const std::string& Name);

	// Whether the field is there for the person asking: not a secret one, and not one kept for
	// roles they hold none of. Asked within a request alone.
	bool IsVisibleToUser(const FModelClass* Model, const Core::FField& Field);

	const Core::FField& FieldOf(const FModelClass* Model, std::string_view Name);

	// The model a field's records are of; none when it links to nothing.
	FModelClass* TargetOf(const FRequest& ClientRequest, const Core::FField& Field);
} // namespace Strata::Server

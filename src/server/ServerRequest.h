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
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	using namespace Strata::Core;

	// LimitRequestTime's seconds (Strata/Server.h); background jobs have their own (FRequest::LimitAsJob).
	extern std::atomic<int> GRequestSeconds;
	// A statement of `Env` that takes longer than GRequestSeconds is stopped: a request's, signed in or a stranger's.
	void LimitToRequestTime(Core::FEnv* Env);

	// A request's environment is its user's: there is no way to make one without saying who
	// it is for, and none for the system (Host::NewEnvAs refuses user 1 and no one).
	class FRequest
	{
	public:
		// `bOnlyReads`: asked of a database that is only read from where there is one. WorkInRequest() alone says so.
		explicit FRequest(const Core::Auth::FWho& Who, bool bOnlyReads = false);
		// The work of a background job, where what is long is sent: only the limit on jobs counts (Jobs::LimitWork).
		void LimitAsJob();
		~FRequest();
		FRequest(const FRequest&) = delete;
		FRequest& operator=(const FRequest&) = delete;
		FRequest(FRequest&&) = delete;
		FRequest& operator=(FRequest&&) = delete;

		[[nodiscard]] Core::FEnv* Env() const noexcept
		{
			return OwnEnv;
		}
		// Whether it is asked of a database that is only read from, which may not have what was saved a moment ago.
		[[nodiscard]] bool IsAtReader() const noexcept
		{
			return bAtReader;
		}
		// The environment of the request this thread is answering, or none: what tells whether a model or a
		// field is there for the person asking (Core::KnowsModel, Core::FieldShown).
		static Core::FEnv* AskingEnv() noexcept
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
		std::vector<st_value>& NewValues();
		FDomain& NewDomain();
		const st_domain* Keep(const st_domain& Domain);

		// Does `Work` in an environment beside the request's own, which it takes the place of meanwhile: for the same person, in
		// the same transaction. What it held of records is gone afterwards, so work done a piece at a time holds one piece.
		void WorkBeside(const std::function<void()>& Work);
		// Does `Work` in `Other` in place of the request's own, whose transaction it was lent already and for whose person it is: the
		// same person's work with other classes.
		void WorkIn(Core::FEnv& Other, const std::function<void()>& Work);
		// Models of which the answer was made from more records than the request's environment holds: those read beside it, and
		// those only their ids were wanted of.
		void NoteManyRead(const FModelClass* Model)
		{
			ManyRead.insert(Model->NameText);
		}
		[[nodiscard]] const std::set<std::string>& ModelsOfManyRead() const noexcept
		{
			return ManyRead;
		}

		// How many commands ([4, id] and the like) the lists of this request give, with `More`, each once for every record they
		// are carried out for (ServerInput.cpp says how many it may).
		size_t CountCommands(size_t More) noexcept
		{
			return Commands += More * ValuesFor;
		}
		// The same for records named in a list, all of which one record links to in one go.
		size_t CountLinks(size_t More) noexcept
		{
			return Links += More * ValuesFor;
		}
		[[nodiscard]] size_t ReadsValuesFor() const noexcept
		{
			return ValuesFor;
		}

		// For as long as this lives the values read are for so many records, all of them for each. For 0, their commands are not
		// counted: an import makes them of the rows of its file, and there are no more of them than it has rows.
		class FReadingFor
		{
		public:
			FReadingFor(FRequest& InRequest, size_t Many) noexcept
				: Request(InRequest), Before(std::exchange(InRequest.ValuesFor, Many))
			{
			}
			~FReadingFor()
			{
				Request.ValuesFor = Before; // a batch goes on with the same request
			}
			FReadingFor(const FReadingFor&) = delete;
			FReadingFor& operator=(const FReadingFor&) = delete;
			FReadingFor(FReadingFor&&) = delete;
			FReadingFor& operator=(FReadingFor&&) = delete;

		private:
			FRequest& Request;
			size_t Before;
		};

		// Nothing a request did is kept unless this succeeds. A change that takes from the user a right over access they had
		// (Core::RightsOverAccess) is refused, so that they are asked first, unless they said to save it anyway.
		void KeepChanges();
		// The first half of it, for work whose changes are kept elsewhere (a background job's end keeps them).
		void AskBeforeLosingAccess() const;
		// What the person is told before such a save.
		static std::string LosingOwnAccess();
		// {"context": {"lose_own_access": true}}: the person was asked and saves anyway.
		void LetLoseOwnAccess() noexcept
		{
			bMayLoseOwnAccess = true;
		}
		// Throws what went wrong in the environment, where a call through the interface only said that something did.
		[[noreturn]] void ThrowPendingError();

		// For as long as this lives the values given are a form still being filled in: all it holds, nothing to save.
		class FFillingIn
		{
		public:
			explicit FFillingIn(FRequest& InRequest) noexcept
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
			FFillingIn(FFillingIn&&) = delete;
			FFillingIn& operator=(FFillingIn&&) = delete;

		private:
			FRequest& Request;
		};
		[[nodiscard]] bool IsForm() const noexcept
		{
			return bForm;
		}

	private:
		static thread_local Core::FEnv* Asking;

		Core::FRequestNamesScope RequestNames{}; // what the request names that no code knows; before all that may hold such a name
		Host::FEnvPtr Handle;
		Core::FEnv* OwnEnv;
		const bool bAtReader;
		size_t Commands = 0, Links = 0, ValuesFor = 1;
		uint8_t RightsAtStart = 0; // over access (Core::RightsOverAccess), before anything was changed
		bool bForm = false;
		bool bMayLoseOwnAccess = false;
		std::deque<std::vector<st_id>> Lists{};
		std::deque<std::vector<st_value>> ValueLists{};
		std::deque<FDomain> Domains{};
		std::deque<st_domain> RawDomains{};
		using FNames = std::map<std::pair<const FModelClass*, st_id>, std::string>;
		FNames Names{}; // display names looked up so far
		std::set<std::string> ManyRead{};
	};

	// Does `Work`, which keeps its own changes, in a request of `Who`'s. Work that only reads is asked of a database that is only
	// read from where there is one, and whatever goes wrong there is done once more on the main one, from the beginning. Whoever
	// saved something a moment ago is answered by the main one alone: the other may not have it yet (Live::MayBeMissing). A browser
	// says so itself with a cookie, also to a server that has not heard of it; of everybody else each server knows only its own.
	void WorkInRequest(const Core::Auth::FWho& Who, bool bOnlyReads, const std::function<void(FRequest&)>& Work);
	// Does `Work` of this environment. Where it is to be done again although an app kept a part of it by itself, that is said instead.
	void NeverKeepTwice(const Core::FEnv& Env, const std::function<void()>& Work);
	// How often work was done once more on the main database since the program began; for tests.
	int64_t TimesDoneOnMain() noexcept;

	// The language a request asks for with {"context": {"lang": "fr"}}, for the routes that are not about one model.
	class FSpoken
	{
	public:
		explicit FSpoken(const FJson& In);
		~FSpoken();
		FSpoken(const FSpoken&) = delete;
		FSpoken& operator=(const FSpoken&) = delete;
		FSpoken(FSpoken&&) = delete;
		FSpoken& operator=(FSpoken&&) = delete;

	private:
		const Core::FLanguageName Before = Core::GLang;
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

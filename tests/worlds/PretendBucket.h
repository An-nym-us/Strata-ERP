// An object store for the tests: it listens on this computer and answers as Amazon S3 does to what Strata asks of one,
// and only to whoever signs with the right key. What goes wrong with it is the test's to say.
#pragma once

#include "PretendMail.h"

#include <server/BucketRequest.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Pretend
{

	class FBucketHouse
	{
	public:
		explicit FBucketHouse(bool bTls = false) noexcept(false);
		FBucketHouse(const FBucketHouse&) = delete;
		FBucketHouse& operator=(const FBucketHouse&) = delete;
		FBucketHouse(FBucketHouse&&) = delete;
		FBucketHouse& operator=(FBucketHouse&&) = delete;
		~FBucketHouse() = default;

		struct FKept
		{
			std::string Bytes{};
			int64_t Written = 0; // seconds since 1970
		};
		std::atomic<int> BusyTimes = 0;               // how many of the next requests it answers with 503, 429 or 500
		std::atomic<int> HangUpTimes = 0;             // how many it ends without an answer, after doing what they say
		std::atomic<int> Refuses = 0;                 // a status it answers everything with; 0: none
		std::atomic<int> CopyErrorsInside = 0;        // how many of the next copies answer 200 with an error inside, as Amazon may
		std::atomic<bool> bNothingIsPart = false;     // a range past the end is answered as a part with nothing in it, as some stores do
		std::atomic<bool> bGivesAll = false;          // a range is answered as a part, with all of the object in it
		std::atomic<bool> bIgnoresConditions = false; // "only if it is not there" is taken no notice of, as some stores do
		std::string RefusedMethod{};                  // and only this, when it is said
		std::atomic<size_t> MostListed = 2;           // how many objects one list holds

		// Where it is and who may ask, as the settings name it.
		Strata::Server::FBucketPlace Place() const;
		std::string Certificate() const
		{
			return Listener->Certificate;
		}
		std::map<std::string, FKept> All() const;
		void Set(const std::string& Name, const FKept& Object);
		void Forget(const std::string& Name);
		// What it was asked, as "GET name", and how many did not sign as they should.
		std::vector<std::string> Asked() const;
		int Unsigned() const;

	private:
		// One request as it came, and what is answered.
		struct FAsked
		{
			std::string Method{}, Object{}, Body{};
			std::map<std::string, std::string> Query{}, Headers{};
		};
		struct FSaid
		{
			std::string Status, Body;
		};

		mutable std::mutex Mutex{};
		std::map<std::string, FKept> Objects{};
		std::vector<std::string> Requests{};
		int WrongSignatures = 0;
		std::unique_ptr<FListener> Listener{}; // the last, so that it stops first

		void Serve(FTalk& Talk);
		bool IsSigned(const FAsked& Request) const;
		FSaid Answer(const FAsked& Request);
		FSaid Give(const FAsked& Request) const;
		FSaid List(const std::map<std::string, std::string>& Query) const;
		FSaid Copy(const FAsked& Request);
	};

} // namespace Pretend

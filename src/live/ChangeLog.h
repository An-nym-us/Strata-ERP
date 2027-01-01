// Which records were changed a moment ago, by model: what tells an open screen that the answer it shows may be old.
// This library knows nothing of the rest of Strata. The core hands over the ids once a change is saved for good (FEnv::Commit), and
// whoever answers screens asks what there was since they last asked (ServerLive.cpp). A server has one of its own, in memory: when
// it is started again, screens ask their questions anew once.
// Several servers on one database tell each other through Redis (TellOthersBy, AddFromElsewhere); without it they do not (ROADMAP 604).
#pragma once

#include "live/Presence.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Live
{

	using FRecordsOf = std::map<std::string, std::vector<int64_t>>; // ids, by the name of their model

	// What was saved so short a while ago a database that is only read from may not have yet. PostgreSQL hands a change on within
	// moments, also when much is saved: ten seconds leave it plenty, and are soon over for who is asked to wait for nothing.
	inline constexpr std::chrono::seconds MayBeMissing{10};
	// The moment changes are noted at. For tests: another clock; none gives back the real one.
	FMoment MomentNow() noexcept;
	void SetClock(FMoment (*Clock)() noexcept) noexcept;

	class FChangeLog
	{
	public:
		// `MostOfModel`: how many changes of one model are remembered; of older ones it only knows that there were some.
		explicit FChangeLog(size_t MostOfModel);
		FChangeLog(const FChangeLog&) = delete;
		FChangeLog& operator=(const FChangeLog&) = delete;
		FChangeLog(FChangeLog&&) = delete;
		FChangeLog& operator=(FChangeLog&&) = delete;
		~FChangeLog() = default;
		// Nothing is kept before somebody listens: a program that answers no screens pays nothing.
		void Listen();
		bool IsListening() const noexcept
		{
			return bListening;
		}
		// `Person` (a user's id) changed records of these models. The id 0: any of the model's may have been. The other servers
		// are told as well, when somebody was given to tell them.
		void Add(const FRecordsOf& Changed, int64_t Person = 0);
		// Changes another server made, as it told them: kept, and not told on again.
		void AddFromElsewhere(const FRecordsOf& Changed, int64_t Person);
		// Something another server changed was not heard of, and nobody knows what: of every place given until now Since() cannot say
		// anything any more, and anybody may have saved something just now.
		void ForgetPlaces();
		// Who tells the other servers of this one's changes (through Redis). Saving waits for it: it only hands them over. From
		// then on changes are kept and told even before a screen of this server asks.
		void TellOthersBy(std::function<void(const FRecordsOf&, int64_t)> Teller);
		// The place in the log where it ends now, as a text for a screen to keep.
		std::string Place() const;
		// The place where it ended MayBeMissing ago, or one up to a second older. "", of which Since() cannot say anything: nobody
		// listened by then, or something was missed since (ForgetPlaces).
		std::string PlaceBefore() const;
		// There are databases that are only read from: from now on it is kept who saved something, for MayBeMissing each.
		void KeepSavers();
		// This person saved something. Add() says so as well.
		void NoteSaver(int64_t Person);
		// Whether they did less than MayBeMissing ago. Where too many did to keep them all, everybody did.
		bool HasJustSaved(int64_t Person) const;
		// The records of a model changed after a place, as often as they were. Nothing: it cannot say, so any may have been (the
		// place is too long ago, or of another log).
		std::optional<std::vector<int64_t>> Since(const std::string& Place, const std::string& Model) const;
		// Whether this person changed something of the model after a place, as far as it is remembered.
		bool HasFrom(int64_t Person, const std::string& Place, const std::string& Model) const;

	private:
		struct FChange
		{
			uint64_t When;
			int64_t Record, Person;
		};
		struct FOfModel
		{
			std::deque<FChange> Changes{};
			uint64_t Forgotten = 0; // the latest of which it can no longer say which record it was
		};
		// The count a place of this log stands for. Nothing: it is none, or from before anybody listened or something was missed.
		std::optional<uint64_t> CountAt(const std::string& Place) const;
		// The two below are called with the lock held.
		std::string PlaceOf(uint64_t Changes) const;
		void AddSaver(int64_t Person);
		static constexpr size_t MostSavers = 1000;
		static constexpr int64_t Everybody = -1;
		// A second in which something changed: when it began, and the changes before it.
		struct FSecond
		{
			FMoment Began;
			uint64_t Before;
		};
		std::atomic<bool> bListening = false;
		const size_t Most;
		const std::string Name; // no other log has it
		mutable std::mutex Mutex{};
		uint64_t Count = 0, Began = 0; // the changes so far, and those before anybody listened, or before something was missed
		std::unordered_map<std::string, FOfModel> Models{};
		std::function<void(const FRecordsOf&, int64_t)> Teller{}; // none: there are no others, or nobody to tell them
		FMoment ListeningSince{};
		std::deque<FSecond> Seconds{}; // the last of them, as far back as PlaceBefore() looks
		bool bKeepsSavers = false;
		std::unordered_map<int64_t, FMoment> Savers{}; // when each person saved something last, or Everybody
	};

	// The log of this server. For tests: another in its place, as another server of the database has; none gives this one's back.
	FChangeLog& Changes();
	void SetChanges(FChangeLog* Log) noexcept;
	// Whether a person saved something in this thread since it was last asked: a request is answered by one thread. What the system
	// notes by itself meanwhile is not theirs.
	bool TakeSavedHere() noexcept;

} // namespace Strata::Live

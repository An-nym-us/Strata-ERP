// The records a batch create has made so far: whether the user may make them is asked once at its end, per model, and
// only of those that are still there then. And how its steps are done: at first without telling the database of each, so
// that the rows go out together; and anew with a savepoint for each when one of them had to be taken back.
#pragma once

#include <Strata/Abi.h>

#include <compare>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace Strata::Core
{

	struct FModelClass;

	class FMadeTogether
	{
	public:
		// `Savepoint`: the number of the last one that was set when the record was made.
		void Add(FModelClass* Model, st_id Id, uint32_t Savepoint)
		{
			Made.push_back({.Model = Model, .Id = Id, .Savepoint = Savepoint});
		}
		// These were deleted again.
		void Remove(const FModelClass* Model, const std::vector<st_id>& Ids);
		// The work went back to the savepoint with this number: what was made after it was set is not there any more.
		void ForgetSince(uint32_t Savepoint);
		// Those that are left, by their model.
		[[nodiscard]] std::map<FModelClass*, std::vector<st_id>> ByModel() const;

		// What somebody may do to which records, as storage said while the batch was made: each of a thousand lines names the same
		// few products and places, and each one's create asks whether the user may read them. It holds until a record of
		// the model changes here, something is waited for, or the roles change. Never for rules that look at other records.
		struct FWhoMay
		{
			const FModelClass* Model;
			st_id Uid;
			uint32_t Perm;
			uint64_t Epoch; // of the access (FKnownAccess)
			auto operator<=>(const FWhoMay&) const = default;
		};
		void KeepAllowed(const FWhoMay& Who, const std::vector<st_id>& Ids);
		// Moves those of the ids that are known to be allowed out of the list and gives them.
		std::vector<st_id> TakeAllowed(const FWhoMay& Who, std::vector<st_id>& Ids) const;
		void ForgetAllowed(const FModelClass* Model);
		void ForgetAllowed() noexcept;

		// The records the values of the batch link to: whoever asks of one of them asks of the others in the same question.
		void AddNamed(const FModelClass* Model, st_id Id)
		{
			Named[Model].insert(Id);
		}
		[[nodiscard]] std::vector<st_id> NamedOf(const FModelClass* Model) const;

		// The steps inside the batch (FEnv::Atomic, a savepoint) are marks the database is not told of. The whole batch is taken
		// back when it fails, so only a step that fails while the rest goes on needs more: its work cannot be taken back alone.
		// Whoever makes the batch then takes back all of it and makes it anew, `bInOneGo` off.
		// review: what an app's create does outside the transaction is then done twice, a number taken from a counter among it, and
		// a batch refused for the time or the memory it takes is tried once more
		bool bInOneGo = false;
		void NoteStep() noexcept
		{
			bStepped = true;
		}
		void NoteFailedStep() noexcept
		{
			bFailedStep = true;
		}
		// Whether what came of it says nothing: a step failed, or the database refused something later than it would have.
		[[nodiscard]] bool IsToBeMadeAnew(bool bRefused) const noexcept
		{
			return bInOneGo && (bFailedStep || (bRefused && bStepped));
		}

	private:
		struct FMade
		{
			FModelClass* Model;
			st_id Id;
			uint32_t Savepoint;
		};
		std::vector<FMade> Made{};
		std::map<FWhoMay, std::set<st_id>> KnownAllowed{};
		std::map<const FModelClass*, std::set<st_id>> Named{};
		bool bStepped = false, bFailedStep = false;
	};

} // namespace Strata::Core

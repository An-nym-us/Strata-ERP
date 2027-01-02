// What an environment holds of its user's access, of the settings and of the big deletes under way: copies of what storage
// says, asked for once and kept until they can have changed, also by the environment's own transaction.
#pragma once

#include "basics/Values.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FAccessPlan;
	struct FSettings;
	struct FDeletionsUnderWay;
	struct FFollowedNames;

	class FKnownAccess
	{
	public:
		using FOwnSettings = std::map<st_name, FVal>;

		// The user's access and the settings; null until they are needed (PlanOf, KeptOf). Once this transaction has changed an
		// access table or a setting itself (IsWritten) they are its own, read through its own transaction.
		[[nodiscard]] const std::shared_ptr<const FAccessPlan>& Plan() const noexcept
		{
			return HeldPlan;
		}
		void KeepPlan(std::shared_ptr<const FAccessPlan> Plan) noexcept
		{
			HeldPlan = std::move(Plan);
		}
		[[nodiscard]] const std::shared_ptr<const FSettings>& Settings() const noexcept
		{
			return HeldSettings;
		}
		void KeepSettings(std::shared_ptr<const FSettings> Settings) noexcept
		{
			HeldSettings = std::move(Settings);
		}
		// The models that have records on their way out (src/access/RecordsOnTheirWayOut.cpp), held the same way.
		[[nodiscard]] const std::shared_ptr<const FDeletionsUnderWay>& Deletions() const noexcept
		{
			return HeldDeletions;
		}
		void KeepDeletions(std::shared_ptr<const FDeletionsUnderWay> Deletions) noexcept
		{
			HeldDeletions = std::move(Deletions);
		}
		// The models apps are told of by name (src/access/FollowedNames.cpp), held the same way.
		[[nodiscard]] const std::shared_ptr<const FFollowedNames>& Followed() const noexcept
		{
			return HeldFollowed;
		}
		void KeepFollowed(std::shared_ptr<const FFollowedNames> Names) noexcept
		{
			HeldFollowed = std::move(Names);
		}
		// All four are worked out again when next needed.
		void Forget() noexcept
		{
			HeldPlan.reset();
			HeldSettings.reset();
			HeldDeletions.reset();
			HeldFollowed.reset();
		}

		// The user's own settings, once needed.
		[[nodiscard]] const std::optional<FOwnSettings>& OwnSettings() const noexcept
		{
			return HeldOwnSettings;
		}
		void KeepOwnSettings(FOwnSettings Own)
		{
			HeldOwnSettings = std::move(Own);
		}
		void ForgetOwnSettings() noexcept
		{
			HeldOwnSettings.reset();
		}

		// This transaction changed an access table or a setting: its own access is worked out again, and everyone's once it commits.
		void NoteWritten() noexcept
		{
			bWritten = true;
			++Written;
			Forget();
			AskAgain();
		}
		[[nodiscard]] bool IsWritten() const noexcept
		{
			return bWritten;
		}
		// How often NoteWritten() was called: whoever lends the transaction learns from it whether the borrower changed any of this.
		[[nodiscard]] uint64_t TimesWritten() const noexcept
		{
			return Written;
		}
		// The transaction ends. Says whether it had changed any of this, and then forgets what was read of it.
		bool TakeWritten() noexcept
		{
			const bool bWas = std::exchange(bWritten, false);
			if (bWas)
			{
				Forget(); // untested: the count of changes has it worked out again too (FSharedAccess); this is for a commit the database refuses
			}
			return bWas;
		}

		// Goes up whenever what the user may read can have changed: what storage said of single records before is asked again
		// (FCache::Seen).
		[[nodiscard]] uint64_t Epoch() const noexcept
		{
			return SeenEpoch;
		}
		void AskAgain() noexcept
		{
			SeenEpoch = ++LastEpoch;
		}
		// Another company was at work for a while, and the one of before is again: what was known then holds as it did, unless
		// what the user may read changed meanwhile.
		void GoBackTo(uint64_t Before, uint64_t Since) noexcept
		{
			if (SeenEpoch != Since)
			{
				AskAgain();
				return;
			}
			SeenEpoch = Before;
		}

		// The companies the user is working in (Odoo's allowed_company_ids), the current one first; none: all of theirs. Set by
		// WorkIn, which checks them.
		[[nodiscard]] const std::vector<st_id>& Companies() const noexcept
		{
			return Working;
		}
		// What may be read is asked again, since some roles may count in other companies only.
		void SetCompanies(std::vector<st_id> Companies) noexcept
		{
			Working = std::move(Companies);
			AskAgain();
		}

		// Starts with what another environment knows, to go on in its transaction: all of it when it is for the same user.
		void StartFrom(const FKnownAccess& Other, bool bSameUser)
		{
			bWritten = Other.bWritten;
			HeldSettings = Other.HeldSettings;   // untested: without it they are read again, which only takes longer
			HeldDeletions = Other.HeldDeletions; // untested: as above
			HeldFollowed = Other.HeldFollowed;   // untested: as above
			if (bSameUser)
			{
				HeldPlan = Other.HeldPlan;
				Working = Other.Working;
			}
		}

		// The user's access is being worked out, for as long as one of these lives.
		class FPlanning
		{
		public:
			explicit FPlanning(FKnownAccess& Of) noexcept
				: Access(Of)
			{
				Access.bPlanning = true;
			}
			~FPlanning()
			{
				Access.bPlanning = false;
			}
			FPlanning(const FPlanning&) = delete;
			FPlanning(FPlanning&&) = delete;
			FPlanning& operator=(const FPlanning&) = delete;
			FPlanning& operator=(FPlanning&&) = delete;

		private:
			FKnownAccess& Access;
		};
		[[nodiscard]] bool IsPlanning() const noexcept
		{
			return bPlanning;
		}

	private:
		std::shared_ptr<const FAccessPlan> HeldPlan{};
		std::shared_ptr<const FSettings> HeldSettings{};
		std::shared_ptr<const FDeletionsUnderWay> HeldDeletions{};
		std::shared_ptr<const FFollowedNames> HeldFollowed{};
		std::optional<FOwnSettings> HeldOwnSettings{};
		std::vector<st_id> Working{};
		uint64_t SeenEpoch = 1;
		uint64_t LastEpoch = 1; // the highest there was: no number is given twice
		uint64_t Written = 0;
		bool bWritten = false;
		bool bPlanning = false;
	};

} // namespace Strata::Core

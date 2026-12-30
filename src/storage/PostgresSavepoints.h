// The savepoints PostgreSQL has not been told of yet. Most steps set one, only read what is in memory or send nothing at all, and
// end it again: such a one is never told. The others go out in front of the first statement that comes after them.
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FWaitingSavepoints
	{
	public:
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return !Ended && Set.empty();
		}
		void Add(const std::string& Name)
		{
			Set.push_back(Name);
		}
		// The work goes back to this savepoint, which stays. False: PostgreSQL knows it and has to be told; what waited is gone.
		[[nodiscard]] bool GoBackTo(const std::string& Name)
		{
			const auto Found = std::ranges::find(Set, Name);
			if (Found == Set.end())
			{
				Forget();
				return false;
			}
			Set.erase(Found + 1, Set.end());
			return true;
		}
		// This savepoint ends, and those set after it with it. One PostgreSQL knows is told of its end later: it holds any that
		// ended before and waits, as whatever was set meanwhile was set inside it.
		void End(const std::string& Name)
		{
			const auto Found = std::ranges::find(Set, Name);
			if (Found == Set.end())
			{
				Set.clear();
				Ended = Name;
				return;
			}
			Set.erase(Found, Set.end());
		}
		// Whoever takes them tells PostgreSQL: the end of the one first, then those that are set, the outermost first.
		std::pair<std::optional<std::string>, std::vector<std::string>> Take() noexcept
		{
			return {std::exchange(Ended, std::nullopt), std::exchange(Set, {})};
		}
		// The transaction ends, or goes back to before all of them.
		void Forget() noexcept
		{
			Ended.reset();
			Set.clear();
		}

	private:
		std::optional<std::string> Ended{};
		std::vector<std::string> Set{};
	};

} // namespace Strata::Core

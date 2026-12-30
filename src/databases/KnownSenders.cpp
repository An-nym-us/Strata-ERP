// Which logins the front door knows (KnownSenders.h).
#include "databases/KnownSenders.h"

#include <cstdint>
#include <mutex>

namespace Strata::Databases
{
	int64_t FKnownSenders::PersonOf(int64_t Login, FMoment Now)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const auto Found = ByLogin.find(Login);
		return Found == ByLogin.end() || Found->second.Until <= Now ? 0 : Found->second.Person;
	}

	void FKnownSenders::Remember(int64_t Login, int64_t Person, FMoment Now)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		if (ByLogin.size() >= MostKnown)
		{
			std::erase_if(ByLogin, [Now](const auto& One)
			{ return One.second.Until <= Now; });
		}
		if (ByLogin.size() >= MostKnown)
		{
			ByLogin.clear(); // each is asked for once more
		}
		ByLogin[Login] = {.Person = Person, .Until = Now + For};
	}
} // namespace Strata::Databases

// Another host in the place of the program's own, for a test of what the SDK does with answers the true one gives only now and then.
#pragma once

#include <Strata/Sdk.h>

#include <utility>

// While one lives, what the SDK asks goes to this host, or to none (null).
class FOtherHost
{
	const st_host_api* Before;

public:
	explicit FOtherHost(const st_host_api* Host) noexcept
		: Before(std::exchange(Strata::GApi, Host))
	{
	}
	FOtherHost(const FOtherHost&) = delete;
	FOtherHost(FOtherHost&&) = delete;
	FOtherHost& operator=(const FOtherHost&) = delete;
	FOtherHost& operator=(FOtherHost&&) = delete;
	~FOtherHost()
	{
		Strata::GApi = Before;
	}
};

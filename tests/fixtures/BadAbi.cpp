// Says it was built for an interface this host does not take: the one after today's or, with FIXTURE_ABI set by the build, the one
// before the oldest.
#include <Strata/Abi.h>
#ifndef FIXTURE_ABI
#	define FIXTURE_ABI (STRATA_ABI_VERSION + 1u)
#	define FIXTURE_NAME "badabi"
#endif
namespace
{
	int STRATA_CALL Define(const st_host_api* /*unused*/, st_appdef* /*unused*/) noexcept
	{
		return 1;
	}
} // namespace
extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void);
extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void)
{
	static st_app_info Info{};
	Info.abi_version = FIXTURE_ABI;
	Info.struct_size = sizeof(st_app_info);
	Info.layout_hash = STRATA_LAYOUT_HASH;
	Info.name = FIXTURE_NAME;
	Info.version = "1.0";
	Info.depends = "";
	Info.summary = "";
	Info.define = &Define;
	return &Info;
}

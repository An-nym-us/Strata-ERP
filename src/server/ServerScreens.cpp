// The screens of the apps' own that a person may open (ServerScreens.h).
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "server/ServerAppRoutes.h"
#include "server/ServerMenus.h"
#include "server/ServerReply.h"
#include "server/ServerScreens.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	namespace
	{

		// Whether a module's address is a plain path on this server: whole names between slashes, with nothing in them a browser
		// reads as another host, a step upwards or a sign written as a number.
		bool IsPlainPath(std::string_view Address)
		{
			const auto IsPlain = [](char Letter) noexcept
			{ return std::isalnum(NumberCutTo<unsigned char>(Letter)) || Letter == '/' || Letter == '-' || Letter == '_' || Letter == '.'; };
			return Address.starts_with('/') && std::ranges::all_of(Address, IsPlain) && !Strata::HasPart(Address, "//") && !Strata::HasPart(Address, "/.");
		}

		bool IsThereFor(Core::FEnv* Env, const FRecordset& Screen)
		{
			const std::vector<st_id> Roles = Screen.Related("group_ids").Ids();
			const std::string Module(Screen.Get("module").AsStr());
			return (Roles.empty() || Core::HoldsAny(Env, Roles)) && IsPlainPath(Module) && AnswersAppRoute(Module);
		}

	} // namespace

	FJson ScreensJson(Core::FEnv* Env)
	{
		// access: read as the system, as menus are; each is then given only to whom its roles name
		const Strata::FEnv System = Strata::FEnv(RequirePointed(Env).Raw()).Sudo();
		const std::map<st_id, std::string> Keys = ExternalIds(System, "ir.client.screen");
		FJson Out = FJson::array();
		for (const FRecordset&& Screen : Base::Search(System["ir.client.screen"], FDomain()))
		{
			if (IsThereFor(Env, Screen))
			{
				Out.push_back({{"tag", Screen.Get("tag").AsStr()}, {"name", NamedIn(Keys, "ir.client.screen", Screen.Id(), std::string(Screen.Get("name").AsStr()))}, {"module", Screen.Get("module").AsStr()}, {"icon", PictureOf(std::string(Screen.Get("icon").AsStr()))}, {"bar", Screen.Get("bar").AsStr()}});
			}
		}
		return Out;
	}

	bool MayOpenTag(Core::FEnv* Env, const std::string& Tag)
	{
		// access: as above
		const FRecordset Screen = Base::Search(Strata::FEnv(RequirePointed(Env).Raw()).Sudo()["ir.client.screen"], FDomain{{.Field = "tag", .OperatorCode = ST_EQ, .Value = Tag}});
		return Screen.IsEmpty() || IsThereFor(Env, Screen);
	}

} // namespace Strata::Server

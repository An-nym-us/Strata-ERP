// From a path under /api to what answers it (ServerRoutes.h).
#include "server/ServerRoutes.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Asker.h"
#include "basics/HeldMemory.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "server/ServerActions.h"
#include "server/ServerApps.h"
#include "server/ServerDebug.h"
#include "server/ServerDescribe.h"
#include "server/ServerInput.h"
#include "server/ServerLive.h"
#include "server/ServerMenus.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerRpc.h"
#include "server/ServerScreens.h"
#include "server/ServerSheets.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{

	std::vector<std::string> SplitPath(const std::string& Path)
	{
		std::vector<std::string> Parts;
		size_t At = 0;
		while (At < Path.size())
		{
			const size_t Next = std::min(Path.find('/', At), Path.size());
			if (Next > At)
			{
				Parts.push_back(Path.substr(At, Next - At));
			}
			At = Next + 1;
		}
		return Parts;
	}

	TListView<const FKnownPath> KnownPaths()
	{
		static constexpr auto Names = std::to_array<FKnownPath>({{.First = "actions", .Rest = {"/<id>"}}, {.First = "certificate", .Rest = {"", "/forget"}}, {.First = "debug", .Rest = {"/screen", "/record", "/view", "/view/try", "/view/save"}}, {.First = "apps", .Rest = {"", "/look", "/<app>/install", "/<app>/upgrade", "/<app>/what_goes", "/<app>/changes", "/<app>/uninstall", "/<app>/kept", "/<app>/delete_kept", "/<app>/run_anyway"}}, {.First = "files", .Rest = {"", "/<id>", "/<id>/<what>"}}, {.First = "live", .Rest = {""}}, {.First = "mcp", .Rest = {""}}, {.First = "menus", .Rest = {""}}, {.First = "models", .Rest = {"", "/<model>", "/<model>/call/<method>"}}, {.First = "rpc", .Rest = {"", "/atomic"}}, {.First = "screens", .Rest = {""}}, {.First = "sheets", .Rest = {"/read", "/write"}}});
		return Detail::ListOf(Names.data(), Names.size());
	}

	bool IsKnownPath(std::string_view First)
	{
		return std::ranges::any_of(KnownPaths(), [First](const FKnownPath& Known) noexcept
		{ return Known.First == First; });
	}

	namespace
	{

		// JSON-RPC, at /api/rpc and /api/rpc/atomic.
		FReply AnswerRpcPath(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
		{
			const bool bAtomic = Parts.size() == 3 && Parts.at(2) == "atomic";
			if (Parts.size() > 2 && !bAtomic)
			{
				RefuseRequest(404, "JSON-RPC lives at /api/rpc and /api/rpc/atomic");
			}
			if (!bPost)
			{
				RefuseRequest(405, "use POST for JSON-RPC");
			}
			return AnswerJsonRpc(Who, Body, bAtomic);
		}

		// What a client shows first; POST them with {"context": {"lang": ...}} for another language.
		FReply AnswerFirstScreens(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
		{
			const FJson In = bPost && !Body.empty() ? ParseBody(Body) : FJson::object();
			const FSpoken Language(In);
			FRequest const ClientRequest(Who);
			if (Parts.at(1) == "apps" && !IsAdministrator())
			{
				RefuseRequest(404, NoSuchPath(Parts.at(1)));
			}
			if (Parts.at(1) == "screens")
			{
				return Reply(ScreensJson(ClientRequest.Env()));
			}
			if (Parts.at(1) == "menus")
			{
				return Reply(MenusJson(ClientRequest));
			}
			return Reply(Parts.at(1) == "apps" ? AppsJson() : ActionJson(ClientRequest, Parts.at(2)));
		}

		// Descriptions of what there is: nothing changes.
		FReply AnswerDescriptions(const Core::Auth::FWho& Who, bool bGet, const std::vector<std::string>& Parts)
		{
			FRequest const ClientRequest(Who);
			FJson Out;
			if (Parts.size() == 1)
			{
				Out = InfoJson(ClientRequest);
			}
			else if (Parts.size() == 2 && Parts.at(1) == "models")
			{
				Out = ModelsJson(ClientRequest);
			}
			else if (Parts.at(1) == "models")
			{
				Out = ModelJson(RequirePointed(FindModel(ClientRequest, Parts.at(2))));
			}
			else
			{
				RefuseRequest(404, NoSuchPath(Parts.at(1)));
			}
			if (!bGet)
			{
				RefuseRequest(405, "use GET to read a description");
			}
			return Reply(Out);
		}

		// An action on a model's records.
		FReply AnswerAction(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
		{
			if (Parts.at(1) == "models" && bPost)
			{
				if (std::optional<FReply> Followed = AnswerAsLive(Who, Parts, Body))
				{
					return *Followed;
				}
			}
			const std::string& Action = Parts.at(3);
			const bool bOnlyReads = bPost && Parts.size() == 4 && OnlyReads(Action);
			FJson Out;
			WorkInRequest(Who, bOnlyReads, [&](FRequest& ClientRequest)
			{
				if (Parts.at(1) != "models")
				{
					RefuseRequest(404, NoSuchPath(Parts.at(1)));
				}

				FModelClass* Model = FindModel(ClientRequest, Parts.at(2));
				const bool bCall = Action == "call" && Parts.size() == 5;
				const bool bPlainAction = Parts.size() == 4 && IsBuiltIn(Action);
				if (!bCall && !bPlainAction)
				{
					RefuseRequest(404, "a model has search, search_read, count, read, create, write, unlink, copy, default_get, fields_get, get_views, linked_counts, name_search, new_id, onchange, check_save, exists, read_group, resequence, export, import, print and call/<method>; there is no '" + NameForMessage(Action) + "'");
				}
				if (!bPost)
				{
					RefuseRequest(405, "use POST for '" + Action + "'");
				}

				const FJson In = ParseBody(Body);
				const std::string Asked = bCall ? "call/" + Parts.at(4) : Action; // a call takes a context like any action
				{
					const Core::FAskedFor Reading(AskerOfReading(Asked));
					Out = RunActionInContext(ClientRequest, Model, Asked, In);
				}
				ClientRequest.KeepChanges();
			});
			return bOnlyReads ? Reply(Out) : ReplyOfDone(Out);
		}

	} // namespace

	FReply Route(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, int64_t Asker)
	{
		const std::vector<std::string> Parts = SplitPath(Path);
		const bool bGet = Method == "GET";
		const bool bPost = Method == "POST";
		if (!bGet && !bPost)
		{
			RefuseRequest(405, "use GET or POST");
		}
		// A path missing from KnownPaths() is never reached, so no path can be left off the list the tests walk.
		// untested (never so; without; >= as >): the code below says the same of every path that is in neither
		if (Parts.size() >= 2 && !IsKnownPath(Parts.at(1)))
		{
			RefuseRequest(404, NoSuchPath(Parts.at(1))); // untested: as above
		}
		if (Parts.size() >= 2 && Parts.at(1) == "rpc")
		{
			return AnswerRpcPath(Who, bPost, Parts, Body);
		}
		if (Parts.size() == 2 && Parts.at(1) == "live")
		{
			if (!bPost)
			{
				RefuseRequest(405, "use POST to ask what is different");
			}
			return AnswerLive(Who, Body, Asker);
		}

		if ((Parts.size() == 2 && (Parts.at(1) == "menus" || Parts.at(1) == "screens" || Parts.at(1) == "apps")) || (Parts.size() == 3 && Parts.at(1) == "actions"))
		{
			return AnswerFirstScreens(Who, bPost, Parts, Body);
		}

		if (Parts.size() >= 2 && Parts.at(1) == "debug")
		{
			return AnswerDebug(Who, bPost, Parts, Body);
		}

		if (Parts.size() == 3 && Parts.at(1) == "sheets" && (Parts.at(2) == "read" || Parts.at(2) == "write"))
		{
			return AnswerSheets(Who, bPost, Parts, Body);
		}

		if (Parts.size() <= 3)
		{
			return AnswerDescriptions(Who, bGet, Parts);
		}

		return AnswerAction(Who, bPost, Parts, Body);
	}

} // namespace Strata::Server

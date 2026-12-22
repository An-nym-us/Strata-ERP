// From a path under /api to what answers it (ServerRoutes.h).
#include "server/ServerRoutes.h"
#include "server/ServerActions.h"
#include "server/ServerApps.h"
#include "server/ServerDebug.h"
#include "server/ServerDescribe.h"
#include "server/ServerInput.h"
#include "server/ServerLive.h"
#include "server/ServerMenus.h"
#include "server/ServerRequest.h"
#include "server/ServerRpc.h"
#include "server/ServerSheets.h"

#include <algorithm>
#include <optional>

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

	const std::map<std::string, std::vector<std::string>>& KnownPaths()
	{
		static const std::map<std::string, std::vector<std::string>> Names{
			{"actions", {"/<id>"}}, {"certificate", {"", "/forget"}}, {"debug", {"/screen", "/record", "/view"}}, {"apps", {"", "/look", "/<app>/install", "/<app>/upgrade", "/<app>/what_goes", "/<app>/uninstall", "/<app>/run_anyway"}}, {"files", {"", "/<id>", "/<id>/<what>"}}, {"live", {""}}, {"mcp", {""}}, {"menus", {""}}, {"models", {"", "/<model>", "/<model>/call/<method>"}}, {"rpc", {"", "/atomic"}}, {"sheets", {"/read", "/write"}}};
		return Names;
	}

	namespace
	{

		// JSON-RPC, at /api/rpc and /api/rpc/atomic.
		FReply AnswerRpcPath(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
		{
			const bool bAtomic = Parts.size() == 3 && Parts[2] == "atomic";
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
			FRequest ClientRequest(Who);
			if (Parts[1] == "apps" && !IsAdministrator())
			{
				RefuseRequest(404, NoSuchPath(Parts[1]));
			}
			return Reply(Parts[1] == "menus" ? MenusJson(ClientRequest) : Parts[1] == "apps" ? AppsJson()
			                                                                                 : ActionJson(ClientRequest, Parts[2]));
		}

		// Descriptions of what there is: nothing changes.
		FReply AnswerDescriptions(const Core::Auth::FWho& Who, bool bGet, const std::vector<std::string>& Parts)
		{
			FRequest ClientRequest(Who);
			FJson Out;
			if (Parts.size() == 1)
			{
				Out = InfoJson(ClientRequest);
			}
			else if (Parts.size() == 2 && Parts[1] == "models")
			{
				Out = ModelsJson(ClientRequest);
			}
			else if (Parts[1] == "models")
			{
				Out = ModelJson(FindModel(ClientRequest, Parts[2]));
			}
			else
			{
				RefuseRequest(404, NoSuchPath(Parts[1]));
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
			if (Parts[1] == "models" && bPost)
			{
				if (std::optional<FReply> Followed = AnswerAsLive(Who, Parts, Body))
				{
					return *Followed;
				}
			}
			FRequest ClientRequest(Who);
			if (Parts[1] != "models")
			{
				RefuseRequest(404, NoSuchPath(Parts[1]));
			}

			FModelClass* Model = FindModel(ClientRequest, Parts[2]);
			const std::string& Action = Parts[3];
			const bool bCall = Action == "call" && Parts.size() == 5;
			const bool bPlainAction = Parts.size() == 4 && BuiltIn().count(Action) > 0;
			if (!bCall && !bPlainAction)
			{
				RefuseRequest(404, "a model has search, search_read, count, read, create, write, unlink, copy, default_get, fields_get, get_views, name_search, onchange, check_save, exists, read_group, resequence, export, import, print and call/<method>; there is no '" + NameForMessage(Action) + "'");
			}
			if (!bPost)
			{
				RefuseRequest(405, "use POST for '" + Action + "'");
			}

			const FJson In = ParseBody(Body);
			const FJson Out = RunActionInContext(ClientRequest, Model, bCall ? "call/" + Parts[4] : Action, In); // a call takes a context like any action
			ClientRequest.KeepChanges();
			return Reply(Out);
		}

	} // namespace

	FReply Route(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body)
	{
		const std::vector<std::string> Parts = SplitPath(Path);
		const bool bGet = Method == "GET", bPost = Method == "POST";
		if (!bGet && !bPost)
		{
			RefuseRequest(405, "use GET or POST");
		}
		// A path missing from KnownPaths() is never reached, so no path can be left off the list the tests walk.
		// untested: the code below says the same of every path that is in neither
		if (Parts.size() >= 2 && !KnownPaths().count(Parts[1]))
		{
			RefuseRequest(404, NoSuchPath(Parts[1])); // untested: as above
		}
		if (Parts.size() >= 2 && Parts[1] == "rpc")
		{
			return AnswerRpcPath(Who, bPost, Parts, Body);
		}
		if (Parts.size() == 2 && Parts[1] == "live")
		{
			if (!bPost)
			{
				RefuseRequest(405, "use POST to ask what is different");
			}
			return AnswerLive(Who, Body);
		}

		if ((Parts.size() == 2 && (Parts[1] == "menus" || Parts[1] == "apps")) || (Parts.size() == 3 && Parts[1] == "actions"))
		{
			return AnswerFirstScreens(Who, bPost, Parts, Body);
		}

		if (Parts.size() >= 2 && Parts[1] == "debug")
		{
			return AnswerDebug(Who, bPost, Parts, Body);
		}

		if (Parts.size() == 3 && Parts[1] == "sheets" && (Parts[2] == "read" || Parts[2] == "write"))
		{
			return AnswerSheets(bPost, Parts, Body);
		}

		if (Parts.size() <= 3)
		{
			return AnswerDescriptions(Who, bGet, Parts);
		}

		return AnswerAction(Who, bPost, Parts, Body);
	}

} // namespace Strata::Server

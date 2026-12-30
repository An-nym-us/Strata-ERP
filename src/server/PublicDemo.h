// What a public demo answers (src/access/PublicDemo.h says what one is): the requests that are open, by name. Everything
// else under /api is refused to everybody in the same words, before it is asked who they are.
#pragma once

#include "models/ModelClass.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerSettings.h"

#include <optional>
#include <string>
#include <vector>

namespace Strata::Server
{

	// The most bytes a request may bring in a public demo, whose visitors are not to fill its disk.
	inline constexpr size_t MostDemoBody = size_t{1} << 20U;

	// The most bytes one request writes to a public demo's database, all its calls together: a short request can name very many
	// records, and gives each of them the same long text (Core::FWorkMeasure).
	inline constexpr size_t MostDemoWritten = size_t{4} << 20U;

	// How many MB a public demo's database and files may take together (demo_disk_mb), until said otherwise.
	void LimitDemoDisk(int Megabytes);
	// The most bytes the files made for visitors may take, all of them together: exports, prints that are kept.
	int64_t MostDemoFiles() noexcept;
	// Before the work of a request or a background job, in a public demo: what it may write. Nothing when this is none.
	void LimitDemoWriting() noexcept;
	// The same before one action of it: none but `unlink` writes any more once the demo's part of the disk is full.
	void LimitDemoWriting(const FRequest& ClientRequest, const std::string& Action);

	// The refusal of a request that a public demo does not answer; nothing when it does, or this is no public demo. `Parts`:
	// of its path (SplitPath).
	std::optional<FReply> RefusedInPublicDemo(const std::string& Method, const std::vector<std::string>& Parts);
	// The same for an action on a model, whichever way it was asked (HTTP, JSON-RPC, a followed screen): throws an FProblem.
	void RequireOpenInPublicDemo(const Core::FModelClass& Model, const std::string& Action, const FJson& In);

	// The same refusal, thrown, for what a request may ask by another way than its path; nothing when this is no public demo.
	void RefuseInPublicDemo();
	// Whether a method may be called at all, by whatever model and however it was asked for.
	void RequireMethodOpenInPublicDemo(const std::string& Method);

	// Why a PostgreSQL user of whom Core::ReachesServerComputer is true is too much.
	inline constexpr const char* PowerfulUser = "the PostgreSQL user is a superuser, may make roles or replicate, or has one of PostgreSQL's own roles (pg_...), with which it may start programs or reach files on PostgreSQL's computer. Give Strata a user of its own (createuser), in db_user.";

	// What is still open in these settings that a public demo may not have, a sentence each; none: it may start. Those of the
	// server of one database behind the front door were asked of the front door.
	std::vector<std::string> LeftOpenBySettings(const FServerSettings& Settings);
	// The same of the database that is open now: what PostgreSQL lets its user do, and the administrator's password.
	std::vector<std::string> LeftOpenInDatabase(const FServerSettings& Settings);

} // namespace Strata::Server

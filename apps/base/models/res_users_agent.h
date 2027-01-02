// The AI agents that work for users: their keys, what each may do with an app, and what each did.
#pragma once

#include <base/models/res_users.h>

namespace Strata
{

	struct FResUsersAgentApp;

	// An AI agent that works for a user, and the key it connects with. No role changes it; src/login/Agents.cpp alone works
	// with it, and with the two below.
	struct FResUsersAgent : TModel<FResUsersAgent>
	{
		STRATA_MODEL_CLASS(FResUsersAgent)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.agent";
		static constexpr auto _description = "AI Agent";
		static constexpr auto _order = "id desc";

		FChar Name = Char("name").Required();
		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		// Eight characters of the key to find the row by, and the SHA-256 of all of it.
		FChar Index = Char("index").Size(8).Required().Index();
		FChar KeyHash = Char("key_hash").Required().Copy(false).Secret();
		FDatetime ExpirationDate = Datetime("expiration_date");
		// When somebody stopped it. It never works again.
		FDatetime Stopped = Datetime("stopped");
		TOne2many<FResUsersAgentApp> AppIds = One2many("app_ids", "res.users.agent.app", "agent_id").String("Apps");
	};

	// What an agent may do with the records of one app.
	struct FResUsersAgentApp : TModel<FResUsersAgentApp>
	{
		STRATA_MODEL_CLASS(FResUsersAgentApp)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.agent.app";
		static constexpr auto _description = "What an AI Agent May Touch";
		static constexpr auto _order = "app, id";

		TMany2one<FResUsersAgent> AgentId = Many2one("agent_id", "res.users.agent").Required().Index().OnDelete(Cascade);
		FChar App = Char("app").Required();
		FBoolean MayLook = Boolean("may_look").Default(false);
		FBoolean MayChange = Boolean("may_change").Default(false);
		FBoolean MayDelete = Boolean("may_delete").Default(false);

		FConstraint Once = Unique("agent_app_uniq", {"agent_id", "app"}, "Each app is ticked once.");
	};

	// What an agent did, or was refused, for its person to read. No values are kept, only what was touched.
	struct FResUsersAgentDeed : TModel<FResUsersAgentDeed>
	{
		STRATA_MODEL_CLASS(FResUsersAgentDeed)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.agent.deed";
		static constexpr auto _description = "What an AI Agent Did";
		static constexpr auto _order = "id desc";

		TMany2one<FResUsersAgent> AgentId = Many2one("agent_id", "res.users.agent").Required().Index().OnDelete(Cascade);
		FChar Tool = Char("tool").Required(); // as ServerMcp.cpp names it
		FChar Model = Char("model");
		FChar RecordIds = Char("record_ids").String("Records"); // "5, 7", of what was changed
		FChar Fields = Char("fields");                          // the fields that were given values, or the method called
		FInteger Records = Integer("records").Default(0);
		FInteger Times = Integer("times").Default(1);         // a day's looks and refusals of one kind are one line
		FBoolean Changed = Boolean("changed").Default(false); // something was changed by it: never joined with another
		FBoolean Refused = Boolean("refused").Default(false);
	};

} // namespace Strata

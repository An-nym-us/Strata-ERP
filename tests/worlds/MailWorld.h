// The world the tests of the chatter and of email start from. The apps "thide" and "tmail" are in AccessTests.cpp and MailTests.cpp.
#pragma once

#include "worlds/LoginWorld.h"

// The sales world with a session for each: sal and sam each see their own orders only, nia has no
// role, eva looks after the users; the manager sees every order.
struct FMailWorld : FLoginWorld
{
	Strata::Server::FHeaders AsSal{}, AsSam{}, AsNia{}, AsAdmin{};
	explicit FMailWorld(const FStrings& Apps = {"sale", "thide", "tmail"}) noexcept(false)
		: FLoginWorld(true, Apps)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			Strata::Base::Write(Env["res.users"].Browse({Sam}), Env.Vals({{"password", "sam's own password"}, {"must_change_password", false}}));
			const st_id Manager = Env.Ref("sale.group_sale_manager").Id();
			Strata::Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"group_ids", Strata::FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
		AsSal = MustLogIn("sal", SalPw);
		AsSam = MustLogIn("sam", "sam's own password");
		AsNia = MustLogIn("nia", NiaPw);
		AsAdmin = MustLogIn("admin", AdminPw);
	}
	FMailWorld(const FMailWorld&) = delete;
	FMailWorld& operator=(const FMailWorld&) = delete;
	FMailWorld(FMailWorld&&) = delete;
	FMailWorld& operator=(FMailWorld&&) = delete;
	~FMailWorld() = default;
	// What a call on records of a model gives; the arguments as they go over the wire.
	static FRemote Call(const Strata::Server::FHeaders& Who, const std::string& Model, const std::vector<st_id>& Ids, const std::string& Method, const FJsonDoc& Args = FJsonDoc::array())
	{
		return On(Who, Model, "call/" + Method, {{"ids", Ids}, {"args", Args}});
	}
	static FRemote Say(const Strata::Server::FHeaders& Who, st_id Order, const std::string& Text, const std::vector<st_id>& Named = {}, const char* Kind = "comment")
	{
		return Call(Who, "sale.order", {Order}, "message_post", {Text, Kind, Named});
	}
	// The messages of an order, the newest first, as `Who` reads them.
	static FJsonDoc Messages(const Strata::Server::FHeaders& Who, st_id Order)
	{
		return On(Who, "sale.order.message", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"res_id", "=", Order})})}, {"fields", {"kind", "body", "author_id", "mentions", "tracking", "edited_on", "activity"}}}).Body.at("records");
	}
	static FJsonDoc Inbox(const Strata::Server::FHeaders& Who, bool bUnread = true)
	{
		return FJsonDoc::parse(Call(Who, "mail.notification", {}, "inbox", {bUnread, 0}).Body.at("result").get<std::string>()).at("entries");
	}
	static FJsonDoc Tray(const Strata::Server::FHeaders& Who, const char* Today)
	{
		return FJsonDoc::parse(Call(Who, "mail.notification", {}, "systray", {Today}).Body.at("result").get<std::string>());
	}
	static bool Follows(st_id Order, st_id User)
	{
		bool bFollows = false;
		AsSystem([&](Strata::FEnv& Env)
		{ bFollows = Env["sale.order"].Browse({Order}).Related("message_follower_ids").Contains(User); });
		return bFollows;
	}
};

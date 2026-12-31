// What the tests of Studio's apps and of its dashboards share: things of one's own that are kept as versions, asked for as the editor
// does, the menus a person is sent, and apps and menus that come and go.
#pragma once

#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace StudioTests
{
	// ---- what is kept as versions, asked for as the editor does ----

	inline FRemote CallOf(const Strata::Server::FHeaders& Who, const std::string& Model, const std::string& Method, const std::vector<FJsonDoc>& Arguments = {})
	{
		return On(Who, Model, "call/" + Method, FJsonDoc{{"args", Arguments}});
	}
	// What a method that answers in JSON says, which must go well.
	inline FJsonDoc SaidIn(const FRemote& Got)
	{
		CHECK_EQ(Got.Error(), std::string());
		return Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc::object();
	}
	// Keeps a draft of a thing's content in place of the one they had. `Model`: that of its versions.
	inline FRemote KeepContent(const Strata::Server::FHeaders& Who, const std::string& Model, int64_t Thing, const FJsonDoc& Content)
	{
		FRemote Got = CallOf(Who, Model, "work_on", {Thing});
		if (Got.Status == 200)
		{
			const FJsonDoc Now = SaidIn(Got);
			Got = CallOf(Who, Model, "keep_draft", {Thing, Content.dump(), Now["published"], Now["draft"].is_null() ? FJsonDoc("") : Now["draft"]["mark"]});
		}
		return Got;
	}
	// Keeps and publishes it; what was refused, empty where nothing was.
	inline std::string PublishContent(const Strata::Server::FHeaders& Who, const std::string& Model, int64_t Thing, const FJsonDoc& Content)
	{
		const FRemote Kept = KeepContent(Who, Model, Thing, Content);
		if (Kept.Status != 200)
		{
			return Kept.Error();
		}
		return CallOf(Who, Model, "publish", {Thing, "", SaidIn(CallOf(Who, Model, "work_on", {Thing})).at("published")}).Error();
	}

	// ---- menus, as a client gets them ----

	// "Orders, Mine (Late, All), Customers"
	inline std::string Drawn(const FJsonDoc& Menus)
	{
		std::string Out;
		for (const FJsonDoc& One : Menus)
		{
			const std::string Below = Drawn(One["children"]);
			Out += (Out.empty() ? "" : ", ") + One["name"].get<std::string>() + (Below.empty() ? "" : " (" + Below + ")");
		}
		return Out;
	}
	// The menu of an app for this person, "-" where they are not sent the app.
	inline std::string MenuFor(const Strata::Server::FHeaders& Who, const std::string& App = "Sales")
	{
		const FRemote Got = AskAs(Who, "GET", "/api/menus");
		const auto Found = std::ranges::find_if(Got.Body, [&](const FJsonDoc& One)
		{ return One["name"] == App; });
		return Found == Got.Body.end() ? "-" : Drawn((*Found).at("children"));
	}
	// The menu of Sales: two groups everybody who sells sees, behind which the tests put entries, and one for its managers.
	inline constexpr const char* AtOrders = "sale.menu_sale_orders";
	inline constexpr const char* AtProducts = "sale.menu_sale_products";
	inline constexpr const char* OrdersShown = "Orders (Quotations, Orders, Customers)";
	inline constexpr const char* ProductsShown = "Products (Products)";
	inline constexpr const char* ReportingShown = "Reporting (Sales)";
	inline std::string Shown(const std::vector<std::string>& Entries)
	{
		std::string Out;
		for (const std::string& Entry : Entries)
		{
			Out += (Out.empty() ? "" : ", ") + Entry;
		}
		return Out;
	}

	// ---- the database ----

	inline int64_t CountOf(const char* Model)
	{
		int64_t Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{ Out = Strata::Base::SearchCount(Env[Model], Strata::FDomain().WithArchived()); });
		return Out;
	}
	inline st_id Called(const std::string& Name)
	{
		st_id Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{ Out = Env.Ref(Name).Id(); });
		return Out;
	}
	inline void WriteTo(const char* Model, st_id Id, const char* Field, const Strata::FValue& Value)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			Strata::Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
			Env.Commit();
		});
	}
	// `Parent` 0: an app of its own.
	inline st_id MakeMenu(const std::string& Name, st_id Parent, int64_t Sequence = 50, const Strata::FValue& Action = Strata::FValue())
	{
		st_id Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{
			Out = Strata::Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", Name}, {"parent_id", (Parent != 0) ? Strata::FValue::Ref(Parent) : Strata::FValue()}, {"sequence", Sequence}, {"action", Action}})).Id();
			Env.Commit();
		});
		return Out;
	}
	inline void Leave(const char* App)
	{
		std::string Why;
		CHECK(Strata::Host::Uninstall(App, Why));
		CHECK_EQ(Why, std::string());
	}
} // namespace StudioTests

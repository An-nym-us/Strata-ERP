// The world the Inventory tests start from (StockLocationTests.cpp, StockWarehouseTests.cpp).
#pragma once

#include "worlds/LoginWorld.h"

#include <algorithm>
#include <functional>
#include <string>

using FStockValues = std::initializer_list<std::pair<std::string_view, Strata::FValue>>;

// The menu of this name among some; none, when there is none.
inline const FJsonDoc* MenuNamed(const FJsonDoc& Menus, const char* Name)
{
	const auto Found = std::ranges::find_if(Menus, [Name](const FJsonDoc& Menu)
	{ return Menu.value("name", std::string()) == Name; });
	return Found == Menus.end() ? nullptr : &*Found;
}

// Whether a menu sits at the end of this way through the menus a user is sent.
inline bool HasMenu(const FJsonDoc& Menus, std::initializer_list<const char*> Way)
{
	std::reference_wrapper<const FJsonDoc> At = Menus;
	for (const char* Name : Way)
	{
		const FJsonDoc* const Next = MenuNamed(At, Name);
		if (Next == nullptr)
		{
			return false;
		}
		At = std::cref(Next->at("children"));
	}
	return true;
}

// What a refusal says, with the id that was asked for taken out: the answer for a record out of sight and the one for a
// record that never was may differ in nothing else.
inline std::string RefusalWithoutId(const FRemote& Answer, st_id Asked)
{
	std::string Said = Answer.Body.dump();
	const std::string Number = std::to_string(Asked);
	const auto IsDigitAt = [&](size_t At)
	{ return At < Said.size() && Said.at(At) >= '0' && Said.at(At) <= '9'; };
	for (size_t At = Said.find(Number); At != std::string::npos; At = Said.find(Number, At + 1))
	{
		if (!IsDigitAt(At + Number.size()) && (At == 0 || !IsDigitAt(At - 1))) // the whole number, not a part of another
		{
			Said.replace(At, Number.size(), "#");
		}
	}
	return Said;
}

// The login world with Inventory installed: Sal is an Inventory user, Nia is an internal user without Inventory, and
// admin is an Inventory administrator. The fixed locations are looked up by their data ids.
struct FLocationWorld : FLoginWorld
{
	Strata::Server::FHeaders AsAdmin{}, AsClerk{}, AsNobody{};
	st_id South = 0;

	FLocationWorld() noexcept(false)
		: FLoginWorld(true, {"sale", "thide", "stock"})
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			const st_id StockRole = Env.Ref("stock.group_stock_user").Id();
			const st_id UserRole = Env.Ref("base.group_user").Id();
			Strata::Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"group_ids", Strata::FValue::Ids(&StockRole, 1, ST_IDS_ADD)}}));
			const std::vector<st_id> Held = Env["res.users"].Browse({Nia}).Related("group_ids").Ids();
			if (std::ranges::find(Held, UserRole) == Held.end())
			{
				Strata::Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", Strata::FValue::Ids(&UserRole, 1, ST_IDS_ADD)}}));
			}
			South = Strata::Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", Strata::FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
			Strata::Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"company_ids", Strata::FValue::Ids(&South, 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
		AsAdmin = MustLogIn("admin", AdminPw);
		AsClerk = MustLogIn("sal", SalPw);
		AsNobody = MustLogIn("nia", NiaPw);
		CHECK(!AsAdmin.empty() && !AsClerk.empty() && !AsNobody.empty());
	}
	FLocationWorld(const FLocationWorld&) = delete;
	FLocationWorld& operator=(const FLocationWorld&) = delete;
	FLocationWorld(FLocationWorld&&) = delete;
	FLocationWorld& operator=(FLocationWorld&&) = delete;
	~FLocationWorld() = default;

	// Switches parts of Inventory on or off, on the settings' screen: {"group_tracking_lot": true}.
	void SwitchParts(const FJsonDoc& Parts) const
	{
		CHECK_EQ(On(AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({Parts})}}).Status, 200);
	}

	// A record made as the system, from the values given.
	static st_id Make(const char* Model, FStockValues Values)
	{
		st_id Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{
			Out = Strata::Base::Create(Env[Model], Env.Vals(Values)).Id();
			Env.Commit();
		});
		return Out;
	}

	// A location made through the API by one user.
	static st_id MakeLocation(const Strata::Server::FHeaders& Who, const char* Name, st_id Parent = 0)
	{
		FJsonDoc Values{{"name", Name}};
		if (Parent != 0)
		{
			Values["location_id"] = Parent;
		}
		const FRemote Made = On(Who, "stock.location", "create", FJsonDoc{{"values", Values}});
		if (Made.Status != 200)
		{
			Fail(__FILE__, __LINE__, "stock.location create answered " + std::to_string(Made.Status) + ": " + Made.Body.dump());
		}
		CHECK_EQ(Made.Status, 200);
		return Made.Body["id"].get<st_id>();
	}

	// The complete name of a location as one user reads it.
	static std::string CompleteName(const Strata::Server::FHeaders& Who, st_id Id)
	{
		const FRemote Seen = On(Who, "stock.location", "read", FJsonDoc{{"ids", {Id}}, {"fields", {"name", "complete_name", "location_id"}}});
		CHECK_EQ(Seen.Status, 200);
		return Seen.Body["records"][0]["complete_name"].get<std::string>();
	}

	// The screens of a model as one user is sent them.
	static std::string Screen(const Strata::Server::FHeaders& Who, const char* Model, const char* Kind)
	{
		const FRemote Got = On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}});
		CHECK_EQ(Got.Status, 200);
		if (!Got.Body["views"].is_object() || !Got.Body["views"].contains(Kind) || !Got.Body["views"][Kind].is_object())
		{
			Fail(__FILE__, __LINE__, std::string(Model) + " " + Kind + ": " + Got.Body.dump());
			return {};
		}
		return Got.Body["views"][Kind].value("arch", std::string());
	}
};

// What a new database starts with that is not in a data file, because people change it: which currencies are in use, the
// countries, the first company, the system user and the first administrator; and the public user, kept as base ships it.
#include "mounting/FirstInstall.h"
#include "Strata/Base.h"
#include "base/BaseApp.h"
#include "base/models/ir_model.h"
#include "base/models/ir_notice.h"
#include "login/FirstLogin.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	void BaseFirstInstall(const Strata::FEnv& Env)
	{
		// Every currency is there to pick from; two are in use to begin with.
		const FRecordset Unused = Base::Search(Env["res.currency"], FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "USD"}} && FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "EUR"}});
		if (!Unused.IsEmpty())
		{
			Base::Write(Unused, Env.Vals({{"active", false}}));
		}
		if (Base::SearchCount(Env["res.country"], FDomain()) == 0)
		{
			MakeCountries(Env);
		}
		// The first company, and its own contact (Odoo's base.main_partner).
		if (Env.Ref("base.main_company", false).IsEmpty())
		{
			const FRecordset Partner = Base::Create(Env["res.partner"], Env.Vals({{"name", "My Company"}}));
			FIrModelData::Assign(Env, "base.main_partner", Partner);
			const FRecordset Company = Base::Create(Env["res.company"], Env.Vals({{"name", "My Company"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}, {"partner_id", FValue::Ref(Partner.Id())}}));
			FIrModelData::Assign(Env, "base.main_company", Company);
		}
	}

	bool NeedsBaseUsers(const Strata::FEnv& Env)
	{
		const FRecordset Users = Env["res.users"];
		if (Base::Search(Users, FDomain{}.WithArchived().Limit(1)).IsEmpty())
		{
			return true;
		}
		if (Base::Search(Users, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = int64_t{1}}}.WithArchived()).IsEmpty())
		{
			throw FError("the database has users but not the system user (id 1, base.user_root), whom everything the system does names; "
			             "it cannot be opened until res_users has it back");
		}
		return false;
	}

	void BaseUsers(FEnv& Env)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		if (!NeedsBaseUsers(AppEnv))
		{
			return;
		}
		const st_id Company = AppEnv.Ref("base.main_company").Id();
		// Made in code, not in a data file: data files follow their file at every upgrade, which
		// would set the administrator's password back to "admin".
		const auto Make = [&](std::string_view Id, st_id Want, FVals Partner, FVals User)
		{
			const FRecordset Contact = Base::Create(AppEnv["res.partner"], Partner);
			FIrModelData::Assign(AppEnv, "base.partner_" + std::string(Id), Contact);
			User.Set("partner_id", FValue::Ref(Contact.Id()));
			User.Set("company_id", FValue::Ref(Company));
			User.Set("company_ids", FValue::Ids({Company}));
			const FRecordset Made = Base::Create(AppEnv["res.users"], User);
			if (Made.Id() != Want)
			{ // uid 1 passes every check: it must be the system user and no one else
				throw FError("the user base.user_" + std::string(Id) + " was given id " + std::to_string(Made.Id()) + " instead of " + std::to_string(Want) +
				             "; res_users must be empty when base makes its users");
			}
			FIrModelData::Assign(AppEnv, "base.user_" + std::string(Id), Made);
		};
		// The system itself: no password and archived, so it can never log in.
		Make("root", 1, AppEnv.Vals({{"name", "System"}, {"active", false}}), AppEnv.Vals({{"login", "__system__"}, {"active", false}}));
		Env.SetWho(FPrincipal{});                                  // from here on, what is made is made by the system user
		Make("admin", 2, AppEnv.Vals({{"name", "Administrator"}}), // their contacts are every company's: no company is listed on them
		     AppEnv.Vals({{"login", "admin"}, {"password", Auth::StartingPassword}, {"must_change_password", true}, {"group_ids", FValue::Ids({AppEnv.Ref("base.group_system").Id(), AppEnv.Ref("base.group_partner_manager").Id(), AppEnv.Ref("base.group_allow_export").Id()})}}));
	}

	namespace
	{
		// The values that make a user the public's, as base makes it: every company, those put away too and those made
		// later (all_companies), as each company's published pages are for everyone.
		FVals AsPublicUser(const Strata::FEnv& AppEnv, const FRecordset& Contact)
		{
			const std::vector<st_id> Companies = Base::Search(AppEnv["res.company"], FDomain().WithArchived()).Ids();
			return AppEnv.Vals({{"active", false}, {"share", true}, {"partner_id", FValue::Ref(Contact.Id())}, {"company_ids", FValue::Ids(Companies)}, {"all_companies", true}});
		}

		// The public user's contact, made again where its row is gone.
		FRecordset PublicContact(const Strata::FEnv& AppEnv)
		{
			FRecordset Contact = AppEnv.Ref("base.partner_public", false).Exists();
			if (Contact.IsEmpty())
			{
				Contact = Base::Create(AppEnv["res.partner"], AppEnv.Vals({{"name", "Public user"}, {"active", false}}));
				FIrModelData::Assign(AppEnv, "base.partner_public", Contact);
			}
			return Contact;
		}

		// A user with the login '__public__' is taken for base's own only if the system made it: before logins that begin
		// with '__' were the system's (base 1.2), whoever managed users could give that one to a person. The administrator (2) is
		// a person, too, whom the system made. The system user is asked for by number, as its external id may be lost as well.
		void RequireMadeBySystem(const FRecordset& Found)
		{
			// Empty: whoever made it was deleted since, so it is a person's as well. The system user, who made base's own, stays.
			if (Found.Get("create_uid").AsInt() != 1 || Found.Id() == 2)
			{
				throw FError("the user '" + std::string(Found.Get("name").AsStr()) + "' (id " + std::to_string(Found.Id()) + ") has the login '__public__', which base keeps for the public user: give that user another login on the build before this one, then start this one again");
			}
		}

		// The public user, found or made where base.user_public names nobody; what was done, in words for the operator
		// (nothing when it was made, as in every new database). A row with the login '__public__' that the system made is
		// base's own: nobody but the system gives a login that begins with '__' (res_users.cpp), so a lost external id is
		// given back to it.
		std::string FindOrMakePublicUser(FEnv& Env)
		{
			const Strata::FEnv AppEnv(&Env.Abi);
			const auto IsThere = [&]
			{ return !AppEnv.Ref("base.user_public", false).Exists().IsEmpty(); };
			if (IsThere())
			{
				return {};
			}
			// access: the system's own; of two servers starting together the second waits here and finds the user made
			Env.Store().LockKey("base.user_public");
			if (IsThere())
			{
				return {};
			}
			const FRecordset Contact = PublicContact(AppEnv);
			const FRecordset Found = Base::Search(AppEnv["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = "__public__"}}.WithArchived());
			if (!Found.IsEmpty())
			{
				RequireMadeBySystem(Found);
				Base::Write(Found, AsPublicUser(AppEnv, Contact));
				FIrModelData::Assign(AppEnv, "base.user_public", Found);
				return "its external id was lost and was given back to the user '__public__', archived, with every company and its own contact";
			}
			const std::vector<st_id> Roles{AppEnv.Ref("base.group_public").Id()}; // FValue::Ids keeps no copy: the list lives here
			FVals Values = AsPublicUser(AppEnv, Contact);
			Values.Set("name", FValue(std::string_view("Public user")));
			Values.Set("login", FValue(std::string_view("__public__")));
			Values.Set("company_id", FValue::Ref(AppEnv.Ref("base.main_company").Id()));
			Values.Set("group_ids", FValue::Ids(Roles));
			FIrModelData::Assign(AppEnv, "base.user_public", Base::Create(AppEnv["res.users"], Values));
			return {};
		}

		// "a, b, c"
		std::string Listed(const std::vector<std::string>& Parts)
		{
			std::string Out;
			for (const std::string& One : Parts)
			{
				Out += (Out.empty() ? "" : ", ") + One;
			}
			return Out;
		}

		// What the public user holds beyond the Public role, or lacks of it, in words for the operator.
		std::vector<std::string> PublicUserExtras(const FRecordset& Public, const FRecordset& Shipped)
		{
			const FRecordset Held = Public.Related("group_ids");
			const FRecordset Limits = Public.Related("role_limit_ids");
			std::vector<std::string> Taken;
			for (uint32_t Index = 0; Index < Held.Num(); ++Index)
			{
				if (Held.Id(Index) != Shipped.Id())
				{
					Taken.push_back("the role '" + std::string(Held[Index].Get("full_name").AsStr()) + "' taken away");
				}
			}
			if (!Held.Contains(Shipped.Id()))
			{
				Taken.emplace_back("the role 'Public' given back");
			}
			for (uint32_t Index = 0; Index < Limits.Num(); ++Index)
			{
				Taken.push_back("a limit of the role '" + std::string(Limits[Index].Related("group_id").Get("full_name").AsStr()) + "' to some companies taken away");
			}
			if (!Public.Get("password").AsStr().empty())
			{
				Taken.emplace_back("a password taken away");
			}
			if (Public.Get("must_change_password").AsBool()) // left by whoever gave it one
			{
				Taken.emplace_back("the demand for a new password taken away");
			}
			return Taken;
		}

		// What the Public role is built on, which comes with it to every stranger and is left as it is (ROADMAP 458).
		std::string PublicRoleBases(const FRecordset& Shipped)
		{
			const FRecordset Bases = Shipped.Related("implied_ids");
			std::vector<std::string> Names;
			Names.reserve(Bases.Num());
			for (uint32_t Index = 0; Index < Bases.Num(); ++Index)
			{
				Names.push_back("'" + std::string(Bases[Index].Get("full_name").AsStr()) + "'");
			}
			return Names.empty() ? std::string() : "The role 'Public' is built on " + Listed(Names) + ": left as it is, as whether an app may do so waits for the owner (ROADMAP 458).";
		}

		// Tells the operator what of the public user was put back (`Taken`) and what was left as it is; nothing to say: nothing.
		void TellOfPublicUser(const Strata::FEnv& AppEnv, const std::vector<std::string>& Taken, const std::string& LeftAsIs)
		{
			if (Taken.empty() && LeftAsIs.empty())
			{
				return;
			}
			const std::string PutBack = Taken.empty() ? std::string() : "The public user (base.user_public), as whom whoever is not logged in works, was not as base ships it, and was put back: " + Listed(Taken) + ".";
			const std::string Text = PutBack + (PutBack.empty() || LeftAsIs.empty() ? "" : " ") + LeftAsIs;
			std::cerr << "strata: " << Text << "\n";
			Base::NoteForOperator(AppEnv, "server", "base.user_public", Text);
		}
	} // namespace

	void PublicUser(FEnv& Env)
	{
		if (const std::string Found = FindOrMakePublicUser(Env); !Found.empty())
		{
			TellOfPublicUser(Strata::FEnv(&Env.Abi), {Found}, {}); // the look at the end of the sync finds nothing amiss any more (680)
		}
	}

	void KeepPublicUserAsShipped(FEnv& Env)
	{
		std::vector<std::string> Taken;
		if (std::string Found = FindOrMakePublicUser(Env); !Found.empty())
		{
			Taken.push_back(std::move(Found));
		}
		const Strata::FEnv AppEnv(&Env.Abi);
		const FRecordset Public = AppEnv.Ref("base.user_public");
		const FRecordset Shipped = AppEnv.Ref("base.group_public");
		// access: the system's own repair; the row is taken first, so that of two servers starting together the second
		// reads what the first left, and finds nothing to do
		Env.Store().LockRow("res_users", Public.Id());
		const std::vector<std::string> Extras = PublicUserExtras(Public, Shipped);
		Taken.insert(Taken.end(), Extras.begin(), Extras.end());
		if (!Extras.empty())
		{
			Base::Unlink(Public.Related("role_limit_ids"));
			Base::Write(Public, AppEnv.Vals({{"group_ids", FValue::Ids({Shipped.Id()})}, {"password", ""}, {"must_change_password", false}}));
		}
		TellOfPublicUser(AppEnv, Taken, PublicRoleBases(Shipped));
	}

} // namespace Strata::Core

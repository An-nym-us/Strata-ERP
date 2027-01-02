// Who logs in: users, the keys scripts log in with instead of a password, and what was done to the way a user logs in.
#pragma once

#include <base/models/res_company.h>

#include <algorithm>
#include <set>

namespace Strata
{

	// class Users(models.Model):
	//     _name = 'res.users'
	//     _inherits = {'res.partner': 'partner_id'}
	//
	// Someone who logs in. A user is a contact: the name, email and the rest are
	// kept on the linked res.partner. User 1 (base.user_root, "__system__") is the
	// system itself and never logs in; base.user_admin is made with the password
	// "admin", which must be changed at the first login.
	struct FResUsers : TModel<FResUsers>
	{
		STRATA_MODEL_CLASS(FResUsers)
		static constexpr auto _name = "res.users";
		static constexpr auto _description = "User";
		// Odoo orders by "name, login"; name is kept on the contact, and a search cannot yet be ordered by a linked record's field.
		static constexpr auto _order = "name, login";
		static constexpr auto _rec_name = "name";
		static constexpr std::pair _inherits{"res.partner", "partner_id"};

		TMany2one<FResPartner> PartnerId = Many2one("partner_id", "res.partner").String("Related Partner").Required().OnDelete(Restrict).Index();
		FChar Login = Char("login").Required().Help("Used to log into the system");
		// The kept text (Argon2id, or an imported Odoo hash), never the password itself.
		FChar Password = Char("password").Copy(false).Secret().Help("Keep empty if you don't want the user to be able to connect on the system.");
		FBoolean Active = Boolean("active").Default(true);
		// Only who manages users is told it: a colleague in two companies may start in one the reader knows nothing of.
		TMany2one<FResCompany> CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company").Groups("base.group_erp_manager").Help("The default company for this user.");
		FMany2many CompanyIds = Many2many("company_ids", "res.company").Relation("res_company_users_rel", "user_id", "cid").String("Companies");
		// Strata's own (the owner, 2026-12-12): the user works in every company, also those made
		// later, so that no list kept by hand locks a person out of one. Only the Settings role sets it.
		FBoolean AllCompanies = Boolean("all_companies").String("All Companies").Default(false).Help("The user works in every company, also those created later. Only the Settings role can change it.");
		// The roles the user holds, as stored: roles they are built on count as held too.
		FMany2many GroupIds = Many2many("group_ids", "res.groups").Relation("res_groups_users_rel", "uid", "gid").String("Groups");
		// Those that count in chosen companies only. A copy of the user is held to them too.
		FOne2many RoleLimitIds = One2many("role_limit_ids", "res.groups.limit", "user_id").String("Roles that count in some companies only").Copy(true);
		FBoolean Share = Boolean("share").String("Share User").Default(false).Help("External user with limited access, created only for the purpose of sharing data.");
		// Strata's own: set on base.user_admin, whose first password everyone knows. Only who manages users is told whose password
		// somebody else knows; everybody hears of their own when they log in.
		FBoolean MustChangePassword = Boolean("must_change_password").Default(false).Readonly().Groups("base.group_erp_manager").Help("The user is asked for a new password at the next login and can do nothing else until then.");
		// Strata's own (problem 482): where the links to choose a password go is not for whoever may write contacts to say.
		// The first address of the user's contact counts when who manages users wrote it; any later one, whoever wrote it, waits
		// until who manages users confirms it with their own password, and links and notices keep going to the address before
		// (EmailInUse; kept by login_address.cpp). That one waits is shown to who manages users, and to the user themself on their
		// account page. The address before is no secret: whoever reads the contact finds it in its history, as it was.
		FBoolean EmailAwaitsConfirmation = Boolean("email_awaits_confirmation").String("E-mail address awaits confirmation").Default(false).Readonly().Copy(false).Groups("base.group_erp_manager").Help("The user's e-mail address was changed. Letters from Strata, links to choose a password among them, keep going to the address before until someone who manages users confirms the new one with their own password.");
		FChar EmailUntilConfirmed = Char("email_until_confirmed").String("Letters still go to").Readonly().Copy(false).Groups("base.group_erp_manager").Help("The e-mail address before it was changed. Empty: no letter goes out until the new address is confirmed.");

		FConstraint LoginKey = Unique("login_key", {"login"}, "You can not have two users with the same login!");

		// Not Odoo's, where every employee reads every user: a person reads the users who work in a
		// company that person is working in, themself among them; who manages users reads them all
		// (the owner, 2026-12-12). A user's contact stays everyone's, as in Odoo.
		FRecordRule EmployeeRule = Rule("res_users_rule_employee", FLocText("Base", "RuleUsersShared", "Users of the companies the user works in"),
		                                FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = UserCompanies}})
		                               .OnFor({"base.group_user"});
		FRecordRule ManagerRule = Rule("res_users_rule_erp_manager", FLocText("Base", "RuleUsersAll", "Every user"), FDomain()).OnFor({"base.group_erp_manager"});

		// The companies any of `Users` works in, each once.
		static std::vector<st_id> CompaniesOf(const FRecordset& Users)
		{
			std::set<st_id> Found;
			const FRecordset All = Users.Sudo();
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const std::vector<st_id> Theirs = All[Index].Related("company_ids").Ids();
				Found.insert(Theirs.begin(), Theirs.end());
			}
			std::vector<st_id> Out(Found.begin(), Found.end());
			return Out;
		}
		// Gives those of `Users` with "All companies" ticked every company they do not have.
		static void GiveAllCompanies(const FRecordset& Users)
		{
			const FRecordset All = Users.Sudo();
			const std::vector<st_id> Companies = Base::Search(All.Env()["res.company"], FDomain()).Ids();
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const std::vector<st_id> Has = All[Index].Related("company_ids").Ids();
				std::vector<st_id> Missing;
				std::ranges::copy_if(Companies, std::back_inserter(Missing), [&](st_id Company)
				{ return std::ranges::find(Has, Company) == Has.end(); });
				if (!Missing.empty() && All[Index].Get("all_companies").AsBool())
				{
					Base::Write(All[Index], All.Env().Vals({{"company_ids", FValue::Ids(Missing.data(), NumberAs<uint32_t>(Missing.size()), ST_IDS_ADD)}}));
				}
			}
		}
		// Where Strata writes to this user (a link to choose a password, a notice), and the answers to their letters: the
		// address of their contact, or, while that one awaits confirmation, the address before it. Empty: nowhere.
		static std::string EmailInUse(const FRecordset& User)
		{
			const FRecordset Kept = User.Sudo();
			const FValue Address = Kept.Get(Kept.Get("email_awaits_confirmation").AsBool() ? "email_until_confirmed" : "email");
			return Address.IsNull() ? std::string() : std::string(Address.AsStr());
		}
		// The picture of whoever asks, as each person chooses it for themselves: the file `File`, or none.
		STRATA_METHOD("change_own_picture", ChangeOwnPicture)
		void ChangeOwnPicture_Implementation(FValue File)
		{
			Base::Write(Env().Sudo()["res.users"].Browse({Env().Uid()}), Env().Vals({{"image_1920", File}}));
		}
		// Who works everywhere is for the Settings role to say: `Vals` may not change it for anyone else.
		static void RequireMayTick(const FRecordset& Users, const FVals& Vals)
		{
			const FEnv Env = Users.Env();
			// untested (without "Env.IsSudo()"): the system holds every role; only code working under sudo for somebody else would show it
			if (!Vals.Has("all_companies") || Env.IsSudo() || Env.HasGroup("base.group_system"))
			{
				return;
			}
			const bool bWanted = Vals.Get("all_companies").AsBool();
			const FRecordset All = Users.Sudo();
			bool bChanges = All.IsEmpty() && bWanted; // a new user
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				bChanges = bChanges || All[Index].Get("all_companies").AsBool() != bWanted;
			}
			if (bChanges)
			{
				throw FAccessError(FLocText("Base", "AllCompaniesBySettings", "Only the Settings role can change \"All companies\"."));
			}
		}

		// A change to who works where, or to who is active: the ticked keep every company, and no
		// company that had somebody is left with nobody.
		STRATA_METHOD("write", OnWrite)
		bool OnWrite_Implementation(FSuper Super, FVals Vals)
		{
			// untested (always so; never so): looking after the companies at every change of a user would only take longer
			const bool bWhere = Vals.Has("company_ids") || Vals.Has("active") || Vals.Has("all_companies");
			if (!bWhere) // untested (never so): as above
			{
				return Super(Vals);
			}
			// Before anything of them is read as the system: else what is refused would tell a user they may not see from none (489).
			CheckAccess(EPerm::Write);
			RequireMayTick(*this, Vals);
			bool bDone = false;
			Env().Atomic([&]
			{
				const std::vector<st_id> Before = Env().IsSudo() ? std::vector<st_id>() : FResCompany::CompaniesWithPeople(Env().Sudo(), CompaniesOf(*this));
				bDone = Super(Vals);
				GiveAllCompanies(*this);
				FResCompany::RequireStaffed(Env().Sudo(), Before);
			});
			return bDone;
		}

		// A user made without a list of companies works in their own company. (Odoo starts the
		// list at the maker's current company and then refuses a user whose company is another.)
		STRATA_METHOD("create", OnCreate)
		FRecordset OnCreate_Implementation(FSuper Super, FVals Vals)
		{
			RequireMayTick(Env()["res.users"], Vals);
			if (Vals.Get("company_ids").IsNull())
			{
				const FValue Own = Vals.Get("company_id").IsNull() ? Base::DefaultCompany(Env()["res.users"]) : Vals.Get("company_id");
				if (!Own.IsNull())
				{
					Vals.Set("company_ids", FValue::Ids({Own.AsInt()}));
				}
			}
			const FRecordset Made = Super(Vals);
			GiveAllCompanies(Made);
			return Made;
		}

		// Sends the user a link to choose a password: `Address` is the whole link, `Kind` "invite" or "reset". Base sends no
		// letters, so false: whoever asked is given the link to pass on. The mail app sends it when it has a server to. Who
		// answers true ends the user's earlier links once the letter went out, and this one when it did not; whoever is to
		// hear of that is named by "password_link_by" in the context.
		STRATA_METHOD("_send_password_link", SendPasswordLink)
		bool SendPasswordLink_Implementation(std::string_view Address, std::string_view Kind) noexcept(false)
		{
			(void)Address, (void)Kind;
			return false;
		}
		// Tells whoever reads `Former`, where this user's links to choose a password went until now, that another address counts:
		// had somebody taken the login over, its owner hears of it there. Base sends no letters.
		STRATA_METHOD("_send_address_changed", SendAddressChanged)
		void SendAddressChanged_Implementation(std::string_view Former) noexcept(false)
		{
			(void)Former;
		}
		// Whether a link to choose a password can go out by mail: only then does the login page offer one to who forgot theirs.
		STRATA_METHOD("_sends_password_links", SendsPasswordLinks)
		bool SendsPasswordLinks_Implementation() noexcept(false)
		{
			return false;
		}

		// Odoo's _check_company: a user's own company is one of the companies they work in. So a
		// company taken away from a user is really gone: it cannot stay behind as their own.
		STRATA_CONSTRAINS("_check_company", CheckOwnCompany, "company_id", "company_ids", "active")
		void CheckOwnCompany_Implementation()
		{
			const FRecordset All = Sudo(); // what the user has, not what the person saving may see of it
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				RequireWorksInOwnCompany(All[Index]);
			}
		}
	};

	// class APIKeys(models.Model):
	//     _name = 'res.users.apikeys'
	//
	// A key a script logs in with instead of a password. The key is shown once
	// when it is made; only `index` (its first 8 characters, to find the row) and
	// a hash of it are kept.
	struct FResUsersApikeys : TModel<FResUsersApikeys>
	{
		STRATA_MODEL_CLASS(FResUsersApikeys)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.apikeys";
		static constexpr auto _description = "Users API Keys";
		static constexpr auto _order = "id";

		FChar Name = Char("name").String("Description").Required();
		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		FChar Scope = Char("scope");
		FChar Index = Char("index").Size(8).Required().Index();
		// "$sha256$<hex>" for keys made here; a key brought over from Odoo keeps its passlib text.
		FChar Key = Char("key").Required().Copy(false).Secret();
		FDatetime ExpirationDate = Datetime("expiration_date");
	};

	// What was done to the way a user logs in, for them and whoever manages users to see.
	struct FResUsersHistory : TModel<FResUsersHistory>
	{
		STRATA_MODEL_CLASS(FResUsersHistory)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.history";
		static constexpr auto _description = "User Login History";
		static constexpr auto _order = "id desc";

		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		TMany2one<FResUsers> ById = Many2one("by_id", "res.users").String("Done by");
		FSelection What = Selection("what", {{"two_factor_on", "Two-factor login switched on"}, {"two_factor_off", "Two-factor login switched off"}, {"codes_made", "New backup codes made"}, {"code_used", "A backup code was used"}, {"codes_wrong", "Wrong codes were typed again and again"}, {"passkey_made", "Passkey made"}, {"passkey_removed", "Passkey taken away"}, {"agent_made", "AI agent made"}, {"agent_changed", "What an AI agent may touch changed"}, {"agent_stopped", "AI agent stopped"}, {"password_changed", "Password changed"}, {"password_given", "Password given by somebody else"}, {"password_set", "Password set on the server itself"}, {"password_link_made", "Link to choose a password made by somebody else"}, {"password_link_asked", "Link to choose a password asked for from the login page"}, {"password_by_link", "Password chosen with a link"}, {"key_made", "API key made"}, {"key_revoked", "API key taken away"}, {"login_ended", "A login ended from the list of logins"}, {"password_link_ended", "Link to choose a password taken back by somebody else"}, {"email_changed", "E-mail address changed; letters keep going to the address before"}, {"email_confirmed", "E-mail address set or confirmed"}}).Required();
	};

	namespace Base
	{
		// The e-mail address of this user, as whoever manages users (`By`) saw it, counts for the links to choose a password from
		// now on, and those made before open nothing. False, and nothing done, when the address is another one by now. It asks
		// for no right and no password: only Auth::ConfirmAddress calls it, which does.
		inline constexpr TMethod<bool(std::string_view, int64_t)> ConfirmEmail{"_confirm_email"};
	} // namespace Base

} // namespace Strata

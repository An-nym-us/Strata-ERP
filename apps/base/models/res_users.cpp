// What happens when users are made, changed and deleted: the system user stays as it is, a password is kept as its hash
// only, and who gets another password or is archived is logged out.
#include "Strata/Base.h"
#include "base/models/res_company.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include "access/Access.h"
#include "base/BaseParts.h"
#include "basics/Crypto.h"
#include <base/models/res_users.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The system user (id 1) stays as base made it: every record the system makes names it as its
		// maker, and it passes every check. No one deletes it or makes it active (Odoo refuses both
		// for SUPERUSER_ID), only the system changes it at all, and it is never given a password, so
		// it can never log in. Its contact and the roles it holds are kept the same way (res_partner.cpp,
		// and the roles' side in src/access/ShippedRecords.cpp).
		void KeepSystemUser(const FRecordset& Users, const FVals* Vals)
		{
			if (!Users.Contains(1))
			{
				return;
			}
			if (Vals == nullptr)
			{
				throw FError("the system user (base.user_root) cannot be deleted: it is the maker of what the system makes");
			}
			RequireSystemForRoot(Users.RawEnv());
			if (Vals->Has("password"))
			{
				throw FError("the system user (base.user_root) never logs in: it cannot be given a password");
			}
			if (Vals->Has("active") && Vals->Get("active").AsBool())
			{
				throw FError("the system user (base.user_root) never logs in: it stays archived");
			}
		}

		// The public user stays as base made it (Odoo refuses the same): archived, without a password or a
		// login of anyone's choosing, with the Public role alone, its own contact and every company. Whoever is not logged
		// in works as it, so a role given to it would be given to every stranger. Only the system changes it, and nobody
		// deletes it, the system neither (as the system user). Its company_id is not kept: whether a stranger's company
		// may be changed by whoever manages users waits for the owner (ROADMAP 630).
		void KeepPublicUser(const FRecordset& Users, const FVals* Vals)
		{
			const FRecordset Public = Users.Env().Sudo().Ref("base.user_public", false);
			if (!Users.Contains(Public.Id())) // none before base has made it: no id is 0
			{
				return;
			}
			if (Vals == nullptr)
			{
				throw FError("the public user (base.user_public) cannot be deleted: whoever is not logged in works as it");
			}
			for (const char* Kept : {"password", "login", "group_ids", "active", "share", "partner_id", "all_companies"})
			{
				if (Vals->Has(Kept))
				{
					RequireSystemForPublic(Users.RawEnv());
				}
			}
		}

		// Logins that begin with '__' are the system's own (__system__, __public__): only the system gives one, so that a
		// user found by such a login is base's (FirstInstall.cpp finds the public user so where its external id is lost).
		void KeepSystemLogins(const st_env* Env, const FVals& Vals)
		{
			if (Vals.Get("login").AsStr().starts_with("__") && !IsSuperuser(Env))
			{
				throw FError("a login that begins with '__' is the system's own: choose another");
			}
		}

		// A password given to a user is kept as its hash, never as itself (Odoo's _set_password):
		// whoever writes `password`, from any app, writes the password.
		void KeepPasswordHashed(FVals& Vals)
		{
			if (Vals.Has("password"))
			{
				const std::string Given(Vals.Get("password").AsStr());
				Vals.Set("password", Given.empty() ? FValue() : FValue(Crypto::HashPassword(Given)));
			}
		}

		// A user whose password changes, or who is archived, is logged out everywhere: a session
		// someone else got hold of does not outlive the password it was opened with. The browsers
		// the user logged in from are strangers again, too. Wrong codes typed by somebody who knew the old
		// password are forgotten, and a link to choose a password made before is no key any more (review S8). Comes after
		// the write, which keeps a login under way waiting until all of it is done.
		// review: all that has to end with a password: whether program keys, passkeys and connected mailboxes are ended or refused elsewhere
		void EndSessions(const FRecordset& Users, const FVals& Vals)
		{
			if (!Vals.Has("password") && (!Vals.Has("active") || Vals.Get("active").AsBool()))
			{
				return;
			}
			const FRecordset Open = Base::Search(Users.Env().Sudo()["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Users)}});
			if (!Open.IsEmpty())
			{
				Base::Unlink(Open);
			}
			const FRecordset Links = Base::Search(Users.Env().Sudo()["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Users)}});
			if (!Links.IsEmpty())
			{
				Base::Unlink(Links);
			}
			const FRecordset Codes = Base::Search(Users.Env().Sudo()["res.users.twofactor"], FDomain{{.Field = "user_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Users)}, {.Field = "wrong_codes", .OperatorCode = ST_GT, .Value = FValue(int64_t{0})}});
			Base::Write(Codes, Codes.Env().Vals({{"wrong_codes", int64_t{0}}}));
		}

		// Keeps the contact a user is made on to this work, as tying one there does: whoever writes its address meanwhile waits,
		// and finds the user there. Without it the new user's links would go to an address nobody who manages users saw.
		void KeepContactOfNew(const FRecordset& Users, const FVals& Vals)
		{
			const st_id Contact = Vals.Get("partner_id").AsInt();
			if (Contact == 0) // untested (never so): there is then no contact to keep
			{
				return;
			}
			Users.CheckAccess(EPerm::Create); // untested (left out): making the user asks it too; asked first, nobody waits for who is refused
			Users.Env().Sudo()["res.partner"].Browse({Contact}).Exists().LockForChange();
		}

		// res.users' create. A password or a login the defaults give (a default_password in the context, say)
		// is given too: it is taken into the values first, so a password is hashed like one (Odoo runs
		// _set_password on defaults as well) and a login is one only the system may begin with '__'.
		// default_get itself still gives them as they are, for a form.
		FRecordset CreateUsers(const TCall<FRecordset(FVals)>& Self, FVals Vals)
		{
			for (const char* Field : {"password", "login", "partner_id"}) // a default login (default_login) meets KeepSystemLogins too, a default contact KeepContactOfNew
			{
				if (Vals.Has(Field))
				{
					continue;
				}
				if (const FVals Defaults = Base::DefaultGet(Self.Browse(nullptr, 0)); Defaults.Has(Field)) // a null of ours would stay in the caller's values
				{
					Vals.Set(Field, Defaults.Get(Field));
				}
			}
			KeepSystemLogins(Self.Env().Raw(), Vals);
			KeepPasswordHashed(Vals);
			KeepContactOfNew(Self, Vals);
			return Self.Super(Vals);
		}

		// The write itself. A password written to several users is hashed for each of them (each
		// hash salted on its own, as Odoo's _set_password does per user), so users sharing a
		// password do not show it and one cracking run does not break them all: the rest of the
		// chain then writes them one user at a time.
		bool WriteWithPassword(const TCall<bool(FVals)>& Self, FVals Vals)
		{
			if (!Vals.Has("password") || Self.Num() <= 1)
			{
				KeepPasswordHashed(Vals);
				const bool bWritten = Self.Super(Vals);
				EndSessions(Self, Vals);
				return bWritten;
			}
			const std::string Given(Vals.Get("password").AsStr());
			for (uint32_t Index = 0; Index < Self.Num(); ++Index)
			{
				const FRecordset User = Self[Index];
				st_call One = *Self.Frame; // the same place in the chain, for this user alone
				One.self = User.Raw();
				Vals.Set("password", FValue(Given));
				KeepPasswordHashed(Vals);
				TCall<bool(FVals)>(&One).Super(Vals);
			}
			EndSessions(Self, Vals);
			return true;
		}

		// res.users' write.
		bool WriteUsers(const TCall<bool(FVals)>& Self, const FVals& Vals)
		{
			KeepSystemUser(Self, &Vals);
			KeepPublicUser(Self, &Vals);
			KeepSystemLogins(Self.Env().Raw(), Vals);
			const bool bTied = Vals.Has("partner_id");
			if (!bTied && !Vals.Has("email")) // untested (never so): nobody is then found to be tied to another contact, and none has another address
			{
				return WriteWithPassword(Self, Vals);
			}
			// Asked before anything is compared or kept as the system, as for a contact (res_partner.cpp).
			Self.CheckAccess(EPerm::Write);
			// A user tied to another contact has its address from then on: the same as writing the address, and the links sent
			// before the change open nothing after it, wherever the new ones go.
			const Strata::FEnv System = Self.Env().Sudo();
			const st_id Contact = bTied ? Vals.Get("partner_id").AsInt() : 0;
			const FRecordset Moved = bTied ? KeepUsersContacts(Self, Contact) : System["res.users"];
			const FRecordset NewContact = bTied ? System["res.partner"].Browse({Contact}).Exists() : System["res.partner"];
			// The contacts first, then the users (FAddressChange): whoever writes a contact at this moment takes them so, too.
			(Self.Sudo().Mapped("partner_id") | NewContact).LockForChange(); // untested (left out): two who wait for each other are told apart and done again, only later
			const FAddressChange Change(Moved, NewContact);
			const bool bWritten = WriteWithPassword(Self, Vals);
			Change.Settle(Self.RawEnv());
			EndLinksOf(Moved);
			return bWritten;
		}
	} // namespace

	void DefineUserMethods(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "res.users"))
			.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
		{ return CreateUsers(Self, Vals); })
			.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
		{ return WriteUsers(Self, Vals); })
			.Method(Base::Unlink, [](TCall<bool()>& Self)
		{
			KeepSystemUser(Self, nullptr);
			KeepPublicUser(Self, nullptr);
			const Strata::FEnv Env = Self.Env();
			const std::vector<st_id> CompaniesWithPeople = Env.IsSudo() ? std::vector<st_id>() : FResCompany::CompaniesWithPeople(Env.Sudo(), FResUsers::CompaniesOf(Self));
			const bool bDone = Self.Super();
			RequireAdministrator(Env);
			FResCompany::RequireStaffed(Env.Sudo(), CompaniesWithPeople);
			return bDone;
		});
	}
} // namespace Strata::Core

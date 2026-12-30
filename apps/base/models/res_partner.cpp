// What base adds to contacts: an address written as the post of its country has it, the system's own contact kept as
// base made it (res_partner.h), and the contact of somebody who logs in, or of a company, kept to who may say what it says.
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include "access/Access.h"
#include "base/BaseParts.h"
#include <base/models/res_partner.h>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The system user's name, email and the rest are kept on its contact (base.partner_root), which
		// every user written through to it writes too: refused outside the system, as for the user itself.
		void KeepSystemContact(const FRecordset& Partners)
		{
			if (IsSuperuser(Partners.RawEnv()))
			{
				return;
			}
			const FValue Contact = Partners.Env().Sudo()["res.users"].Browse({1}).Get("partner_id");
			if (Contact.AsBool() && Partners.Contains(Contact.AsInt()))
			{
				RequireSystemForRoot(Partners.RawEnv());
			}
		}

		// The contacts among `Partners` that `Vals` would give another value in one of these fields (texts and links). What is
		// there is compared, not what the rules show of it: the write itself asks them.
		FRecordset ChangedBy(const FRecordset& Partners, const FVals& Vals, std::vector<std::string> Fields)
		{
			std::erase_if(Fields, [&](const std::string& Field)
			{ return !Vals.Has(Field); });
			return Partners.Sudo().Filtered([&](const FRecordset& Contact)
			{ return std::ranges::any_of(Fields, [&](const std::string& Field)
			  {
				  const FValue Given = Vals.Get(Field);
				  const FValue Kept = Contact.Get(Field);
				  return Given.AsStr() != Kept.AsStr() || Given.AsInt() != Kept.AsInt();
			  }); });
		}

		// Refuses these contacts as a record rule would, unless whoever writes them may write what they belong to: `Owners`,
		// users or companies, by their roles and by the rules on those very records.
		void RequireWriteOf(const FRecordset& Owners, const FRecordset& Partners)
		{
			if (Owners.IsEmpty()) // the right to users or companies as such is not asked for: the contacts are nobody's
			{
				return;
			}
			try
			{
				Partners.Env()[Owners.Model()].Browse(Owners.Ids()).CheckAccess(EPerm::Write);
			}
			catch (const FAccessError&)
			{
				throw FAccessError(OutOfReach(ClassOf(Partners), ST_PERM_WRITE, Owners.Mapped("partner_id").Ids()));
			}
		}

		// review: the owner decides (problem 482; the safe default until then). The e-mail address of a contact who logs in
		// is where their links to choose a password go: only that user and who manages them change it. Everybody else who
		// may write contacts (Contact Creation, Sales, Loyalty) is refused as by a record rule. It cannot be hidden from them
		// that a contact they see logs in, though the user may be archived or of a company they know nothing of: writing its
		// phone goes through, writing its address does not. The contact's other fields stay theirs to write (380), and so do
		// archiving it and, once it is no user's, deleting it. A contact written before it becomes a user's is not asked
		// about: whoever makes the user for it sees the address, and says by that whose it is.
		// Gives the users whose address changes.
		FRecordset KeepUsersAddresses(const FRecordset& Partners, const FVals& Vals)
		{
			const FRecordset Anew = ChangedBy(Partners, Vals, {"email"});
			FRecordset Users = Anew.Env()["res.users"];
			if (Anew.IsEmpty()) // untested (never so): the users of no contacts are looked for in vain, at every write of a contact
			{
				return Users;
			}
			// Somebody may be tying a user to one of them at this moment. All that are written are kept, in the order of their
			// ids, not only these: the write takes the others too, and two who took them in another order would wait for each other.
			Partners.Sudo().LockForChange();
			Users = UsersWithContact(Anew);
			const FRecordset Others = Users.Filtered([&](const FRecordset& User)
			{ return User.Id() != Partners.Env().Uid(); });
			if (!Others.IsEmpty() && !IsSuperuser(Partners.RawEnv()))
			{
				RequireManager(Partners.Browse(Others.Mapped("partner_id").Ids()));
				RequireWriteOf(Others, Partners);
			}
			return Users;
		}

		// What a company shows of its contact (its name, tax number, address: the fields related to it) stands on documents
		// and in letters as the company's own word: it is written by who may write that company alone.
		void KeepCompaniesContacts(const FRecordset& Partners, const FVals& Vals)
		{
			if (IsSuperuser(Partners.RawEnv())) // untested (never so): the system may write every company
			{
				return;
			}
			const FRecordset Companies = Partners.Env().Sudo()["res.company"];
			std::vector<std::string> Shown;
			for (const FField& Field : ClassOf(Companies)->Fields)
			{
				if (Field.Related.size() == 2 && NameToText(Field.Related.at(0)) == "partner_id")
				{
					Shown.push_back(NameToText(Field.Related.at(1)));
				}
			}
			const FRecordset Changed = ChangedBy(Partners, Vals, Shown);
			if (Changed.IsEmpty()) // untested (never so): the companies of no contacts are looked for in vain, at every write of a contact
			{
				return;
			}
			RequireWriteOf(Base::Search(Companies, FDomain{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Changed)}}.WithArchived()), Partners);
		}

		// res.partner's write.
		bool WritePartners(const TCall<bool(FVals)>& Self, const FVals& Vals)
		{
			KeepSystemContact(Self);
			if (Owner(Self.RawEnv())->bDraft) // a form being filled in: nothing is kept, no letter goes out, and it is asked when it is saved
			{
				return Self.Super(Vals);
			}
			// Asked before anything is compared or kept as the system: whoever may not write these learns from no answer whose
			// contact one is, what it holds or whether it is there, and nobody waits for them.
			Self.CheckAccess(EPerm::Write);
			KeepCompaniesContacts(Self, Vals);
			const FRecordset Users = KeepUsersAddresses(Self, Vals);
			if (Users.IsEmpty()) // untested (never so): nobody's address is settled, only what waits to be stored goes out at each write
			{
				return Self.Super(Vals);
			}
			const FAddressChange Change(Users);
			const bool bWritten = Self.Super(Vals);
			Change.Settle(Self.RawEnv());
			return bWritten;
		}

		// The parts of one line of an address, a blank between them; empty ones leave none.
		std::string JoinParts(std::initializer_list<std::string> Parts)
		{
			std::string Out;
			for (const std::string& Part : Parts)
			{
				Out += (Out.empty() || Part.empty() ? "" : " ") + Part;
			}
			return Out;
		}

		// A contact's address as Base::AddressOf gives it.
		std::string AddressLines(const FRecordset& Contact, int64_t HomeCountry)
		{
			const auto Text = [&](const char* Field)
			{ return Contact.Get(Field).IsNull() ? std::string() : std::string(Contact.Get(Field).AsStr()); };
			const FRecordset Country = Contact.Sudo().Related("country_id");
			const FRecordset State = Contact.Sudo().Related("state_id");
			const bool bAfter = !Country.IsEmpty() && Country.Get("zip_place").AsStr() == "after";
			const std::string StateCode = State.IsEmpty() ? "" : std::string(State.Get("code").AsStr());
			const std::string City = Text("city");
			const bool bAbroad = !Country.IsEmpty() && Country.Id() != HomeCountry;
			const std::string Lang = Contact.Env().Lang();
			std::string Out;
			for (const std::string& Line : {Text("street"), Text("street2"),
			                                bAfter ? JoinParts({City.empty() || StateCode.empty() ? City : City + ",", StateCode, Text("zip")}) : JoinParts({Text("zip"), City, StateCode}),
			                                bAbroad ? CountryIn(Lang.empty() ? "en" : Lang, Country.Get("code").AsStr()) : std::string()})
			{
				Out += (Out.empty() || Line.empty() ? "" : "\n") + Line;
			}
			return Out;
		}
	} // namespace

	void DefinePartnerMethods(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "res.partner")).Method(Base::AddressOf, [](TCall<std::string_view(int64_t)>& Self, int64_t HomeCountry)
		{ return Self.Env().Hold(AddressLines(Self, HomeCountry)); })
			.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
		{ return WritePartners(Self, Vals); });
	}
} // namespace Strata::Core

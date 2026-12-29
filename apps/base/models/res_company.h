// Companies, and what each has: its contact with name and address, its branches, its currency. At the end, the methods
// of currencies that need a company.
#pragma once

#include <base/models/res_currency.h>
#include <base/models/res_partner.h>

#include <algorithm>

namespace Strata
{

	// Odoo's _check_company for one user (read as the system): their own company is one of the companies they work in.
	// An archived user's companies are read with those put away: the public user, archived, works in every company, the
	// first one too when it is put away; an active user is still refused a company put away as their own, and one brought
	// back is checked again ("active" is among the check's fields).
	inline void RequireWorksInOwnCompany(const FRecordset& User)
	{
		const auto WorkIn = [&]
		{ return User.Related("company_ids").Ids(); };
		std::vector<st_id> Theirs;
		if (User.Get("active").AsBool())
		{
			Theirs = WorkIn();
		}
		else
		{
			const FContextScope Archived = User.Env().WithContext({{"active_test", false}});
			Theirs = WorkIn();
		}
		if (std::ranges::find(Theirs, User.Related("company_id").Id()) == Theirs.end())
		{
			throw FError(FLocText::Format(FLocText("Base", "UserCompanyNotTheirs", "{0}: the user's own company must be one of the companies they work in"), std::string(Base::DisplayName(User))));
		}
	}

	// class Company(models.Model):
	//     _name = 'res.company'
	struct FResCompany : TModel<FResCompany>
	{
		STRATA_MODEL_CLASS(FResCompany)
		static constexpr auto _name = "res.company";
		static constexpr auto _description = "Companies";
		static constexpr auto _order = "sequence, name";

		// The company's contact's name, kept in this table as well (Odoo's related, stored and
		// writable): renaming the company renames its contact, and the other way round.
		FChar Name = Char("name").String("Company Name").Required().Related("partner_id.name").Store().Readonly(false);
		FBoolean Active = Boolean("active").Default(true);
		FInteger Sequence = Integer("sequence").Default(10).Help("Used to order Companies in the company switcher");
		// The company this one is a branch of, said when it is made and never changed after.
		TMany2one<FResCompany> ParentId = Many2one("parent_id", "res.company").String("Parent Company").Index().OnDelete(Restrict);
		TOne2many<FResCompany> ChildIds = One2many("child_ids", "res.company", "parent_id").String("Branches");
		TMany2one<FResCurrency> CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required();
		// The company's own contact: its name and address as documents show them.
		TMany2one<FResPartner> PartnerId = Many2one("partner_id", "res.partner").String("Partner").Required();
		FMany2one Logo = Image("logo").String("Company Logo");
		// How to reach it, kept on its contact.
		FChar Street = Char("street").Related("partner_id.street").Readonly(false);
		FChar Street2 = Char("street2").Related("partner_id.street2").Readonly(false);
		FChar Zip = Char("zip").Related("partner_id.zip").Readonly(false);
		FChar City = Char("city").Related("partner_id.city").Readonly(false);
		TMany2one<FResCountryState> StateId = Many2one("state_id", "res.country.state").String("State").Related("partner_id.state_id").Readonly(false);
		TMany2one<FResCountry> CountryId = Many2one("country_id", "res.country").String("Country").Related("partner_id.country_id").Readonly(false);
		FChar Phone = Char("phone").Related("partner_id.phone").Readonly(false);
		FChar Email = Char("email").Related("partner_id.email").Readonly(false);
		FChar Vat = Char("vat").String("Tax ID").Related("partner_id.vat").Readonly(false);
		// How its printed documents look (src/documents).
		FSelection ReportLook = Selection("report_look", {{"light", "Light"}, {"boxed", "Boxed"}, {"bold", "Bold"}, {"striped", "Striped"}}).String("Document Look").Default("light").Required();
		FChar PrimaryColor = Char("primary_color").String("Main Color").Default("#1f4e79").Help("Headings and, in some looks, what is filled.");
		FChar SecondaryColor = Char("secondary_color").String("Second Color").Default("#6b788c").Help("Lines and tints.");
		FSelection Font = Selection("font", {{"sans", "Plain (Noto Sans)"}, {"serif", "With serifs (Noto Serif)"}}).String("Letters").Default("sans").Required();
		FSelection PaperFormat = Selection("paper_format", {{"local", "The usual one in the company's country"}, {"a4", "A4"}, {"letter", "US Letter"}, {"legal", "US Legal"}, {"a5", "A5"}, {"custom", "Another size"}}).String("Paper").Default("local").Required();
		FFloat PaperWidth = Float("paper_width").String("Width").Digits(1).Default(210.0).Help("In millimetres.");
		FFloat PaperHeight = Float("paper_height").String("Height").Digits(1).Default(297.0).Help("In millimetres.");
		FChar ReportHeader = Char("report_header").String("Tagline").Help("A line under the company's name, where there is no logo.");
		FText ReportFooter = Text("report_footer").String("Footer").Help("At the foot of every page, two lines at the most: bank details, a website.");
		FConstraint PaperSize = Check("paper_size", FDomain{{.Field = "paper_format", .OperatorCode = ST_NE, .Value = "custom"}} || FDomain{{.Field = "paper_width", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "paper_height", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "paper_width", .OperatorCode = ST_GE, .Value = 50.0}, {.Field = "paper_width", .OperatorCode = ST_LE, .Value = 1200.0}, {.Field = "paper_height", .OperatorCode = ST_GE, .Value = 50.0}, {.Field = "paper_height", .OperatorCode = ST_LE, .Value = 1200.0}}, "The paper must be between 50 and 1200 millimetres wide and high.");
		static constexpr size_t LongestHeader = 1000, LongestFooter = 4000; // bytes; more than a line and two lines hold in any alphabet

		// Both are laid out anew on every page that is printed.
		STRATA_CONSTRAINS("_check_report_texts", CheckReportTexts, "report_header", "report_footer")
		void CheckReportTexts_Implementation()
		{
			for (const FResCompany& Company : *this)
			{
				if (Company.ReportHeader.Get().size() > LongestHeader || Company.ReportFooter.Get().size() > LongestFooter)
				{
					throw FError(FLocText("Base", "CompanyTextLong", "The tagline of a company is one line and its footer two: they are too long."));
				}
			}
		}

		// Who works in the company: the other side of a user's company_ids. Adding a user here gives
		// them the company, removing one takes it away.
		FMany2many UserIds = Many2many("user_ids", "res.users").Relation("res_company_users_rel", "cid", "user_id").String("Accepted Users");

		// Odoo's res_company_rule_employee and res_company_rule_erp_manager: a user reads the
		// companies they work in and learns of no other; who manages users reads them all, to
		// give them out (the owner, 2026-12-11: "they should have no knowledge that other companies exist").
		FRecordRule EmployeeRule = Rule("res_company_rule_employee", FLocText("Base", "RuleCompanyOwn", "The companies the user works in"),
		                                FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = UserCompanies}})
		                               .OnFor({"base.group_user"});
		FRecordRule ManagerRule = Rule("res_company_rule_erp_manager", FLocText("Base", "RuleCompanyAll", "Every company"), FDomain()).OnFor({"base.group_erp_manager"});

		// The company at the top of the tree this one is in: itself, when it is nobody's branch.
		[[nodiscard]] FResCompany Root() const
		{
			FRecordset At = Sudo();
			while (At.Get("parent_id").AsBool())
			{
				At = At.Related("parent_id");
			}
			return Cast<FResCompany>(At);
		}

		// A branch keeps its accounts in its parent's currency (Odoo's root delegated fields).
		STRATA_CONSTRAINS("_check_root_delegated_fields", CheckRootDelegatedFields, "currency_id", "parent_id")
		void CheckRootDelegatedFields_Implementation()
		{
			const FRecordset All = Sudo();
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const FRecordset Parent = All[Index].Related("parent_id");
				if (!Parent.IsEmpty() && Parent.Related("currency_id").Id() != All[Index].Related("currency_id").Id())
				{
					throw FError(FLocText("Base", "BranchCurrency", "The currency of a branch is its parent company's."));
				}
			}
		}

		// Odoo's _check_active: a company people still have as their own stays.
		STRATA_CONSTRAINS("_check_active", CheckActive, "active")
		void CheckActive_Implementation()
		{
			const FRecordset All = Sudo();
			for (uint32_t Index = 0; Index < All.Num(); ++Index)
			{
				const int64_t People = All[Index].Get("active").AsBool() ? 0 : Base::SearchCount(All.Env()["res.users"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(All[Index].Id())}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}});
				if (People != 0)
				{
					throw FError(FLocText::Format(FLocText("Base", "CompanyInUse", "{0} cannot be archived. Active users who have it as their own company: {1}"), std::string(Base::DisplayName(All[Index])), std::to_string(People)));
				}
			}
		}

		// The user-side check (res.users _check_company) from the company's side: a person's own company stays one they work in,
		// archived people too. Taken from its list of people, it would be theirs still, and so stay open to them.
		static void RequireOwnKept(const FEnv& System, const std::vector<st_id>& Companies)
		{
			const FRecordset Theirs = Base::Search(System["res.users"], FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Companies)}}.WithArchived());
			for (uint32_t Index = 0; Index < Theirs.Num(); ++Index)
			{
				RequireWorksInOwnCompany(Theirs[Index]);
			}
		}

		// Refuses values that would put one of the companies below another parent than now.
		static void RequireSameParent(const FRecordset& Companies, const FVals& Vals)
		{
			for (uint32_t Index = 0; Vals.Has("parent_id") && Index < Companies.Num(); ++Index)
			{
				const FValue Now = Companies[Index].Get("parent_id");
				const FValue New = Vals.Get("parent_id");
				if ((Now.AsBool() ? Now.AsInt() : 0) != (New.AsBool() ? New.AsInt() : 0))
				{
					throw FError(FLocText("Base", "CompanyTreeFixed", "The company hierarchy cannot be changed."));
				}
			}
		}
		// Gives the companies' branches a new currency, and archives them with their company.
		static void WriteBranches(const FRecordset& Companies, const FVals& Vals)
		{
			const bool bArchive = Vals.Has("active") && !Vals.Get("active").AsBool();
			if (!bArchive && !Vals.Has("currency_id")) // untested (always so): the branches are then given nothing
			{
				return;
			}
			FVals Along = Companies.Env().Vals({});
			if (bArchive)
			{
				Along.Set("active", false);
			}
			if (Vals.Has("currency_id"))
			{
				Along.Set("currency_id", Vals.Get("currency_id"));
			}
			const FRecordset Branches = Base::Search(Companies.Sudo().Env()["res.company"], FDomain{{.Field = "parent_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Companies)}}.WithArchived());
			if (!Branches.IsEmpty())
			{
				Base::Write(Branches, Along);
			}
		}

		// Where a company stands never changes. Its branches take over a new currency, and are
		// archived with it, each through this method, so theirs follow in turn.
		STRATA_METHOD("write", OnWrite)
		bool OnWrite_Implementation(FSuper Super, FVals Vals)
		{
			bool bDone = false;
			Env().Atomic([&]
			{
				RequireSameParent(*this, Vals);
				const std::vector<st_id> Before = Vals.Has("user_ids") && !Env().IsSudo() ? CompaniesWithPeople(Env().Sudo(), Ids()) : std::vector<st_id>();
				bDone = Super(Vals);
				if (Vals.Has("user_ids") || Vals.Has("active")) // untested (always so): asking after the ticked at every change of a company would only take longer
				{
					KeepTicked(*this);
				}
				RequireStaffed(Env().Sudo(), Before);
				if (Vals.Has("user_ids"))
				{
					RequireOwnKept(Env().Sudo(), Ids());
				}
				WriteBranches(*this, Vals);
			});
			return bDone;
		}

		// A form that is told the parent shows the currency the branch will have.
		STRATA_ONCHANGE("_onchange_parent_id", OnchangeParentId, "parent_id")
		void OnchangeParentId_Implementation()
		{
			const FRecordset Parent = Sudo().Related("parent_id");
			if (!Parent.IsEmpty())
			{
				CurrencyId = Cast<FResCurrency>(Parent.Related("currency_id"));
			}
		}

		// A contact without a company is every company's: one that only the deleted companies share would be shown to all. What
		// names one company is held back by its own link.
		STRATA_METHOD("unlink", KeepContactsOnUnlink)
		bool KeepContactsOnUnlink_Implementation(FSuper Super)
		{
			bool bDone = false;
			Env().Atomic([&]
			{
				// access: whoever may not delete companies is refused first; that such contacts are there is all that is told
				CheckAccess(EPerm::Unlink);
				const FEnv System = Env().Sudo();
				const FRecordset Others = Base::Search(System["res.company"], FDomain{{.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(*this)}}.WithArchived());
				if (!Base::Search(System["res.partner"], FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}, {.Field = "company_ids", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Others)}}.WithArchived().Limit(1)).IsEmpty())
				{
					throw FError(FLocText("Base", "CompanyKeepsContacts", "A company with contacts of its own is archived, not deleted: without it every company would see them."));
				}
				bDone = Super();
			});
			return bDone;
		}

		// Those of `Companies` that an active user works in.
		static std::vector<st_id> CompaniesWithPeople(const FEnv& SystemEnv, const std::vector<st_id>& Companies)
		{
			std::vector<st_id> Out;
			for (const st_id Company : Companies)
			{ // speed: one count for each company; they could be counted together.
				// "active" said, so that a request's context (active_test false) cannot count archived people (S43)
				if (Base::SearchCount(SystemEnv["res.users"], FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({Company})}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}) > 0)
				{
					Out.push_back(Company);
				}
			}
			return Out;
		}
		// Refuses what took the last active user out of a company that had one before, `Before`
		// (the owner, 2026-12-12): nobody could work in it any more.
		static void RequireStaffed(const FEnv& SystemEnv, const std::vector<st_id>& Before)
		{
			const std::vector<st_id> Still = CompaniesWithPeople(SystemEnv, Before);
			for (const st_id Company : Before)
			{
				if (std::ranges::find(Still, Company) == Still.end())
				{
					throw FError(FLocText::Format(FLocText("Base", "CompanyKeepsSomebody", "This would leave {0} with nobody. At least one active user must work in each company."), std::string(Base::DisplayName(SystemEnv["res.company"].Browse({Company})))));
				}
			}
		}
		// The users with "All companies" ticked work in each of these, whatever was just saved.
		static void KeepTicked(const FRecordset& Companies)
		{
			const FRecordset Ours = Companies.Sudo();
			const std::vector<st_id> Ticked = Base::Search(Ours.Env()["res.users"], FDomain{{.Field = "all_companies", .OperatorCode = ST_EQ, .Value = true}}).Ids();
			for (uint32_t Index = 0; Index < Ours.Num(); ++Index)
			{
				const std::vector<st_id> Has = Ours[Index].Related("user_ids").Ids();
				std::vector<st_id> Missing;
				std::ranges::copy_if(Ticked, std::back_inserter(Missing), [&](st_id Uid)
				{ return std::ranges::find(Has, Uid) == Has.end(); });
				if (!Missing.empty())
				{
					Base::Write(Ours[Index], Ours.Env().Vals({{"user_ids", FValue::Ids(Missing.data(), NumberAs<uint32_t>(Missing.size()), ST_IDS_ADD)}}));
				}
			}
		}

		// A company given without its contact gets a new one with its name, and whoever makes a
		// company works in it from then on, as in Odoo, and so does the public user. All in one step: a refused company leaves
		// no contact behind.
		STRATA_METHOD("create", OnCreate)
		FRecordset OnCreate_Implementation(FSuper Super, FVals Vals)
		{
			FRecordset Made;
			Env().Atomic([&]
			{
				if (Vals.Get("parent_id").AsBool() && !Vals.Get("currency_id").AsBool()) // untested: without a parent there is no currency to find either
				{
					const FRecordset Parent = Sudo().Env()["res.company"].Browse({Vals.Get("parent_id").AsInt()}).Exists();
					Vals.Set("currency_id", Parent.IsEmpty() ? FValue() : Parent.Get("currency_id"));
				}
				if (!Vals.Get("partner_id").AsBool() && !Vals.Get("name").AsStr().empty())
				{
					const FRecordset Partner = Base::Create(Env()["res.partner"], Env().Vals({{"name", Vals.Get("name")}}));
					Vals.Set("partner_id", FValue::Ref(Partner.Id()));
				}
				Made = Super(Vals);
				if (!Env().IsSudo())
				{
					Base::Write(Env().User(), Env().Vals({{"company_ids", FValue::Link(Made)}}));
				}
				// The public user works in every company, those made later too: their published pages are for everyone.
				// access: the system adds the company; the public user is changed in nothing else (KeepPublicUser).
				const FEnv System = Env().Sudo();
				const FRecordset Public = System.Ref("base.user_public", false).Exists();
				if (!Public.IsEmpty())
				{
					Base::Write(Public, System.Vals({{"company_ids", FValue::Link(Made)}}));
				}
				KeepTicked(Made);
			});
			return Made;
		}
	};

	inline FValue FResCurrencyRate::DefaultRateCompany_Implementation()
	{
		const FRecordset Company = Env().Company();
		return Company.IsEmpty() ? FValue() : FValue::Ref(Cast<FResCompany>(Company).Root().Id());
	}
	// Odoo's _check_company_id.
	inline void FResCurrencyRate::CheckCompanyId_Implementation()
	{
		const FRecordset Whose = Sudo().Mapped("company_id");
		if (!Whose.Mapped("parent_id").IsEmpty())
		{
			throw FError(FLocText("Base", "RateOfBranch", "Currency rates should only be created for main companies"));
		}
	}

	inline double FResCurrency::RateOn(FDateValue Day, st_id Company) const
	{
		// As the system: the amount must come out right, also for a company the user does not work in.
		const FEnv SystemEnv = Sudo().Env();
		const FRecordset Rates = SystemEnv["res.currency.rate"];
		const FValue Mine = FValue::Ref(Id());
		const st_id Root = (Company != 0) ? Cast<FResCompany>(SystemEnv["res.company"].Browse({Company})).Root().Id() : 0;
		const FDomain Own{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Root)}};
		const FDomain Shared{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		const auto First = [&](const FDomain& Whose, st_op When, const char* Order)
		{
			return Base::Search(Rates, (FDomain{{.Field = "currency_id", .OperatorCode = ST_EQ, .Value = Mine}, {.Field = "name", .OperatorCode = When, .Value = Day}} && Whose).OrderBy(Order).Limit(1));
		};
		FRecordset Found;
		if (Company != 0)
		{
			Found = First(Own, ST_LE, "name desc");
		}
		if (Found.IsEmpty())
		{
			Found = First(Shared, ST_LE, "name desc");
		}
		if (Found.IsEmpty() && (Company != 0))
		{ // none yet on that day: the first one there will be
			Found = First(Own, ST_GT, "name");
		}
		if (Found.IsEmpty())
		{
			Found = First(Shared, ST_GT, "name");
		}
		return Found.IsEmpty() ? 1.0 : Found.Get("rate").AsFloat();
	}

} // namespace Strata

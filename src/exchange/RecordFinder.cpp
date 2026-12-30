// Finding the records an import names (RecordFinder.h), as the person who imports may see them.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "exchange/Columns.h"
#include "exchange/ImportParts.h"
#include "exchange/RecordFinder.h"
#include "exchange/Sheets.h"
#include "models/ModelClass.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		// What a name takes in one of the lists here, beside its letters.
		constexpr size_t BytesOfEntry = 128;

		// An external id written without an app is one given by an import, as in Odoo.
		std::string FullId(const std::string& Said)
		{
			return !Strata::HasPart(Said, '.') ? "__import__." + Said : Said;
		}

		// A name as a pattern that matches it whole, where `%`, `_` and `\` stand for themselves.
		std::string ExactPattern(const std::string& Said)
		{
			std::string Out;
			for (const char Character : Said)
			{
				if (Character == '\\' || Character == '%' || Character == '_')
				{
					Out += '\\';
				}
				Out += Character;
			}
			return Out;
		}
	} // namespace

	void RefuseExternalId(const std::string& Said)
	{
		throw FError(FLocText::Format(LOCTEXT("IdNotUsable", "The external id '{0}' cannot be used"), Said));
	}

	bool IsIdHeld(const FRecordset& Named)
	{
		return !Named.IsEmpty() && !Named.Sudo().Exists().IsEmpty(); // untested (without "!Named.IsEmpty()"): nothing is not there either
	}

	// review: two imports in one all-or-nothing batch may take groups out of order: that circle ends as a clash, and is done again.
	void FRecordFinder::HoldExternalIds(const FModelClass* Model, const FImportRows& Rows, const std::vector<FColumn>& Columns)
	{
		std::set<int> Groups;
		for (const FColumn& Column : Columns)
		{
			const bool bIds = Column.Path.size() == 1 && Column.Path.at(0) == "id";
			for (size_t Row = 0; bIds && Row < Rows.Num(); ++Row)
			{
				if (const std::string Said = Rows.Text({.Row = Row, .Column = Column.At}); !Said.empty()) // untested (always so): one group more is kept
				{
					Groups.insert(static_cast<unsigned char>(Crypto::Sha256(FullId(Said)).at(0)) % IdLockGroups);
				}
			}
		}
		for (const int Group : Groups)
		{ // access: none, a name kept for the external ids of a model
			Env->Store().LockKey("external ids of " + std::string(Model->NameText) + ", group " + std::to_string(Group));
		}
	}

	// Those with this name. A search by name finds parts of names too: only the whole one is meant.
	std::vector<st_id> FRecordFinder::Named(const FRecordset& All, const FModelClass* Target, const std::string& Said, FPlace Place)
	{
		std::vector<st_id> Match;
		const auto Collect = [&](const FRecordset& Near)
		{
			for (uint32_t Index = 0; Index < Near.Num(); ++Index)
			{
				if (Sheets::SameWord(Base::DisplayName(Near[Index]), Said))
				{
					Match.push_back(Near.Id(Index));
				}
			}
		};
		// The whole name first, however many names hold it (F37); then the model's own name search, which an app may
		// widen (a product by its code), as before.
		if (Target->RecName != 0U)
		{
			const std::string NameField = NameToText(Target->RecName);
			const std::string Pattern = ExactPattern(Said);
			const FDomain ByName{{.Field = NameField, .OperatorCode = ST_EQ_ILIKE, .Value = Pattern}};
			Collect(Base::Search(All, FDomain(ByName).Limit(100)));
		}
		if (Match.empty())
		{
			Collect(Base::NameSearch(All, Said, FDomain(), 100));
		}
		if (Match.size() > 1)
		{
			Problems.AddRemark(Place.Row, NumberAs<int64_t>(Place.Column), FLocText::Format(LOCTEXT("SeveralMatch", "There are {0} records named '{1}'; the first one is taken"), NumberAs<int64_t>(Match.size()), Said), true);
		}
		return Match;
	}

	st_id FRecordFinder::Linked(FModelClass* Target, const std::string& By, const std::string& Said, FPlace Place)
	{
		const std::pair<const FModelClass*, std::string> Key{Target, By + "|" + Said};
		if (const auto Found = Known.find(Key); Found != Known.end()) // untested: only faster
		{
			return Found->second;
		}
		const Strata::FEnv Work(Env->Raw());
		const FRecordset All = Work[std::string_view(Target->NameText)];
		std::vector<st_id> Match;
		if (By.empty())
		{
			Match = Named(All, Target, Said, Place);
		}
		else if (By == "id")
		{
			const FRecordset Meant = Work.Ref(FullId(Said), false);
			Match = Meant.IsEmpty() || Meant.Model() != Target->NameText ? Match : Meant.Exists().Ids();
		}
		else
		{
			const std::optional<st_id> Id = Core::WholeNumber(Said);
			Match = Id && *Id > 0 ? All.Browse({*Id}).Exists().Ids() : Match;
		}
		if (Match.empty())
		{ // also what the person may not open: it is not said that it exists
			throw FError(FLocText::Format(LOCTEXT("NoMatch", "There is no '{0}' in {1}"), Said, DeclaredText(Target, "model", Target->Description)));
		}
		Held.Count(BytesOfEntry + Key.second.size());
		return Known[Key] = Match.front();
	}

	void FRecordFinder::RecordOfIdCell(FModelClass* Model, const std::string& By, const std::string& Said, FParsed& One, size_t Column)
	{
		if (By == ".id")
		{
			One.Update = Linked(Model, By, Said, {.Row = One.Row, .Column = Column});
			return;
		}
		const std::string Full = FullId(Said);
		const Strata::FEnv Work(Env->Raw());
		const FRecordset Had = Work.Ref(Full, false);
		if (!Had.IsEmpty() && Had.Model() == Model->NameText && !Had.Exists().IsEmpty()) // untested (without "!Had.IsEmpty()"): nothing is not there either
		{
			One.Update = Had.Id();
			return;
		}
		// One refusal in the same words for an id that is badly formed, that another record holds (of
		// another model, or one the person may not open) and that an upgrade of an installed app would
		// take for its own: it does not say that there is a record out of reach.
		const size_t DotAt = Full.find('.');
		if (DotAt == 0 || DotAt + 1 == Full.size() || IsIdHeld(Had) || !Base::Search(Work.Sudo()["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Full.substr(0, DotAt)}}).IsEmpty())
		{
			RefuseExternalId(Said);
		}
		Held.Count(BytesOfEntry + Full.size());
		if (!Given.insert(Full).second)
		{
			throw FError(FLocText::Format(LOCTEXT("IdTwice", "The external id '{0}' stands twice in this file"), Said));
		}
		One.NewExternalId = Full;
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE

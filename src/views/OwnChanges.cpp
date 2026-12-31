// Trying, keeping and taking back what people change in a screen's XML (OwnChanges.h).
#include "views/OwnChanges.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "records/Environment.h"
#include "views/FoundViews.h"
#include "views/InheritedViews.h"
#include "views/OwnText.h"
#include "views/ViewForUser.h"
#include "views/ViewMarks.h"
#include "views/WholeXml.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The views the marks of a view name.
		std::set<st_id> ViewsMarked(const pugi::xml_node& Top)
		{
			std::set<st_id> Found;
			const auto Gather = [&](const pugi::xml_node& Node)
			{
				for (const std::string& Mark : Split(MarksOf(Node), ' '))
				{
					if (const st_id Id = WholeNumber(std::string_view(Mark).substr(0, Mark.find(':'))).value_or(0); Id != 0)
					{
						Found.insert(Id);
					}
				}
				return false;
			};
			Gather(Top);
			std::ignore = Top.find_node(Gather);
			return Found;
		}

		// What is wrong with the own changes, by line.
		std::vector<FViewFault> FaultsOf(const std::vector<FLeftOutChange>& LeftOut)
		{
			std::vector<FViewFault> Faults;
			for (const FLeftOutChange& One : LeftOut)
			{
				if (One.OwnLine != 0)
				{
					Faults.push_back({.Line = One.OwnLine, .Column = 0, .Change = One.Index, .Why = One.PlainWhy});
				}
			}
			std::ranges::stable_sort(Faults, {}, &FViewFault::Line);
			return Faults;
		}

		FRecordset AllOwnChanges(const Strata::FEnv& Env)
		{
			return Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = OwnChangesKey}}.WithArchived().OrderBy("model, type, id"));
		}

		// Whether changes were made to a screen that was made from the fields, and an app brought a view for it since.
		bool IsUnused(const FRecordset& View)
		{
			const FViewKind Kind = KindOf(View);
			return View.Get("inherit_id").IsNull() && !Base::Search(View.Env()["ir.ui.view"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Kind.Model}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Kind.Type}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "id", .OperatorCode = ST_NE, .Value = View.Id()}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}).IsEmpty();
		}
	} // namespace

	// review: that nothing about a field the asker may not see gets out: in `Whole`, in the words of a fault, or by whether there is one.
	FScreenXml ScreenXmlFor(const FRecordset& Records, const FAskedScreen& Screen, const FOwnAsked& Asked)
	{
		const FEntry Asker = HostEnv(Records);
		const FModelClass* const Model = ClassOf(Records);
		Records.CheckAccess(EPerm::Read);
		FScreenXml Out;
		if (Asked.Text != nullptr && !Trimmed(*Asked.Text).empty())
		{
			Out.Faults = FaultsOfText(*Asked.Text);
			if (!Out.Faults.empty())
			{
				return Out;
			}
		}
		const bool bNone = Asked.Text != nullptr && !HoldsChanges(*Asked.Text); // nothing written: the screen as the apps have it
		FFoundView Found;
		// access: the system reads the views, as for every screen; what is kept from the person is taken out below
		const Strata::FEnv System = Records.Env().Sudo();
		FindView(System, Model, Screen.ViewId, Screen.Type, Found, {.bOwnChanges = Asked.bOwn && !bNone, .Tried = bNone ? nullptr : Asked.Text, .bMarks = true, .Asker = Asker});
		Out.Id = Found.Id;
		Out.Type = Found.Type;
		Out.Faults = FaultsOf(Found.LeftOut);
		if (Asked.Text != nullptr && !Out.Faults.empty())
		{
			return Out;
		}
		pugi::xml_document Whole;
		Whole.reset(Found.Document);
		RequireWholeCopy(Whole, Found.Document);
		ForgetAttributeMarks(Whole.document_element());
		RemoveHiddenFields(Asker, Whole.document_element(), Model);
		const std::set<st_id> Marked = ViewsMarked(Whole.document_element());
		Out.Views.assign(Marked.begin(), Marked.end());
		Out.Whole = PrintedXml(Whole.document_element(), true);
		Out.Arch = ArchFor(Asker, System, Found, Model);
		return Out;
	}

	void KeepOwnChanges(const FRecordset& Views, const FViewKind& Kind, const FScreenXml& Of, const std::string& Text)
	{
		const FRecordset Root = Of.Id != 0 ? Views.Browse({Of.Id}) : Views.Browse({});
		const FRecordset Kept = OwnChangesTo(Views.Env().Sudo(), Root, Kind, true); // access: found as the system; changed as the person
		const FRecordset Mine = Views.Browse(Kept.Ids());
		if (!HoldsChanges(Text))
		{
			Base::Unlink(Mine);
			return;
		}
		if (!Mine.IsEmpty())
		{
			Base::Write(Mine, Views.Env().Vals({{"arch_db", Text}, {"active", true}}));
			return;
		}
		const std::string Named = Root.IsEmpty() ? Kind.Model + "." + Kind.Type : std::string(Root.Get("name").AsStr());
		Base::Create(Views, Views.Env().Vals({{"name", Named + " (changed here)"}, {"key", OwnChangesKey}, {"model", Kind.Model}, {"type", Kind.Type}, {"inherit_id", Root.IsEmpty() ? FValue() : FValue::Ref(Root.Id())}, {"mode", "extension"}, {"layer", true}, {"arch_db", Text}}));
	}

	std::vector<std::string> ListOwnChanges(const Strata::FEnv& Env)
	{
		std::vector<std::string> Lines;
		for (const FRecordset&& View : AllOwnChanges(Env))
		{
			const FViewKind Kind = KindOf(View);
			const size_t Changes = ChangeAnchors(View.Get("arch_db").AsStr()).size();
			std::string Line = std::to_string(View.Id()) + "  " + Kind.Model + "  " + Kind.Type + "  " + std::to_string(Changes) + (Changes == 1 ? " change" : " changes") +
			                   ", last by " + PlainText(Base::DisplayName(View.Related("write_uid")), EReader::Log) + " at " + View.Get("write_date").AsDatetime().ToString();
			if (!View.Get("active").AsBool())
			{
				Line += " (switched off)";
			}
			else if (IsUnused(View))
			{
				Line += " (not in use: an app has a view of its own there now)";
			}
			Lines.push_back(std::move(Line));
		}
		return Lines;
	}

	size_t TakeBackOwnChanges(const Strata::FEnv& Env, const std::string& Which)
	{
		FRecordset Going = AllOwnChanges(Env);
		if (Which != "all")
		{
			std::set<st_id> Asked;
			const std::vector<st_id> All = Going.Ids();
			for (const std::string& One : Split(Which, ','))
			{
				const std::optional<int64_t> Id = WholeNumber(One);
				if (!Id || std::ranges::find(All, *Id) == All.end())
				{
					throw FError("no screen is changed under the number " + One);
				}
				Asked.insert(*Id);
			}
			Going = Going.Browse(std::vector<st_id>(Asked.begin(), Asked.end()));
		}
		Base::Unlink(Going);
		return Going.Num();
	}

} // namespace Strata::Core

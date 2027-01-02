// Finding the changes of screens that no longer fit (LeftOutOfViews.h).
#include "mounting/LeftOutOfViews.h"
#include "Strata/Base.h"
#include "basics/Text.h"
#include "records/Environment.h"
#include "views/ElementSearch.h"
#include "views/InheritedViews.h"
#include "views/WholeXml.h"

#include <Strata/BaseModels.h>
#include <base/models/ir_notice.h>
#include <pugixml.hpp>

#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		constexpr const char* NoticeKind = "view";

		// The view a change belongs to; none of a change of no view, which was refused when it was saved, and is shown to nobody.
		std::optional<st_id> ViewChangedBy(const FRecordset& View)
		{
			try
			{
				return RootOf(View).Id();
			}
			catch (const FError&)
			{
				return std::nullopt;
			}
		}

		// Whether a view holds a change that may be left out, however its optional = '1' is written.
		bool HoldsOptional(const FRecordset& View)
		{
			pugi::xml_document Document;
			// fuzzed: ViewInherit
			const bool bRead = static_cast<bool>(ReadXml(Document, View.Get("arch_db").AsStr())); // what is no XML was refused when it was saved
			return bRead && Document.find_node([](const pugi::xml_node& Change)
			{ return IsOptional(Change); });
		}

		// The views that stand on their own and are changed by something that may be left out.
		std::set<st_id> ViewsToTry(const Strata::FEnv& Env)
		{
			// access: none, as the system, for the operator
			const FRecordset Changing = Base::Search(Env["ir.ui.view"], FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}} && (FDomain{{.Field = "layer", .OperatorCode = ST_EQ, .Value = true}} || FDomain{{.Field = "arch_db", .OperatorCode = ST_LIKE, .Value = "optional"}}));
			std::set<st_id> Found;
			for (uint32_t Index = 0; Index < Changing.Num(); ++Index)
			{
				const FRecordset View = Changing[Index];
				if (const std::optional<st_id> Changed = View.Get("layer").AsBool() || HoldsOptional(View) ? ViewChangedBy(View) : std::nullopt)
				{
					Found.insert(*Changed);
				}
			}
			return Found;
		}

		// What is left out, in words, by the view whose changes they are.
		std::map<std::string, std::string> LeftOutByView(const Strata::FEnv& Env)
		{
			std::map<std::string, std::string> Words;
			for (const st_id Root : ViewsToTry(Env))
			{
				std::vector<FLeftOutChange> LeftOut;
				try
				{
					pugi::xml_document Document;
					LeftOut = CombineView(Env, Env["ir.ui.view"].Browse({Root}), Document);
				}
				catch (const FError& Problem)
				{
					std::cerr << "strata: " << Problem.what() << "\n";
				}
				for (const FLeftOutChange& One : LeftOut)
				{
					std::string& Text = Words["ir.ui.view," + std::to_string(One.View.Id())];
					if (Text.empty())
					{
						Text = FLocText::Format(NSLOCTEXT("Base", "ViewChangeLeftOut", "The view '{0}' has changes that no longer fit and are left out of the screen:"), std::string(One.View.Get("name").AsStr()));
					}
					Text += " " + std::string(CutAtLetter(One.At, 200)) + " (" + One.Why + ").";
				}
			}
			return Words;
		}
	} // namespace

	void NoteLeftOutOfViews(FEnv& Env)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		SettleNotices(AppEnv, NoticeKind, LeftOutByView(AppEnv));
	}

	void SettleNotices(const Strata::FEnv& Env, const std::string& Kind, std::map<std::string, std::string> Words)
	{
		const FRecordset Notices = Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = Kind}});
		for (uint32_t Index = 0; Index < Notices.Num(); ++Index)
		{
			const FRecordset Notice = Notices[Index];
			const auto Found = Words.find(std::string(Notice.Get("key").AsStr()));
			if (Found == Words.end())
			{
				Base::Unlink(Notice);
			}
			else if (Notice.Get("name").AsStr() == CutAtLetter(Found->second, Base::LongestNotice))
			{
				Words.erase(Found); // said already, whether or not somebody has seen to it
			}
		}
		for (const auto& [Key, Text] : Words)
		{
			std::cerr << "strata: " << Text << "\n";
			Base::NoteForOperator(Env, Kind, Key, Text);
		}
	}

} // namespace Strata::Core

// Texts of base that everybody is sent or that every printed page holds (window actions, a company's own lines): the longest
// that is taken, one letter more, and one kept from before there was a limit, which is read and does not stand in the way
// of changing something else.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"

#include <cstddef>
#include <string>

#include <base/models/ir_actions.h>
#include <base/models/res_company.h>

using namespace Strata;

namespace
{
	struct FLongText
	{
		const char* Field;
		size_t Most;
		const char* Refusal;
	};

	// `Other`: a field without a limit of its own, and a value for it.
	void CheckLongest(const char* Model, const char* Table, st_id Id, const FLongText& Text, const char* Other)
	{
		const std::string Longest(Text.Most, 'x');
		AsSystem([&](FEnv& Env)
		{
			const FRecordset One = Env[Model].Browse({Id});
			Base::Write(One, Env.Vals({{Text.Field, Longest}}));
			CHECK_ERROR(Text.Refusal, Env.Atomic([&]
			{ Base::Write(One, Env.Vals({{Text.Field, Longest + "x"}})); }));
			CHECK(One.Get(Text.Field).AsStr() == Longest);
			Env.Commit();
		});
		PutRaw(Table, Id, Text.Field, FValue(Longest + "xx"));
		AsSystem([&](FEnv& Env)
		{
			const FRecordset One = Env[Model].Browse({Id});
			CHECK_EQ(One.Get(Text.Field).AsStr().size(), Text.Most + 2);
			Base::Write(One, Env.Vals({{Other, "Something else"}}));
			CHECK_EQ(One.Get(Text.Field).AsStr().size(), Text.Most + 2);
		});
		PutRaw(Table, Id, Text.Field, FValue(Longest)); // the next field of the same record is refused for its own length alone
	}

	void ModelsTextLengthTestsEach()
	{
		Run("text lengths: a window action's kinds of view, conditions and context", []
		{
			Begin({});
			st_id Action = 0;
			AsSystem([&](FEnv& Env)
			{
				Action = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "People"}, {"res_model", "res.partner"}})).Id();
				Env.Commit();
			});
			const char* const Long = "The conditions and the context of an action are at most 32 KB long each.";
			for (const FLongText& Text : {FLongText{.Field = "view_mode", .Most = FIrActionsActWindow::LongestViewMode, .Refusal = "200 letters at the most"}, FLongText{.Field = "domain", .Most = FIrActionsActWindow::LongestDomain, .Refusal = Long}, FLongText{.Field = "context", .Most = FIrActionsActWindow::LongestDomain, .Refusal = Long}})
			{
				CheckLongest("ir.actions.act_window", "ir_act_window", Action, Text, "name");
			}
		});

		Run("text lengths: a company's tagline and footer", []
		{
			Begin({});
			st_id Company = 0;
			AsSystem([&](FEnv& Env)
			{ Company = Env.Ref("base.main_company").Id(); });
			for (const FLongText& Text : {FLongText{.Field = "report_header", .Most = FResCompany::LongestHeader, .Refusal = "they are too long"}, FLongText{.Field = "report_footer", .Most = FResCompany::LongestFooter, .Refusal = "they are too long"}})
			{
				CheckLongest("res.company", "res_company", Company, Text, "primary_color");
			}
		});
	}
} // namespace

extern const FArea ModelsTextLengthTests;
constinit const FArea ModelsTextLengthTests("text lengths", {}, ModelsTextLengthTestsEach);

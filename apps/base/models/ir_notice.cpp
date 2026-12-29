// Notices to the operator (ir_notice.h): one row for each thing that happened, however often it happens until somebody
// has seen to it.
#include <base/models/ir_notice.h>

#include "Strata/Base.h"
#include "Strata/Model.h"
#include "basics/Text.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace Strata::Base
{

	void NoteForOperator(const FEnv& Env, std::string_view Kind, std::string_view Key, std::string_view Text)
	{
		constexpr size_t MostKey = 200;
		const std::string About(Core::CutAtLetter(Key, MostKey));
		const std::string Said(Core::CutAtLetter(Text, LongestNotice));
		const FEnv Root = Env.Sudo();
		const FRecordset Open = Search(Root["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = std::string(Kind)}, {.Field = "key", .OperatorCode = ST_EQ, .Value = About}, {.Field = "done", .OperatorCode = ST_EQ, .Value = false}}.Limit(1));
		if (!Open.IsEmpty())
		{
			Write(Open, Root.Vals({{"times", Open.Get("times").AsInt() + 1}, {"last_date", Now()}, {"name", Said}}));
			return;
		}
		const FRecordset Made = Create(Root["ir.notice"], Root.Vals({{"kind", std::string(Kind)}, {"key", About}, {"name", Said}}));
		Cast<FIrNotice>(Made).TellOperator();
	}

} // namespace Strata::Base

// What whoever runs the server is to know of: a background job that failed for good, a scheduled action that missed its
// turn, a request the server could not carry out, a certificate that ends soon, a change of a screen that no longer fits. Shown on Settings, Notices; an app adds how
// people are told of a new one (mail: the bell of whoever holds Settings, and a letter to the address chosen for notices).
#pragma once

#include <Strata/Model.h>

#include <string_view>

namespace Strata
{

	// The same notice again, while nobody has seen to it, counts once more on the one there is.
	struct FIrNotice : TModel<FIrNotice>
	{
		STRATA_MODEL_CLASS(FIrNotice)
		static constexpr auto _name = "ir.notice";
		static constexpr auto _description = "Notice to the operator";
		static constexpr auto _order = "last_date desc, id desc";

		FSelection Kind = Selection("kind", {{"job", "Failed job"}, {"schedule", "Missed schedule"}, {"server", "Server error"}, {"certificate", "Certificate"}, {"view", "Change of a screen"}, {"deprecated", "Goes in a later version"}, {"declared", "Made in this database"}}).String("Kind").Required().Readonly().Index();
		FChar Key = Char("key").String("About").Required().Readonly().Index().Help("What makes two notices the same: a scheduled action, a request, a certificate.");
		FChar Name = Char("name").String("Notice").Required().Readonly();
		FInteger Times = Integer("times").String("Times").Default(1).Readonly();
		FDatetime LastDate = Datetime("last_date").String("Last time").Required().DefaultFrom("_default_now").Readonly();
		FBoolean Done = Boolean("done").String("Seen to").Default(false).Index().Help("Once seen to, the same thing again is a new notice.");

		// Called once for each new notice; an app adds how people are told (mail does).
		STRATA_METHOD("_tell_operator", TellOperator)
		void TellOperator_Implementation() noexcept(false)
		{
		}
	};

	namespace Base
	{
		inline constexpr size_t LongestNotice = 2000; // a request's address or an error can be as long as it likes
		// Writes down a notice for the operator, as the system: a new one, or the open one about the same `Key` counted
		// once more. `Text` says what happened, in a sentence; a long one is cut.
		void NoteForOperator(const FEnv& Env, std::string_view Kind, std::string_view Key, std::string_view Text); // ir_notice.cpp
	} // namespace Base

} // namespace Strata

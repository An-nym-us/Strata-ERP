// What a field holds, written out as a person reads it: for letters and printed documents, which are made on the server in
// the language of whoever gets them. (On the screen the client writes values out itself, in the reader's.)
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// Not a table: the methods are the host's (src/records/Wording.cpp), and nobody calls them from outside.
	struct FIrWording : TModel<FIrWording>
	{
		STRATA_MODEL_CLASS(FIrWording)
		static constexpr auto _name = "ir.wording";
		static constexpr auto _description = "Values in words";
		static constexpr bool _abstract = true;

		STRATA_METHOD("_worded", Worded)
		std::string_view Worded_Implementation(std::string_view Of, int64_t RecordId, std::string_view Path);
		STRATA_METHOD("_leads_to_field", LeadsToField)
		bool LeadsToField_Implementation(std::string_view Of, std::string_view Path);
		STRATA_METHOD("_day", Day)
		std::string_view Day_Implementation(int64_t Moment);
		STRATA_METHOD("_amount", Amount)
		std::string_view Amount_Implementation(double Value, int64_t Currency);
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view(std::string_view, int64_t, std::string_view)> WordedField{"_worded"};
		// What a field of the record holds, or one it leads to, in the language of the work ("lang" in the context), on the
		// clock of "tz". Empty where nothing is, and in the same way where the user of the environment may not see it.
		//   Base::Worded(Order, "partner_id.name")    Base::Worded(Order, "amount_total")  ->  "1.234,50 €"
		inline std::string_view Worded(const FRecordset& Record, std::string_view Path)
		{
			return WordedField(Record.Env()["ir.wording"], Record.Env().Hold(Record.Model()), Record.Id(), Path);
		}
		inline constexpr TMethod<bool(std::string_view, std::string_view)> IsFieldPath{"_leads_to_field"};
		// Whether Worded has something to write out there: a field of the model, or of one it links to one record of.
		inline bool LeadsToField(const FEnv& Env, std::string_view Model, std::string_view Path)
		{
			return IsFieldPath(Env["ir.wording"], Model, Path);
		}
		inline constexpr TMethod<std::string_view(int64_t)> WordedDayOf{"_day"};
		// The day of a moment, on the clock of the work ("tz" in the context), without the time.
		inline std::string_view WordedDay(const FEnv& Env, FDatetimeValue Moment)
		{
			return WordedDayOf(Env["ir.wording"], Moment.Micros);
		}
		inline constexpr TMethod<std::string_view(double, int64_t)> WordedAmount{"_amount"};
		// An amount of money, with the sign of its currency where the language puts it.
		inline std::string_view WordedMoney(const FRecordset& Currency, double Amount)
		{
			return WordedAmount(Currency.Env()["ir.wording"], Amount, Currency.Id());
		}
	} // namespace Base

} // namespace Strata

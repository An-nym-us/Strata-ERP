// Telling a person that something is to be done about a record: what Purchase and Sales give their buyers and salespeople,
// and whoever answers for a product, when goods do not come or go as was planned.
#pragma once

#include "Strata/Base.h"
#include "Strata/Sdk.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Stock
{
	// Writes a note below a record, as the user.
	inline void PostNote(const Strata::FRecordset& Record, const std::string& Text)
	{
		constexpr Strata::TMethod<int64_t(std::string_view, std::string_view, Strata::FValue)> PostMessage{"message_post"};
		Record.Call(PostMessage, Text, "note", Strata::FValue());
	}
	// Gives a person something to do today about a record that takes activities; whether they may change it, which they
	// must: nobody else can tick off what is to be done about it.
	// access: made as the system, for a record of which the person is told only what they may read
	inline bool GiveTask(const Strata::FRecordset& Record, const Strata::FRecordset& Person, const std::string& Summary, const std::string& Note)
	{
		if (Person.IsEmpty() || !Person.Get("active").AsBool() || Record.AllowedFor(Person.Id(), Strata::EPerm::Write).IsEmpty())
		{
			return false;
		}
		const Strata::FEnv System = Record.Env().Sudo();
		Strata::FVals Values = System.Vals({{"res_id", Strata::FValue::Ref(Record.Id())}, {"date_deadline", Strata::FValue(Strata::FDateValue::Today())}, {"user_id", Strata::FValue::Ref(Person.Id())}});
		Values.Set("activity_type_id", Strata::FValue::Ref(System.Ref("mail.mail_activity_data_todo").Id()));
		Values.Set("summary", System.Hold(std::string_view(Summary)));
		Values.Set("note", System.Hold(std::string_view(Note)));
		Strata::Base::Create(System[Record.Model() + ".activity"], Values);
		return true;
	}
	// The same, or where there is nobody who may change the record, a note below it.
	inline void TellAbout(const Strata::FRecordset& Record, const Strata::FRecordset& Person, const std::string& Summary, const std::string& Note)
	{
		if (!GiveTask(Record, Person, Summary, Note))
		{
			PostNote(Record, Summary + "\n" + Note);
		}
	}
} // namespace Stock

// Pages somebody opens without logging in, from a secret link in an email that is for one record and ends some days later:
// "How did we do?", with a few answers to choose from and room for a comment. An app says what stands on the page and takes
// the answer; the server draws it (src/views/OpenPages.cpp). There is no other way in without a login.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// For models with such a page. Both methods run with every right, for somebody nobody knows: whoever has the link.
	struct FIrOpenPage : TModel<FIrOpenPage>
	{
		STRATA_MODEL_CLASS(FIrOpenPage)
		static constexpr auto _name = "ir.open.page";
		static constexpr auto _description = "Page opened from an email";
		static constexpr bool _abstract = true;

		// What stands on the page, as JSON: {"title", "text", "choices": [{"value", "label", "face": "good", "okay" or "bad"}],
		// "chosen": the value given before, "comment": the one given before, "comment_label", "send", "thanks"}.
		STRATA_METHOD("_open_page", OpenPage)
		std::string OpenPage_Implementation()
		{
			return "{}";
		}
		// What was answered: one of the values offered, and a comment, which may be empty.
		STRATA_METHOD("_open_answer", TakeAnswer)
		void TakeAnswer_Implementation(std::string_view /*unused*/, std::string_view /*unused*/) noexcept(false)
		{
		}
	};

	// The links that were given out. Only what the server compares a link with is kept, never the link itself.
	struct FIrOpenLink : TModel<FIrOpenLink>
	{
		STRATA_MODEL_CLASS(FIrOpenLink)
		static constexpr auto _name = "ir.open.link";
		static constexpr auto _description = "Link to a Page without a Login";
		static constexpr auto _rec_name = "res_model";
		static constexpr bool _by_code = true;

		FChar KeyHash = Char("key_hash").Required().Index().Secret();
		FChar ResModel = Char("res_model").String("Model").Required();
		FInteger ResId = Integer("res_id").String("Record").Required();
		FDatetime Until = Datetime("until").String("Works until").Required().Index();
		FDatetime Answered = Datetime("answered").String("Answered on"); // a page is answered once (the owner, 2026-12-15)

		STRATA_METHOD("_give_out", GiveOut)
		std::string_view GiveOut_Implementation(std::string_view Of, int64_t RecordId, int64_t Days);
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view(std::string_view, int64_t, int64_t)> GiveOutLink{"_give_out"};
		// A new link to the page of this record that works for so many days; "/good" after it chooses that answer already.
		// Empty while the server does not know its own address: an administrator has not logged in over it yet.
		inline std::string_view OpenLinkTo(const FRecordset& Record, int64_t Days)
		{
			return GiveOutLink(Record.Env().Sudo()["ir.open.link"], Record.Env().Hold(Record.Model()), Record.Id(), Days);
		}
	} // namespace Base

} // namespace Strata

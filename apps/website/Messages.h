// What visitors send with the forms on the website. Anybody can send one, without logging in, so nothing of it is trusted: it
// answers the questions of a form that is published, each as that question may be answered, and is kept as a message and
// as nothing else.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>
#include <studio/Documents.h>

#include <cstddef>
#include <string>
#include <string_view>

struct FWebsiteMessage : Strata::TModel<FWebsiteMessage>
{
	STRATA_MODEL_CLASS(FWebsiteMessage)
	static constexpr auto _name = "website.message";
	static constexpr auto _description = "Message from the website";
	static constexpr auto _order = "is_done, id desc";

	Strata::FChar Name = Char("name").String("Form").Required();
	Strata::FChar Person = Char("person").String("From").Help("The first answer to a question for a name.");
	Strata::FChar Email = Char("email");
	Strata::FChar Phone = Char("phone");
	Strata::FText Answers = Text("answers").Required().Help("Every question that was answered, and its answer below it.");
	Strata::FChar Path = Char("path").String("Page").Help("The address of the page it was sent from.");
	Strata::FBoolean IsDone = Boolean("is_done").String("Done").Default(false).Index();
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Contact").OnDelete(Strata::SetNull);
	// The page of the website it was sent from, none for a page of an app. For the server alone, which marks the messages of a page
	// that becomes private by it.
	Strata::FMany2one PageId = Many2one("page_id", "website.page").String("Sent From").OnDelete(Strata::SetNull).Readonly().Secret().Index();
	Strata::FBoolean IsPrivate = Boolean("is_private").String("From a private page").Default(false).Readonly().Index().Help("The page it was sent from is, or was, for some people alone.");

	// Every message a stranger sends has those of the last minutes and of the day counted first.
	Strata::FConstraint BySent = Index("sent", {"create_date"});

	// What was sent stays as it was sent, whoever writes: a person says whether it is done, and who it is from.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// The person as a contact: the one with this e-mail address, else a new one, found and made with the editor's own rights.
	STRATA_METHOD("make_contact", MakeContact)
	bool MakeContact_Implementation();
};

namespace Website
{
	// Somebody was refused for what they sent (`Status` 422), because too much is sent (429), or because the form is not there
	// any more (404); `What` is for them to read.
	struct FTaken
	{
		int Status = 200;
		std::string What;   // the thanks, where it was taken
		std::string Onward; // the page to go on to, or none
	};
	// What was sent is refused for the answer to one question, by its number as answers are counted, from 0.
	struct FAnswerRefused : Strata::FValidationError
	{
		FAnswerRefused(const std::string& Why, size_t Which)
			: FValidationError(Why), Question(Which)
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
		size_t Question;
	};
	// Takes {"path", "query", "form", "edition", "answers": [...], "website"} as sent from the page at `path`, `query` being what
	// stood behind the "?", which an app's page may go by; an answer for each question, in their order: a text, or a list of texts
	// where several can be chosen. What was sent for a question that is not asked after these answers (FormRules.h) is not looked
	// at. "edition": the FormEdition the page was drawn with; "website" is asked of robots alone. `Sender`: a visitor sends from
	// what everybody finds at that address; a person who logged in from the page of the website they may open there.
	enum class ESender
	{
		Visitor,
		Person
	};
	FTaken TakeMessage(const Strata::FEnv& Env, const Studio::FDocument& Sent, ESender Sender);

	// Marks every message sent from those of these pages that are for some people alone. The mark stays, whatever becomes of the page.
	void KeepMessagesPrivate(const Strata::FRecordset& Pages);
} // namespace Website

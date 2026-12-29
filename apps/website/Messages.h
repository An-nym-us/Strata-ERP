// What visitors send with the forms on the website. Anybody can send one, without logging in, so nothing of it is trusted: it
// answers the questions of a form that is published, each as that question may be answered, and is kept as a message and
// as nothing else.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>
#include <studio/Documents.h>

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

	// Every message a stranger sends has those of the last minutes and of the day counted first.
	Strata::FConstraint BySent = Index("sent", {"create_date"});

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
	// Takes {"path", "form", "answers": [...], "website"} as sent from the page at `path`; an answer for each question, in
	// their order: a text, or a list of texts where several can be chosen. "website" is asked of robots alone.
	FTaken TakeMessage(const Strata::FEnv& Env, const Studio::FDocument& Sent);
} // namespace Website

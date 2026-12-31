// Taking what visitors send, and what becomes of it (Messages.h).
#include "Messages.h"
#include "Brought.h"
#include "Content.h"
#include "FormRules.h"
#include "Languages.h"
#include "MessageNotices.h"
#include "Opening.h"
#include "OwnWords.h"
#include "Page.h"
#include "PageDrawing.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <Strata/Base.h>
#include <mail/Mail.h>
#include <mail/wire/Smtp.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;
using Website::EOwnWord;
using Website::MemberOf;
using Website::TextIn;

namespace
{
	constexpr size_t LongestLine = 300, LongestAnswer = 5000; // bytes of an answer: in one line, and in several
	constexpr size_t LongestMessage = 10000;                  // bytes of all answers together
	constexpr int64_t SecondMicros = 1000000, MinuteMicros = 60 * SecondMicros, HourMicros = 60 * MinuteMicros, DayMicros = 24 * HourMicros;
	// review: how many messages the whole website takes, whoever sends them, beside what the route lets each sender send
	// (Website.cpp): there one customer's networks together may have 80 taken in ten minutes by each server, about a tenth of
	// the smaller limit here, so that they alone keep nobody from sending; many customers' together can. After many in one day
	// as many are taken in ten minutes as in one before: a flood then writes a gigabyte a day at the most.
	constexpr uint32_t MostInMinute = 700, ManyInDay = 10000, MostInTenMinutesThen = 700;
	constexpr uint32_t MostOfPerson = 20;  // in ten minutes, of one who logged in
	constexpr uint32_t MostOfVisitor = 20; // in a day, of one sender: a whole office can be one

	// What only the server says of a message, to nobody but itself and those who read messages.
	constexpr auto SaidByServer = std::to_array<std::string_view>({"page_id", "is_private", "form_page", "tell_ids", "told_at", "sender"});

	struct FAnswered
	{
		std::string Person{}, Email{}, Phone{}, Text{};
	};

	// A question, its words as they were asked, its number among the answers, and the words to say what is wrong with one.
	struct FQuestion
	{
		const FDocument* Line;
		std::string_view Asked;
		size_t Number;
		const Website::FOwnWords* Own;
	};

	[[noreturn]] void RefuseAnswer(EOwnWord Why, const FQuestion& Question)
	{
		throw Website::FAnswerRefused(Question.Own->With(Why, Question.Asked), Question.Number);
	}

	// The form of that id on a page, or in the footer all pages share; or null.
	const FDocument* FormIn(const FDocument& Content, std::string_view Id)
	{
		const std::vector<const FDocument*> Forms = Website::FormsIn(Content);
		const auto Found = std::ranges::find_if(Forms, [&](const FDocument* Form)
		{ return TextIn(MemberOf(*Form, "id")) == Id; });
		return Found == Forms.end() ? nullptr : *Found;
	}

	// The page a form was sent from: what it holds, in the language it was shown in, as what can be chosen has other words there;
	// where it stands; and, for one of the website, which it is and whether it is for some people alone.
	struct FSentFrom
	{
		FDocument Content{};
		std::string Path{};
		st_id Page = 0;
		bool bPrivate = false;
	};
	// As whoever sends finds it. A visitor (AnswerAt in Website.cpp): the website's own for everybody or else one of an app; a
	// person who logged in (OpeningRoutes.h): one of the website they may open. None where no page stands.
	std::optional<FSentFrom> PageSentFrom(const FEnv& Env, const FDocument& Site, const Website::FPlace& Place, std::string_view Query, Website::ESender Sender)
	{
		const bool bPerson = Sender == Website::ESender::Person;
		if (const FRecordset Page = bPerson ? Website::OpenedAt(Env, Place.Path) : Website::PublishedAt(Env, Place.Path); !Page.IsEmpty())
		{
			return FSentFrom{.Content = Website::InLanguage(Studio::Parsed(Page.Get("content").AsStr()), Place.Language), .Path = std::string(Page.Get("path").AsStr()), .Page = Page.Id(), .bPrivate = Page.Get("opens").AsStr() != Website::ForEverybody};
		}
		if (bPerson)
		{
			return std::nullopt;
		}
		Website::FKindsAsked Kinds(Env);
		const std::optional<Website::FBroughtPage> Page = Website::PageBrought(Env, Website::AskedOf(Env, Site, Place, Query), Kinds);
		return Page && Page->Onward.empty() ? std::optional(FSentFrom{.Content = Website::InLanguage(Page->Content, Place.Language), .Path = Place.Path}) : std::nullopt;
	}

	// Without what no keyboard types into a form: control characters, a line break where there is one line. Ends are trimmed.
	std::string Cleaned(std::string_view Given, bool bLines)
	{
		std::string Out;
		for (const char Letter : Given)
		{
			const bool bControl = NumberCutTo<unsigned char>(Letter) < 0x20 || Letter == 0x7f; // untested (< as <=): a space is put in for a space
			if (!bControl || (bLines && Letter == '\n'))
			{
				Out += Letter;
			}
			else if (!bLines || Letter != '\r')
			{
				Out += ' ';
			}
		}
		const size_t Start = Out.find_first_not_of(" \n");
		const size_t End = Out.find_last_not_of(" \n");
		return Start == std::string::npos ? std::string() : Out.substr(Start, End + 1 - Start);
	}

	// "a@b.c", roughly: whether letters arrive there is for the letters to find out.
	constexpr bool IsEmail(std::string_view Text) noexcept
	{
		const size_t At = Text.find('@');
		return At > 0 && Text.find('@', At + 1) == std::string_view::npos && !Strata::HasPart(Text, ' ') && Text.find('.', At) != std::string_view::npos && Text.find('.', At) > At + 1 && Text.back() != '.'; // without an "@" no "." is found behind it
	}
	bool IsPhone(std::string_view Text)
	{
		return Text.find_first_not_of("0123456789+()/.- ") == std::string_view::npos && std::ranges::count_if(Text, [](char Letter) noexcept
		{ return Letter >= '0'; }) >= 3; // of these signs the digits alone
	}
	bool IsNumber(std::string_view Text) noexcept
	{
		double Value = 0;
		return ReadNumber(Text, Value, std::chars_format::fixed).bWholeText && std::isfinite(Value); // "nan" is read as one
	}

	// One answer to a question, refused where the question cannot be answered so. Empty is no answer.
	std::string ReadAnswer(const FQuestion& Question, const std::vector<std::string>& Choices, const FDocument& Given)
	{
		const std::string_view Said = TextIn(MemberOf(*Question.Line, "kind"));
		const std::string_view Kind = Website::IsAmong(Website::QuestionKinds, Said) ? Said : Website::QuestionKinds.front();
		if (!Given.is_string())
		{
			RefuseAnswer(EOwnWord::Unreadable, Question);
		}
		std::string const Answer = Cleaned(TextIn(Given), Kind == "long");
		const bool bChosen = Kind == "one" || Kind == "many"; // one of the choices, however long that is
		if (!bChosen && Answer.size() > (Kind == "long" ? LongestAnswer : LongestLine))
		{
			RefuseAnswer(EOwnWord::AnswerTooLong, Question);
		}
		if (Answer.empty())
		{
			return {};
		}
		if (Kind == "email" && !IsEmail(Answer))
		{
			RefuseAnswer(EOwnWord::NoEmail, Question);
		}
		if (Kind == "phone" && !IsPhone(Answer))
		{
			RefuseAnswer(EOwnWord::NoPhone, Question);
		}
		if (Kind == "number" && !IsNumber(Answer))
		{
			RefuseAnswer(EOwnWord::NoNumber, Question);
		}
		if (Kind == "date" && !Website::IsMoment(Answer + " 00:00"))
		{
			RefuseAnswer(EOwnWord::NoDate, Question);
		}
		if (bChosen && std::ranges::find(Choices, Answer) == Choices.end())
		{
			RefuseAnswer(EOwnWord::NoChoice, Question);
		}
		return Kind == "yes" ? Question.Own->TextOf(EOwnWord::Yes) : Answer;
	}

	// Every answer to one question, one below the other: several only where several can be chosen.
	std::string ReadAnswers(const FQuestion& Question, const FDocument& Given)
	{
		const std::vector<std::string> Choices = Website::ChoicesOf(*Question.Line);
		std::string Out;
		if (TextIn(MemberOf(*Question.Line, "kind")) != "many")
		{
			Out = ReadAnswer(Question, Choices, Given);
			return Out;
		}
		if (!Given.is_array() || Given.size() > Choices.size())
		{
			RefuseAnswer(EOwnWord::Unreadable, Question);
		}
		for (const FDocument& One : Given)
		{
			const std::string Answer = ReadAnswer(Question, Choices, One);
			Out += (Out.empty() || Answer.empty() ? "" : "\n") + Answer;
		}
		return Out;
	}

	// Where the first answer of a kind is kept by itself, beside the text of all; null for a kind that has no such place.
	std::string* PlaceFor(std::string_view Kind, FAnswered& Out) noexcept
	{
		if (Kind == "name")
		{
			return &Out.Person;
		}
		if (Kind == "email")
		{
			return &Out.Email;
		}
		return Kind == "phone" ? &Out.Phone : nullptr;
	}

	// Adds what was answered to the message, and to what is known of the person where it is the first of its kind.
	void AddAnswer(FAnswered& To, const FQuestion& Question, const std::string& Answer)
	{
		if (std::string* const First = PlaceFor(TextIn(MemberOf(*Question.Line, "kind")), To); (First != nullptr) && First->empty())
		{
			*First = Answer;
		}
		if (!Answer.empty())
		{
			To.Text += (To.Text.empty() ? "" : "\n\n") + std::string(Question.Asked) + "\n" + Answer;
		}
	}

	// Reads what was sent for each question that is asked after the answers before it. For the others it may be anything: it is
	// neither read nor kept.
	FAnswered ReadForm(const FDocument& Form, const FDocument& Sent, const Website::FOwnWords& Own)
	{
		const FDocument& Lines = Website::LinesOfForm(Form);
		const FDocument& Answers = MemberOf(Sent, "answers");
		const size_t Questions = Lines.size() - NumberAs<size_t>(std::ranges::count_if(Lines, Website::IsStep));
		if (TextIn(MemberOf(Sent, "edition")) != Website::FormEdition(Form) || !Answers.is_array() || Answers.size() != Questions)
		{
			throw FValidationError(Own.TextOf(EOwnWord::OtherForm));
		}
		FAnswered Out;
		std::vector<Website::FGivenAnswer> Given;
		size_t Written = 0;
		for (size_t Nth = 0; Nth < Lines.size(); ++Nth)
		{
			if (Website::IsStep(Lines[Nth]))
			{
				continue;
			}
			if (const std::optional<Website::FRule> Rule = Website::RuleOf(Form, Nth); Rule && !Website::IsAsked(*Rule, Given))
			{
				Given.emplace_back();
				continue;
			}
			const FQuestion Question{.Line = &Lines[Nth], .Asked = TextIn(MemberOf(Lines[Nth], "title")), .Number = Given.size(), .Own = &Own};
			const std::string Answer = ReadAnswers(Question, Answers[Question.Number]);
			if (Answer.empty() && MemberOf(*Question.Line, "needed") == FDocument(true))
			{
				RefuseAnswer(EOwnWord::Needed, Question);
			}
			Written += Answer.size();
			if (Written > LongestMessage)
			{
				throw FValidationError(Own.TextOf(EOwnWord::TooLongTogether));
			}
			AddAnswer(Out, Question, Answer);
			Given.emplace_back(Answer);
		}
		return Out;
	}

	// Whether so many were taken lately that one more has to wait. Those who send at the same moment are asked one after the
	// other, on every server: each finds the messages of all before it. A person who logged in is counted by themselves as well,
	// since the server counts what an address sends for the visitors' route alone. `SentBy`: the visitor (FEnv::RouteSender), none
	// for a person and where it is not known.
	bool IsTooMuch(const FEnv& Env, Website::ESender Sender, const std::string& SentBy)
	{
		Env.LockKey("website.message taken");
		// access: only how many there are
		const auto WereSentWithin = [&](int64_t Micros, uint32_t Many, const FDomain& Among)
		{ return Base::SearchCount(Env.Sudo()["website.message"], (Among && FDomain{{.Field = "create_date", .OperatorCode = ST_GE, .Value = FDatetimeValue{FDatetimeValue::Now().Micros - Micros}}}).Limit(Many)) >= Many; };
		const FDomain Everyone;
		const FDomain Own{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Uid())}};
		const FDomain OfVisitor{{.Field = "sender", .OperatorCode = ST_EQ, .Value = SentBy}};
		return (Sender == Website::ESender::Person && WereSentWithin(10 * MinuteMicros, MostOfPerson, Own)) || (!SentBy.empty() && WereSentWithin(DayMicros, MostOfVisitor, OfVisitor)) || WereSentWithin(MinuteMicros, MostInMinute, Everyone) || (WereSentWithin(DayMicros, ManyInDay, Everyone) && WereSentWithin(10 * MinuteMicros, MostInTenMinutesThen, Everyone));
	}

	// Whether the page became private since it was read here. Until the message is kept nobody changes that: KeepMessagesPrivate then
	// finds it.
	bool BecamePrivate(const FEnv& Env, st_id Page)
	{
		Website::HoldWebsite(Env);
		// access: only whom the page is for, to mark the message
		return Base::SearchCount(Env.Sudo()["website.page"], Website::PrivatePages() && FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Page}}) > 0;
	}

	// Where a form stands, by the number of the page and its id: "12/f1", with 0 for the footer all pages share. Nothing for one on
	// a page of an app, which has no number.
	std::string PlaceOfForm(bool bOnPage, st_id Page, std::string_view Id)
	{
		return bOnPage && Page == 0 ? std::string() : std::format("{}/{}", bOnPage ? Page : 0, Id);
	}

	FValue TextOrNone(const std::string& Text)
	{
		return Text.empty() ? FValue() : FValue(Text);
	}
} // namespace

const char* Website::FAnswerRefused::what() const noexcept
{
	return FValidationError::what();
}

Website::FTaken Website::TakeMessage(const FEnv& Env, const FDocument& Sent, ESender Sender)
{
	const FDocument Site = PublishedSite(Env);
	const FPlace Place = PlaceOf(Site, TextIn(MemberOf(Sent, "path")));
	const FOwnWords Own(Site, LanguageRead(Site, Place.Language, Env.Lang()));
	const std::string_view Id = TextIn(MemberOf(Sent, "form"));
	const std::optional<FSentFrom> Page = PageSentFrom(Env, Site, Place, TextIn(MemberOf(Sent, "query")), Sender);
	const FDocument Shared = InLanguage(Site, Place.Language);
	const FDocument* const OnPage = Page ? FormIn(Page->Content, Id) : nullptr;
	const FDocument* const Form = (OnPage != nullptr) ? OnPage : FormIn(Shared, Id);
	if (Form == nullptr)
	{
		return {.Status = 404, .What = Own.TextOf(EOwnWord::NoForm), .Onward = {}};
	}
	const std::string_view Said = TextIn(MemberOf(*Form, "thanks"));
	const std::string_view To = TextIn(MemberOf(*Form, "to"));
	const auto Thanks = [&]
	{ return FTaken{.Status = 200, .What = Said.empty() ? Own.TextOf(EOwnWord::Thanks) : std::string(Said), .Onward = std::string(IsSafeLink(To) ? To : std::string_view())}; };
	if (!TextIn(MemberOf(Sent, "website")).empty()) // a field no person sees: a robot filled it in, and is not told
	{
		return Thanks();
	}
	const FAnswered Read = ReadForm(*Form, Sent, Own);
	if (Read.Text.empty())
	{
		throw FValidationError(Own.TextOf(EOwnWord::NothingSaid));
	}
	const std::string SentBy = Env.RouteSender();
	if (IsTooMuch(Env, Sender, SentBy))
	{
		return {.Status = 429, .What = Own.TextOf(EOwnWord::TooMuch), .Onward = {}};
	}
	const std::string_view Called = TextIn(MemberOf(*Form, "name"));
	const std::string From = Page ? AddressOf({.Language = Place.Language, .Path = Page->Path}) : std::string("/site");
	const st_id OwnPage = Page ? Page->Page : 0;
	const FValue Record = OwnPage != 0 ? FValue::Ref(OwnPage) : FValue();
	// untested (without "BecamePrivate"): only an editor who writes in the same instant needs it
	const bool bPrivate = OwnPage != 0 && (Page->bPrivate || BecamePrivate(Env, OwnPage));
	const std::vector<st_id> Told = PeopleOfForm(Env, *Form);
	// Nobody follows it by having sent it: a visitor is no user, and a person who logged in may not read what others sent.
	const FContextScope Unfollowed = Env.WithContext({{"mail_create_nosubscribe", true}});
	Base::Create(Env.Sudo()["website.message"], Env.Vals({{"name", Called.empty() ? LOCTEXT("Message", "Message").ToString() : std::string(Called)}, {"person", Read.Person}, {"email", Read.Email}, {"phone", Read.Phone}, {"answers", Read.Text}, {"path", From}, {"page_id", Record}, {"is_private", bPrivate}, {"form_page", PlaceOfForm(OnPage != nullptr, OwnPage, Id)}, {"tell_ids", FValue::Ids(Told)}, {"sender", TextOrNone(SentBy)}}));
	if (!Told.empty())
	{
		TellSoon(Env);
	}
	return Thanks();
}

void Website::KeepMessagesPrivate(const FRecordset& Pages)
{
	std::vector<st_id> Private;
	for (const FRecordset&& Page : Pages.Sudo()) // access: only whom each page is for, to mark what was sent from it
	{
		if (Page.Get("opens").AsStr() != ForEverybody)
		{
			Private.push_back(Page.Id());
		}
	}
	const FRecordset Messages = Pages.Env().Sudo()["website.message"];
	Base::Write(Base::Search(Messages, FDomain{{.Field = "page_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Private)}, {.Field = "is_private", .OperatorCode = ST_EQ, .Value = false}}), Pages.Env().Vals({{"is_private", true}}));
}

bool FWebsiteMessage::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (!Env().IsSudo() && std::ranges::any_of(SaidByServer, [&](std::string_view Said)
	{ return Vals.Has(Said); }))
	{
		throw FUserError(LOCTEXT("SaidByServer", "The server alone says which page a message came from."));
	}
	for (const FRecordset& Message : *this)
	{
		for (const std::string_view Said : {"name", "person", "email", "phone", "answers", "path"})
		{
			if (Vals.Has(Said) && Message.Get(Said).AsStr() != Vals.Get(Said).AsStr())
			{
				throw FUserError(LOCTEXT("StaysAsSent", "What a visitor wrote stays as it was sent."));
			}
		}
	}
	return Super(Vals);
}

bool FWebsiteMessage::MakeContact_Implementation()
{
	for (const FRecordset& Message : *this)
	{
		const std::string_view Address = Message.Get("email").AsStr();
		const std::string_view Called = Message.Get("person").AsStr();
		const std::string_view Number = Message.Get("phone").AsStr();
		if (Address.empty() && Called.empty())
		{
			throw FUserError(LOCTEXT("NobodyToMake", "This message says neither a name nor an e-mail address."));
		}
		FRecordset Contact = Env()["res.partner"].Browse({});
		if (!Address.empty())
		{
			// review: the address is a stranger's word: what staff see and do then, and whether the message should be marked as unproved
			Contact = Base::Search(Env()["res.partner"], FDomain{{.Field = "email", .OperatorCode = ST_EQ, .Value = Address}}.Limit(1));
		}
		if (Contact.IsEmpty())
		{
			Contact = Base::Create(Env()["res.partner"], Env().Vals({{"name", Called.empty() ? Address : Called}, {"email", Address}, {"phone", Number}}));
		}
		Base::Write(Message, Env().Vals({{"partner_id", FValue::Ref(Contact.Id())}}));
	}
	return true;
}

// review: the address is a stranger's word. It is offered and never ticked, shown as it is written and by no name, and left out
// where it is that of a colleague, who would get as a letter what is said here among colleagues.
std::string FWebsiteMessage::MessageRecipients_Implementation(FSuper Super)
{
	FDocument Out = Studio::Parsed(std::string(Super())); // it asks first whether the message may be read
	FDocument& People = Out.at("people");
	const std::string Address(Mail::Trimmed(Get("email").AsStr()));
	// as the contact made from this message, or because they were written to before
	const bool bListed = std::ranges::any_of(People, [Small = Ascii::Lower(Address)](const FDocument& One)
	{ return Ascii::Lower(TextIn(MemberOf(One, "email"))) == Small; });
	// access: only whether a colleague has this address, which is not told
	if (!bListed && Mail::Wire::IsAddress(Address) && Mail::WithAddress(Env().Sudo()["res.users"], "email", Address).IsEmpty())
	{
		People.push_back({{"id", 0}, {"name", Address}, {"email", Address}, {"reason", "typed"}, {"ticked", false}});
	}
	return Out.dump();
}

#undef LOCTEXT_NAMESPACE

// Taking what visitors send, and what becomes of it (Messages.h).
#include "Messages.h"
#include "Content.h"
#include "Languages.h"
#include "Page.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <Strata/Base.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;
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

	struct FAnswered
	{
		std::string Person{}, Email{}, Phone{}, Text{};
	};

	[[noreturn]] void RefuseAnswer(const FLocText& Why, std::string_view Question)
	{
		throw FValidationError(FLocText::Format(Why, Question));
	}

	// The form of that id among sections, or null.
	const FDocument* FormIn(const FDocument& Sections, std::string_view Id)
	{
		for (const FDocument& Section : Sections)
		{
			for (const FDocument& Item : MemberOf(Section, "items"))
			{
				if (TextIn(MemberOf(Item, "type")) == "form" && TextIn(MemberOf(Item, "id")) == Id)
				{
					return &Item;
				}
			}
		}
		return nullptr;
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
	std::string ReadAnswer(const FDocument& Question, std::string_view Asked, const std::vector<std::string>& Choices, const FDocument& Given)
	{
		const std::string_view Kind = Website::IsAmong(Website::QuestionKinds, TextIn(MemberOf(Question, "kind"))) ? TextIn(MemberOf(Question, "kind")) : Website::QuestionKinds.front();
		if (!Given.is_string())
		{
			RefuseAnswer(LOCTEXT("Unreadable", "\"{0}\" cannot be read."), Asked);
		}
		std::string const Answer = Cleaned(TextIn(Given), Kind == "long");
		const bool bChosen = Kind == "one" || Kind == "many"; // one of the choices, however long that is
		if (!bChosen && Answer.size() > (Kind == "long" ? LongestAnswer : LongestLine))
		{
			RefuseAnswer(LOCTEXT("AnswerTooLong", "What you wrote for \"{0}\" is too long."), Asked);
		}
		if (Answer.empty())
		{
			return {};
		}
		if (Kind == "email" && !IsEmail(Answer))
		{
			RefuseAnswer(LOCTEXT("NoEmail", "\"{0}\" has to be an e-mail address, like name@example.com."), Asked);
		}
		if (Kind == "phone" && !IsPhone(Answer))
		{
			RefuseAnswer(LOCTEXT("NoPhone", "\"{0}\" has to be a phone number."), Asked);
		}
		if (Kind == "number" && !IsNumber(Answer))
		{
			RefuseAnswer(LOCTEXT("NoNumber", "\"{0}\" has to be a number."), Asked);
		}
		if (Kind == "date" && !Website::IsMoment(Answer + " 00:00"))
		{
			RefuseAnswer(LOCTEXT("NoDate", "\"{0}\" has to be a day."), Asked);
		}
		if (bChosen && std::ranges::find(Choices, Answer) == Choices.end())
		{
			RefuseAnswer(LOCTEXT("NoChoice", "For \"{0}\", choose from what is offered."), Asked);
		}
		return Kind == "yes" ? LOCTEXT("Yes", "Yes").ToString() : Answer;
	}

	// Every answer to one question, one below the other: several only where several can be chosen.
	std::string ReadAnswers(const FDocument& Question, std::string_view Asked, const FDocument& Given)
	{
		const std::vector<std::string> Choices = Website::ChoicesOf(Question);
		std::string Out;
		if (TextIn(MemberOf(Question, "kind")) != "many")
		{
			Out = ReadAnswer(Question, Asked, Choices, Given);
			return Out;
		}
		if (!Given.is_array() || Given.size() > Choices.size())
		{
			RefuseAnswer(LOCTEXT("Unreadable", "\"{0}\" cannot be read."), Asked);
		}
		for (const FDocument& One : Given)
		{
			const std::string Answer = ReadAnswer(Question, Asked, Choices, One);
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

	FAnswered ReadForm(const FDocument& Form, const FDocument& Answers)
	{
		const FDocument& Questions = MemberOf(Form, "list");
		if (!Answers.is_array() || Answers.size() != Questions.size())
		{
			throw FValidationError(LOCTEXT("OtherForm", "The form was changed in the meantime. Load the page again, please."));
		}
		FAnswered Out;
		size_t Written = 0;
		for (size_t Nth = 0; Nth < Questions.size(); ++Nth)
		{
			const FDocument& Question = Questions[Nth];
			const std::string_view Asked = TextIn(MemberOf(Question, "title"));
			const std::string_view Kind = TextIn(MemberOf(Question, "kind"));
			const std::string Answer = ReadAnswers(Question, Asked, Answers[Nth]);
			if (Answer.empty() && MemberOf(Question, "needed") == FDocument(true))
			{
				RefuseAnswer(LOCTEXT("Needed", "\"{0}\" is still open."), Asked);
			}
			Written += Answer.size();
			if (Written > LongestMessage)
			{
				throw FValidationError(LOCTEXT("TooLongTogether", "Your answers are too long together. Make them shorter, please."));
			}
			if (std::string* const First = PlaceFor(Kind, Out); (First != nullptr) && First->empty())
			{
				*First = Answer;
			}
			if (!Answer.empty())
			{
				Out.Text += (Out.Text.empty() ? "" : "\n\n") + std::string(Asked) + "\n" + Answer;
			}
		}
		return Out;
	}

	// Whether so many were taken lately that one more has to wait. Those who send at the same moment are asked one after the
	// other, on every server: each finds the messages of all before it.
	bool IsTooMuch(const FEnv& Env)
	{
		Env.LockKey("website.message taken");
		const auto WereSentWithin = [&](int64_t Micros, uint32_t Many)
		{ return Base::SearchCount(Env.Sudo()["website.message"], FDomain{{.Field = "create_date", .OperatorCode = ST_GE, .Value = FDatetimeValue{FDatetimeValue::Now().Micros - Micros}}}.Limit(Many)) >= Many; };
		return WereSentWithin(MinuteMicros, MostInMinute) || (WereSentWithin(DayMicros, ManyInDay) && WereSentWithin(10 * MinuteMicros, MostInTenMinutesThen));
	}
} // namespace

Website::FTaken Website::TakeMessage(const FEnv& Env, const FDocument& Sent)
{
	const FDocument Site = PublishedSite(Env);
	const FPlace Place = PlaceOf(Site, TextIn(MemberOf(Sent, "path")));
	const std::string_view Path = Place.Path;
	const std::string_view Id = TextIn(MemberOf(Sent, "form"));
	const FRecordset Page = IsPagePath(Path) ? Base::Search(Env["website.page"], FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}, {.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}}.Limit(1)) : Env["website.page"].Browse({});
	// In the language it was shown in: what can be chosen has other words there.
	const FDocument Content = InLanguage(Page.IsEmpty() ? FDocument() : Studio::Parsed(Page.Get("content").AsStr()), Place.Language);
	const FDocument Shared = InLanguage(Site, Place.Language);
	const FDocument* const OnPage = FormIn(MemberOf(Content, "sections"), Id);
	const FDocument* const Form = (OnPage != nullptr) ? OnPage : FormIn(MemberOf(Shared, "footer"), Id);
	if (Form == nullptr)
	{
		return {.Status = 404, .What = LOCTEXT("NoForm", "This form is not here any more. Load the page again, please.").ToString(), .Onward = {}};
	}
	const std::string_view Said = TextIn(MemberOf(*Form, "thanks"));
	const std::string_view To = TextIn(MemberOf(*Form, "to"));
	const auto Thanks = [&]
	{ return FTaken{.Status = 200, .What = Said.empty() ? LOCTEXT("Thanks", "Thank you. We have your message.").ToString() : std::string(Said), .Onward = std::string(IsSafeLink(To) ? To : std::string_view())}; };
	if (!TextIn(MemberOf(Sent, "website")).empty()) // a field no person sees: a robot filled it in, and is not told
	{
		return Thanks();
	}
	const FAnswered Read = ReadForm(*Form, MemberOf(Sent, "answers"));
	if (Read.Text.empty())
	{
		throw FValidationError(LOCTEXT("NothingSaid", "Nothing is filled in yet."));
	}
	if (IsTooMuch(Env))
	{
		return {.Status = 429, .What = LOCTEXT("TooMuch", "Many messages are arriving just now. Try again in a while, please.").ToString(), .Onward = {}};
	}
	const std::string_view Called = TextIn(MemberOf(*Form, "name"));
	Base::Create(Env.Sudo()["website.message"], Env.Vals({{"name", Called.empty() ? LOCTEXT("Message", "Message").ToString() : std::string(Called)}, {"person", Read.Person}, {"email", Read.Email}, {"phone", Read.Phone}, {"answers", Read.Text}, {"path", Page.IsEmpty() ? std::string("/site") : AddressOf(Place)}}));
	return Thanks();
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

#undef LOCTEXT_NAMESPACE

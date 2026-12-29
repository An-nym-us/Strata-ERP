// Pages opened without a login: whose a secret link is, what the record's model wants to ask, and drawing it. See OpenPages.h.
#include <base/OpenPages.h>

#include "Strata/BaseModels.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "basics/Crypto.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include <base/models/ir_open_page.h>

#include <algorithm>
#include <json.hpp>
#include <pugixml.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "OpenPages"

namespace Strata::Core::OpenPages
{
	namespace
	{

		using FQuestion = nlohmann::json;

		constexpr size_t MostCommentBytes = 8000;

		constexpr const char* Style = R"(
:root { color-scheme: light dark }
body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #f3f4f8; color: #1f2430; font: 16px/1.5 system-ui, "Segoe UI", sans-serif }
main { box-sizing: border-box; width: min(34rem, 100vw); padding: 2.5rem 2rem; border-radius: 1rem; background: #fff; box-shadow: 0 10px 40px #1f243022; text-align: center; animation: rise .5s ease-out }
h1 { margin: 0 0 .5rem; font-size: 1.5rem }
p { margin: 0 0 1.5rem; color: #5b6170; white-space: pre-line }
fieldset { display: flex; justify-content: center; gap: 1rem; margin: 0 0 1.5rem; padding: 0; border: 0 }
label.face { flex: 1; padding: 1rem .5rem; border: 2px solid transparent; border-radius: .75rem; cursor: pointer; opacity: .55; transition: .2s }
label.face:hover { opacity: 1; transform: translateY(-3px) }
label.face:has(input:checked) { opacity: 1; border-color: currentColor; transform: scale(1.04) }
label.face:has(input:focus-visible) { outline: 2px solid #4f46e5; outline-offset: 2px }
label.face input { position: absolute; opacity: 0 }
svg { display: block; width: 4rem; height: 4rem; margin: 0 auto .5rem }
.good { color: #15803d } .okay { color: #b45309 } .bad { color: #b91c1c }
textarea { box-sizing: border-box; width: 100%; min-height: 6rem; margin: .25rem 0 1.5rem; padding: .75rem; border: 1px solid #c9ccd6; border-radius: .5rem; background: transparent; color: inherit; font: inherit }
.comment { display: block; text-align: left; color: #5b6170 }
button { padding: .7rem 2rem; border: 0; border-radius: .5rem; background: #4f46e5; color: #fff; font: inherit; font-weight: 600; cursor: pointer }
button:hover { background: #4338ca }
@keyframes rise { from { opacity: 0; transform: translateY(12px) } }
@media (prefers-color-scheme: dark) { body { background: #14161d; color: #e6e8ee } main { background: #1d2029 } p, .comment { color: #a3a9b8 } .good { color: #4ade80 } .okay { color: #fbbf24 } .bad { color: #f87171 } textarea { border-color: #3b4050 } }
@media (prefers-reduced-motion: reduce) { * { animation: none; transition: none } }
)";

		std::string TextIn(const FQuestion& Question, const char* Key)
		{
			return Question.value(Key, std::string());
		}

		pugi::xml_node Add(pugi::xml_node To, const char* Tag, std::initializer_list<std::pair<const char*, std::string>> Attributes = {}, const std::string& Text = {})
		{
			pugi::xml_node Node = To.append_child(Tag);
			for (const auto& [Name, Value] : Attributes)
			{
				Node.append_attribute(Name).set_value(Value.c_str());
			}
			if (!Text.empty())
			{
				Node.append_child(pugi::node_pcdata).set_value(Text.c_str());
			}
			return Node;
		}

		// An empty page with this title, and its middle to write in. What is written there is text: nothing of it is read as HTML.
		pugi::xml_node Begin(pugi::xml_document& Page, const std::string& Title)
		{
			Page.append_child(pugi::node_doctype).set_value("html");
			const pugi::xml_node Html = Page.append_child("html");
			const pugi::xml_node Head = Add(Html, "head");
			Add(Head, "meta", {{"charset", "utf-8"}});
			Add(Head, "meta", {{"name", "viewport"}, {"content", "width=device-width, initial-scale=1"}});
			Add(Head, "meta", {{"name", "robots"}, {"content", "noindex"}});
			Add(Head, "title", {}, Title);
			Add(Head, "style", {}, Style);
			const pugi::xml_node Main = Add(Add(Html, "body"), "main");
			Add(Main, "h1", {}, Title);
			return Main;
		}

		std::string Written(const pugi::xml_document& Page)
		{
			std::ostringstream Out;
			Page.save(Out, "", pugi::format_raw | pugi::format_no_declaration | pugi::format_no_empty_element_tags, pugi::encoding_utf8);
			return Out.str();
		}

		const char* MouthOf(std::string_view Face) noexcept
		{
			if (Face == "good")
			{
				return "M20 38q12 14 24 0";
			}
			if (Face == "bad")
			{
				return "M20 46q12-14 24 0";
			}
			return "M21 42h22";
		}

		// A round face that smiles, looks ahead or frowns.
		void DrawFace(pugi::xml_node To, const std::string& Face)
		{
			const pugi::xml_node Picture = Add(To, "svg", {{"viewBox", "0 0 64 64"}, {"fill", "none"}, {"stroke", "currentColor"}, {"stroke-width", "4"}, {"stroke-linecap", "round"}, {"aria-hidden", "true"}});
			Add(Picture, "circle", {{"cx", "32"}, {"cy", "32"}, {"r", "28"}});
			Add(Picture, "path", {{"d", "M23 25v2M41 25v2"}});
			Add(Picture, "path", {{"d", MouthOf(Face)}});
		}

		bool IsOffered(const FQuestion& Question, std::string_view Choice)
		{
			const FQuestion Choices = Question.value("choices", FQuestion::array());
			return std::ranges::any_of(Choices, [Choice](const FQuestion& One)
			{ return TextIn(One, "value") == Choice; });
		}

		std::string DrawQuestion(const FQuestion& Question, std::string_view Pressed, std::string_view Secret)
		{
			pugi::xml_document Page;
			const pugi::xml_node Main = Begin(Page, TextIn(Question, "title"));
			Add(Main, "p", {}, TextIn(Question, "text"));
			const pugi::xml_node Form = Add(Main, "form", {{"method", "post"}, {"action", "/open/" + std::string(Secret)}});
			const pugi::xml_node Faces = Add(Form, "fieldset");
			const std::string Chosen = IsOffered(Question, Pressed) ? std::string(Pressed) : TextIn(Question, "chosen");
			for (const FQuestion& One : Question.value("choices", FQuestion::array()))
			{
				const pugi::xml_node Label = Add(Faces, "label", {{"class", "face " + TextIn(One, "face")}});
				pugi::xml_node Button = Add(Label, "input", {{"type", "radio"}, {"name", "choice"}, {"value", TextIn(One, "value")}, {"required", ""}});
				if (TextIn(One, "value") == Chosen)
				{
					Button.append_attribute("checked");
				}
				DrawFace(Label, TextIn(One, "face"));
				Add(Label, "span", {}, TextIn(One, "label"));
			}
			const pugi::xml_node Comment = Add(Form, "label", {{"class", "comment"}}, TextIn(Question, "comment_label"));
			Add(Comment, "textarea", {{"name", "comment"}, {"maxlength", "2000"}}, TextIn(Question, "comment"));
			Add(Form, "button", {{"type", "submit"}}, TextIn(Question, "send"));
			return Written(Page);
		}

		FPage Say(int Status, const std::string& Title, const std::string& Text)
		{
			pugi::xml_document Page;
			Add(Begin(Page, Title), "p", {}, Text);
			return {.Status = Status, .Html = Written(Page)};
		}

		// The same words for a link that ended, one whose record is gone and one that never was.
		FPage NoSuchPage()
		{
			return Say(404, LOCTEXT("Ended", "This link does not work any more").ToString(), LOCTEXT("EndedWhy", "It may be too old, or not all of it was copied.").ToString());
		}

		// A link that works, and the record it leads to; neither when it does not work.
		struct FLinked
		{
			FRecordset Link;
			FRecordset Record;
		};
		FLinked Follow(const Strata::FEnv& System, std::string_view Secret)
		{
			const FRecordset Link = Base::Search(System["ir.open.link"], FDomain{{.Field = "key_hash", .OperatorCode = ST_EQ, .Value = Crypto::Sha256Hex(Secret)}, {.Field = "until", .OperatorCode = ST_GT, .Value = Now()}}.Limit(1));
			const FModelClass* Model = Link.IsEmpty() ? nullptr : Owner(System.Raw())->ModelRegistry->Get(FindPermanentName(Link.Get("res_model").AsStr()));
			return (Model != nullptr) ? FLinked{.Link = Link, .Record = System[Model->NameText].Browse({Link.Get("res_id").AsInt()}).Exists()} : FLinked{};
		}

		// The page was answered before: thanked again, and nothing is taken.
		FPage AnsweredBefore(const FQuestion& Question, int Status)
		{
			return Say(Status, TextIn(Question, "thanks"), LOCTEXT("AnsweredBefore", "This was answered already.").ToString());
		}

		// Whether the link still takes an answer, asked of the database once its row is held: of two answers at once, one is taken.
		bool StillOpen(const FRecordset& Link)
		{
			Owner(Link.Env().Raw())->Store().LockRow(ClassOf(Link)->Table, Link.Id()); // access: the system's own link row, found by its secret
			return !Base::Search(Link, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue(Link.Id())}, {.Field = "answered", .OperatorCode = ST_EQ, .Value = FValue()}}).IsEmpty();
		}

		// What `Make` gives for the record of a link, in an environment of the system's own. What goes wrong is for the log.
		template <typename MakeType>
		FPage For(std::string_view Secret, const MakeType& Make)
		{
			try
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const Strata::FEnv System{Handle.get()};
				const FLinked Found = Follow(System, Secret);
				FPage Out = NoSuchPage();
				if (!Found.Record.IsEmpty())
				{
					Out = Make(Cast<FIrOpenPage>(Found.Record), Found.Link);
					System.Commit();
				}
				return Out;
			}
			catch (const std::exception& Problem)
			{
				std::cerr << "strata server: a page opened from an email failed: " << ForLog(Problem) << "\n";
				return Say(500, LOCTEXT("Failed", "That did not work").ToString(), LOCTEXT("FailedWhy", "Please try again in a moment.").ToString());
			}
		}

	} // namespace

	FPage Show(std::string_view Secret, std::string_view Choice)
	{
		return For(Secret, [&](const FIrOpenPage& Record, const FRecordset& Link)
		{
			// not fuzzed: written by the app whose question it is
			const FQuestion Question = FQuestion::parse(Record.OpenPage());
			return Link.Get("answered").IsNull() ? FPage{.Status = 200, .Html = DrawQuestion(Question, Choice, Secret)} : AnsweredBefore(Question, 200);
		});
	}

	// What somebody without a login can send: one of the answers offered, and a text of a limited length, for one record
	FPage Take(std::string_view Secret, std::string_view Choice, std::string_view Comment)
	{
		return For(Secret, [&](const FIrOpenPage& Record, const FRecordset& Link)
		{
			// not fuzzed: written by the app whose question it is
			const FQuestion Question = FQuestion::parse(Record.OpenPage());
			if (!StillOpen(Link))
			{
				return AnsweredBefore(Question, 409);
			}
			if (!IsOffered(Question, Choice) || Comment.size() > MostCommentBytes || !IsUtf8(Comment))
			{
				return FPage{.Status = 400, .Html = DrawQuestion(Question, Choice, Secret)};
			}
			Record.TakeAnswer(Choice, Comment);
			Base::Write(Link, Link.Env().Vals({{"answered", Now()}}));
			return Say(200, TextIn(Question, "thanks"), {});
		});
	}

} // namespace Strata::Core::OpenPages

namespace Strata
{

	std::string_view FIrOpenLink::GiveOut_Implementation(std::string_view Of, int64_t RecordId, int64_t Days)
	{
		Base::Unlink(Base::Search(*this, FDomain{{.Field = "until", .OperatorCode = ST_LT, .Value = Now()}}.Limit(1000)));
		const std::string Address = Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).GetParam("web.base.url", "");
		if (Address.empty())
		{
			return {};
		}
		const std::string Secret = Core::Crypto::NewToken();
		Base::Create(*this, Env().Vals({{"key_hash", Core::Crypto::Sha256Hex(Secret)}, {"res_model", Of}, {"res_id", RecordId}, {"until", Now().AddSeconds(static_cast<double>(Days) * 86400)}}));
		return Env().Hold(Address + "/open/" + Secret);
	}

} // namespace Strata

#undef LOCTEXT_NAMESPACE

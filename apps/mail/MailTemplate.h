// Texts for emails, written once and used again: each belongs to one kind of record, may name fields of it, which are filled
// in from the record it is used on, and may be there in several languages, of which a letter takes the customer's.
#pragma once
#include "MailOut.h"

#include <base/models/ir_wording.h>

#include <functional>
#include <optional>
#include <string>
#include <utility>

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{

	// A text with each field it names, written {{partner_id.name}}, replaced by what `Say` gives for it. None when that is longer
	// than a message may be, which is known before more is added: a short text can name a long field thousands of times.
	inline std::optional<std::string> WithFields(std::string_view Text, const std::function<std::string(std::string_view Path)>& Say)
	{
		std::string Out;
		for (size_t Open = Text.find("{{"); Open != std::string_view::npos; Open = Text.find("{{"))
		{
			const size_t Close = Text.find("}}", Open);
			if (Close == std::string_view::npos)
			{
				break;
			}
			const std::string Value = Say(Trimmed(Text.substr(Open + 2, Close - Open - 2)));
			if (Out.size() + Open + Value.size() > MostMessageBytes)
			{
				return std::nullopt;
			}
			Out += Text.substr(0, Open);
			Out += Value;
			Text.remove_prefix(Close + 2);
		}
		if (Out.size() + Text.size() > MostMessageBytes)
		{
			return std::nullopt;
		}
		return Out + std::string(Text);
	}

	// Whether a path goes through a record's messages. What stands there was written to be read here, notes among it that are for
	// colleagues alone, and a letter leaves the company: so no text for one names them.
	inline bool GoesThroughMessages(std::string_view Path)
	{
		return Strata::HasPart("." + std::string(Path) + ".", ".message_ids.");
	}

	// The same filled in from a record, with the rights of its environment. Three dots stand where nothing is, or nothing the
	// writer may see: they read the letter before it goes out.
	inline std::optional<std::string> FilledIfShort(std::string_view Text, const Strata::FRecordset& Record)
	{
		return WithFields(Text, [&Record](std::string_view Path)
		{
			const bool bThere = !GoesThroughMessages(Path) && Strata::Base::LeadsToField(Record.Env(), Record.Env().Hold(Record.Model()), Path); // not, once the app that had it is gone
			const std::string Value(bThere ? Strata::Base::Worded(Record, Path) : std::string_view());
			return Value.empty() ? std::string("\xE2\x80\xA6") : Value;
		});
	}

	// The same for a letter that is to go out: refused when it is too long for one.
	inline std::string Filled(std::string_view Text, const Strata::FRecordset& Record)
	{
		std::optional<std::string> Out = FilledIfShort(Text, Record);
		if (!Out)
		{
			throw Strata::FError(TooLongText());
		}
		return std::move(*Out);
	}

	// Refuses a text that names what is not a field of the model, or is itself longer than a message.
	inline void CheckFields(const Strata::FEnv& Env, std::string_view Model, std::string_view Text)
	{
		const std::optional<std::string> Checked = WithFields(Text, [&](std::string_view Path)
		{
			if (GoesThroughMessages(Path) || !Strata::Base::LeadsToField(Env, Model, Path))
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoField", "The text names a field there is not: {0}. Choose fields from the list."), Path));
			}
			return std::string();
		});
		if (!Checked)
		{
			throw Strata::FError(TooLongText());
		}
	}

} // namespace Mail

struct FMailTemplate : Strata::TModel<FMailTemplate>
{
	STRATA_MODEL_CLASS(FMailTemplate)
	static constexpr auto _name = "mail.template";
	static constexpr auto _description = "Email Text";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required().Help("What it is called where somebody picks it.");
	Strata::FSelection RecordKind = Selection("model", {}).ModelsWith("mail.thread").String("Used on").Required();
	Strata::FChar Subject = Char("subject").Help("Empty: the name of the record.");
	Strata::FText Body = Text("body").String("Text").Required();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FOne2many OtherIds = One2many("other_ids", "mail.template.other", "template_id").String("In other languages");
	Strata::FText Example = Text("example").Compute("_compute_example").Depends({"model", "subject", "body"}).Help("As it reads on the latest record there is.");

	STRATA_METHOD("_compute_example", ComputeExample)
	void ComputeExample_Implementation()
	{
		for (const FMailTemplate& Template : *this)
		{
			const std::string Model(Template.Get("model").AsStr());
			const bool bSeen = Mail::HasModel(Env(), Model) && Mail::MayReadSome(Env().Sudo(false)[Model]);
			const Strata::FRecordset Latest = bSeen ? Strata::Base::Search(Env().Sudo(false)[Model], Strata::FDomain{}.OrderBy("id desc").Limit(1)) : Env()["mail.template"].Browse(nullptr, 0);
			Template.Set("example", Latest.IsEmpty() ? Strata::FValue() : Env().Hold(Template.ExampleOn(Latest)));
		}
	}
	// As it reads on this record; where it comes out too long for a letter, that is said in its place, and the text can still be
	// opened and mended.
	[[nodiscard]] std::string ExampleOn(const Strata::FRecordset& Record) const
	{
		const std::optional<std::string> Title = Mail::FilledIfShort(Get("subject").AsStr(), Record);
		const std::optional<std::string> Text = Mail::FilledIfShort(Get("body").AsStr(), Record);
		if (!Title || !Text)
		{
			return Mail::TooLongText().ToString();
		}
		return (Title->empty() ? std::string(Strata::Base::DisplayName(Record)) : *Title) + "\n\n" + *Text;
	}
	STRATA_CONSTRAINS("_check_fields", CheckFieldsNamed, "model", "subject", "body")
	void CheckFieldsNamed_Implementation()
	{
		for (const FMailTemplate& Template : *this)
		{
			Mail::CheckFields(Env(), Template.Get("model").AsStr(), Template.Get("subject").AsStr());
			Mail::CheckFields(Env(), Template.Get("model").AsStr(), Template.Get("body").AsStr());
		}
	}

	// The subject and the text in a language ("fr_BE"): its own, else that of the language without its country, else the first.
	[[nodiscard]] std::pair<std::string, std::string> In(std::string_view Lang) const
	{
		std::pair<std::string, std::string> Out{Get("subject").AsStr(), Get("body").AsStr()};
		// "fr" comes before "fr_BE": the last that fits is the nearest.
		for (const Strata::FRecordset&& Other : Strata::Base::Search(Env()["mail.template.other"], Strata::FDomain{{.Field = "template_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Id())}}.OrderBy("lang")))
		{
			const std::string Its(Other.Get("lang").AsStr());
			const bool bFits = Lang == Its || Lang.starts_with(Its + "_");
			if (bFits)
			{
				Out.first = Other.Get("subject").IsNull() ? Get("subject").AsStr() : Other.Get("subject").AsStr();
				Out.second = Other.Get("body").AsStr();
			}
		}
		return Out;
	}
};

struct FMailTemplateOther : Strata::TModel<FMailTemplateOther>
{
	STRATA_MODEL_CLASS(FMailTemplateOther)
	static constexpr auto _name = "mail.template.other";
	static constexpr auto _description = "Email Text in another Language";
	static constexpr auto _order = "lang";
	static constexpr auto _rec_name = "lang";

	Strata::FMany2one TemplateId = Many2one("template_id", "mail.template").Required().OnDelete(Strata::Cascade);
	Strata::FSelection RecordKind = Selection("model", {}).Related("template_id.model").String("Used on");
	Strata::FChar Lang = Char("lang").String("Language").Required();
	Strata::FChar Subject = Char("subject").Help("Empty: as in the first language.");
	Strata::FText Body = Text("body").String("Text").Required();

	Strata::FConstraint OneEach = Unique("template_lang_unique", {"template_id", "lang"}, "This text is there in that language already.");

	STRATA_CONSTRAINS("_check_fields", CheckFieldsNamed, "subject", "body")
	void CheckFieldsNamed_Implementation()
	{
		for (const FMailTemplateOther& Other : *this)
		{
			const std::string Model(Other.Related("template_id").Get("model").AsStr());
			Mail::CheckFields(Env(), Model, Other.Get("subject").AsStr());
			Mail::CheckFields(Env(), Model, Other.Get("body").AsStr());
		}
	}
};

#undef LOCTEXT_NAMESPACE

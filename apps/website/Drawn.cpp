// Writes what other apps draw (Drawn.h) as HTML: the one place where a tree becomes text. Everything here goes by a closed
// list, since an app may put into its tree what a stranger typed, and may have a mistake.
// review: the lists below and what may stand in what are all that keeps a tree from being more than a drawing.
#include "Drawn.h"
#include "BroughtKinds.h"
#include "Drawings.h"
#include "Languages.h"
#include "Markup.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Studio::Escaped;
using Studio::FDocument;

namespace
{
	// ---- the tags ----

	// What a tag is to the one it stands in, a bit for each, ...
	constexpr unsigned Words = 1U << 0U, Inline = 1U << 1U, Block = 1U << 2U, Entry = 1U << 3U, Rows = 1U << 4U, OfRow = 1U << 5U, Cell = 1U << 6U;
	constexpr unsigned Pair = 1U << 7U, Option = 1U << 8U, Summary = 1U << 9U, Legend = 1U << 10U, Caption = 1U << 11U;
	// ... and what cannot stand within another of its like, however deep: something to press, a form, a label.
	constexpr unsigned Acts = 1U << 12U, Form = 1U << 13U, Label = 1U << 14U;
	constexpr unsigned Phrase = Words | Inline, Flow = Phrase | Block;

	struct FTag
	{
		std::string_view Name;
		unsigned Is = 0;
		unsigned Holds = 0;
		unsigned Bans = 0;
	};
	// A browser mends a tag that stands where it cannot by moving it, or by closing what is around it: so it is left out here.
	constexpr auto Tags = std::to_array<FTag>({
		{.Name = "div", .Is = Block, .Holds = Flow},
		{.Name = "span", .Is = Inline, .Holds = Phrase},
		{.Name = "p", .Is = Block, .Holds = Phrase},
		{.Name = "h2", .Is = Block, .Holds = Phrase},
		{.Name = "h3", .Is = Block, .Holds = Phrase},
		{.Name = "h4", .Is = Block, .Holds = Phrase},
		{.Name = "ul", .Is = Block, .Holds = Entry},
		{.Name = "ol", .Is = Block, .Holds = Entry},
		{.Name = "li", .Is = Entry, .Holds = Flow},
		{.Name = "a", .Is = Inline | Acts, .Holds = Flow, .Bans = Acts},
		{.Name = "figure", .Is = Block, .Holds = Flow | Caption},
		{.Name = "figcaption", .Is = Caption, .Holds = Flow},
		{.Name = "table", .Is = Block, .Holds = Rows | OfRow},
		{.Name = "thead", .Is = Rows, .Holds = OfRow},
		{.Name = "tbody", .Is = Rows, .Holds = OfRow},
		{.Name = "tr", .Is = OfRow, .Holds = Cell},
		{.Name = "th", .Is = Cell, .Holds = Flow},
		{.Name = "td", .Is = Cell, .Holds = Flow},
		{.Name = "dl", .Is = Block, .Holds = Pair},
		{.Name = "dt", .Is = Pair, .Holds = Phrase},
		{.Name = "dd", .Is = Pair, .Holds = Flow},
		{.Name = "nav", .Is = Block, .Holds = Flow},
		{.Name = "details", .Is = Block | Acts, .Holds = Flow | Summary},
		{.Name = "summary", .Is = Summary, .Holds = Phrase},
		{.Name = "strong", .Is = Inline, .Holds = Phrase},
		{.Name = "small", .Is = Inline, .Holds = Phrase},
		{.Name = "del", .Is = Inline, .Holds = Phrase},
		{.Name = "time", .Is = Inline, .Holds = Phrase},
		{.Name = "form", .Is = Block | Form, .Holds = Flow, .Bans = Form},
		{.Name = "fieldset", .Is = Block, .Holds = Flow | Legend},
		{.Name = "legend", .Is = Legend, .Holds = Phrase},
		{.Name = "label", .Is = Inline | Label, .Holds = Phrase, .Bans = Label},
		{.Name = "input", .Is = Inline | Acts, .Holds = 0}, // the one that has no end
		{.Name = "select", .Is = Inline | Acts, .Holds = Option},
		{.Name = "option", .Is = Option, .Holds = Words},
		{.Name = "textarea", .Is = Inline | Acts, .Holds = Words},
		{.Name = "button", .Is = Inline | Acts, .Holds = Phrase, .Bans = Acts},
		{.Name = "output", .Is = Inline, .Holds = Phrase},
	});

	// ---- the attributes ----

	enum class EValue : uint8_t
	{
		Classes,
		Id,
		Address,
		Nofollow,
		Any, // a text: it is escaped, and means nothing
		Flag,
		Role,
		Moment,
		Name,
		InputKind,
		ButtonKind,
		Figure,
		Filling, // what a browser may fill in by itself
		ItemWord,
		ItemKind,
	};
	struct FAttribute
	{
		std::string_view Name;
		EValue Kind = EValue::Any;
		std::string_view On = {}; // the tags that can have it, a blank around each; none for all
	};
	constexpr auto Attributes = std::to_array<FAttribute>({
		{.Name = "class", .Kind = EValue::Classes},
		{.Name = "id", .Kind = EValue::Id},
		{.Name = "href", .Kind = EValue::Address, .On = " a "},
		{.Name = "rel", .Kind = EValue::Nofollow, .On = " a "},
		{.Name = "title", .Kind = EValue::Any},
		{.Name = "role", .Kind = EValue::Role},
		{.Name = "hidden", .Kind = EValue::Flag},
		{.Name = "datetime", .Kind = EValue::Moment, .On = " time del "},
		{.Name = "name", .Kind = EValue::Name, .On = " input select textarea button output "},
		{.Name = "value", .Kind = EValue::Any, .On = " input button option "},
		{.Name = "type", .Kind = EValue::InputKind, .On = " input "},
		{.Name = "type", .Kind = EValue::ButtonKind, .On = " button "},
		{.Name = "min", .Kind = EValue::Figure, .On = " input "},
		{.Name = "max", .Kind = EValue::Figure, .On = " input "},
		{.Name = "step", .Kind = EValue::Figure, .On = " input "},
		{.Name = "maxlength", .Kind = EValue::Figure, .On = " input textarea "},
		{.Name = "required", .Kind = EValue::Flag, .On = " input select textarea "},
		{.Name = "checked", .Kind = EValue::Flag, .On = " input "},
		{.Name = "selected", .Kind = EValue::Flag, .On = " option "},
		{.Name = "disabled", .Kind = EValue::Flag, .On = " input select textarea button option fieldset "},
		{.Name = "for", .Kind = EValue::Id, .On = " label output "},
		{.Name = "autocomplete", .Kind = EValue::Filling, .On = " input select textarea form "},
		{.Name = "itemprop", .Kind = EValue::ItemWord},
		{.Name = "itemscope", .Kind = EValue::Flag},
		{.Name = "itemtype", .Kind = EValue::ItemKind},
	});
	constexpr auto InputKinds = std::to_array<std::string_view>({"text", "email", "tel", "number", "radio", "checkbox", "hidden", "submit", "button"});
	constexpr auto ButtonKinds = std::to_array<std::string_view>({"submit", "button"});
	constexpr auto Fillings = std::to_array<std::string_view>({"on", "off", "name", "given-name", "family-name", "organization", "email", "tel", "street-address", "address-line1", "address-line2", "address-level1", "address-level2", "postal-code", "country", "country-name"});
	constexpr auto ItemKinds = std::to_array<std::string_view>({"https://schema.org/Product", "https://schema.org/Offer"});
	// The classes of the website's stylesheet that an app may use. What the script looks for by its class is none of them.
	constexpr auto SharedClasses = std::to_array<std::string_view>({"button", "line", "full", "spark", "form", "question", "tick", "card", "table", "unseen", "align-middle", "align-right"});
	constexpr std::string_view RobotsName = "website"; // of the box no person sees (RobotsBox)

	constexpr size_t LongestWord = 40, LongestClasses = 200; // characters

	// Whether a text is nothing but small letters and these, and no longer than that.
	bool IsMadeOf(std::string_view Text, std::string_view Others, size_t Longest)
	{
		return Text.size() <= Longest && std::ranges::all_of(Text, [&](char Letter) noexcept
		{ return (Letter >= 'a' && Letter <= 'z') || Strata::HasPart(Others, Letter); });
	}

	// Whether a word begins with the name of the app and a dash, "shop-card": so nothing an app names meets what the page, the
	// script or another app calls the same.
	bool IsNamedAfter(std::string_view Word, std::string_view App)
	{
		std::string Start = std::string(App).append("-");
		std::ranges::replace(Start, '_', '-');
		return Word.size() > Start.size() && Word.starts_with(Start);
	}

	bool AreClasses(std::string_view Text, std::string_view App)
	{
		if (!IsMadeOf(Text, "0123456789 -", LongestClasses))
		{
			return false;
		}
		while (!Text.empty())
		{
			const size_t End = std::min(Text.find(' '), Text.size());
			const std::string_view Word = Text.substr(0, End);
			if (!Word.empty() && !Website::IsAmong(SharedClasses, Word) && !IsNamedAfter(Word, App))
			{
				return false;
			}
			Text.remove_prefix(std::min(End + 1, Text.size()));
		}
		return true;
	}

	// Whether a text is one of the few words an attribute of this kind can say. Of any other kind every text is: of Any, and of a
	// Flag, which is looked at before it is read as a text.
	bool IsOneOfItsWords(std::string_view Text, EValue Kind)
	{
		using enum EValue;
		if (Kind == InputKind)
		{
			return Website::IsAmong(InputKinds, Text);
		}
		if (Kind == ButtonKind)
		{
			return Website::IsAmong(ButtonKinds, Text);
		}
		if (Kind == Filling)
		{
			return Website::IsAmong(Fillings, Text);
		}
		return Kind != ItemKind || Website::IsAmong(ItemKinds, Text);
	}

	// Whether an attribute of this kind can say that text, on a piece of this app.
	bool Fits(std::string_view Text, EValue Kind, std::string_view App)
	{
		using enum EValue;
		const bool bIsWord = Text.size() <= LongestWord;
		if (Kind == Classes)
		{
			return AreClasses(Text, App);
		}
		if (Kind == Id)
		{
			return Website::IsPlainId(Text) && IsNamedAfter(Text, App);
		}
		if (Kind == Address)
		{
			return Website::IsSafeLink(Text);
		}
		if (Kind == Nofollow)
		{
			return Text == "nofollow";
		}
		if (Kind == Role)
		{
			return IsMadeOf(Text, "", LongestWord);
		}
		if (Kind == Moment)
		{
			return bIsWord && Text.find_first_not_of("0123456789-:+. TZ") == std::string_view::npos;
		}
		if (Kind == Name)
		{
			return Website::IsPlainId(Text) && Text != RobotsName;
		}
		if (Kind == Figure)
		{
			return Text == "any" || (bIsWord && Text.find_first_of("0123456789") != std::string_view::npos && Text.find_first_not_of("0123456789.-") == std::string_view::npos);
		}
		if (Kind == ItemWord)
		{
			return bIsWord && std::ranges::all_of(Text, Strata::Ascii::IsLetterOrDigit);
		}
		return IsOneOfItsWords(Text, Kind);
	}

	// A text or a whole number as text; none for anything else.
	std::optional<std::string> TextFrom(const FDocument& Value)
	{
		if (Value.is_string())
		{
			return Value.get<std::string>();
		}
		return Value.is_number_integer() ? std::optional(Value.dump()) : std::nullopt;
	}

	// ---- writing ----

	class FTreeWriter
	{
	public:
		FTreeWriter(const Website::FTreeOf& TreeOf, const Website::FDrawing& Drawing, std::vector<std::string>& Lost)
			: Of(TreeOf), On(Drawing), LeftOut(Lost)
		{
		}
		FTreeWriter(const FTreeWriter&) = delete; // it writes for one page
		FTreeWriter(FTreeWriter&&) = delete;
		FTreeWriter& operator=(const FTreeWriter&) = delete;
		FTreeWriter& operator=(FTreeWriter&&) = delete;
		~FTreeWriter() = default;

		// `Allowed`: what may stand here; `Banned`: what may not, since it is around it already.
		void Write(const FDocument& Node, unsigned Allowed, unsigned Banned, int Level)
		{
			RequireShort();
			if (Nodes >= Website::MostNodes || Level > Website::DeepestTree)
			{
				throw Strata::FError(std::format("a tree has {} nodes at the most, and {} within each other", Website::MostNodes, Website::DeepestTree));
			}
			++Nodes;
			if (const std::optional<std::string> Text = TextFrom(Node))
			{
				if ((Allowed & Words) == 0)
				{
					LeaveOut("a text where none can stand", *Text);
					return;
				}
				Out += Escaped(*Text);
				return;
			}
			if (!Node.is_array() || Node.empty() || !Node.front().is_string())
			{
				LeaveOut("what is no node", Node.type_name());
				return;
			}
			const std::string_view Name = Website::TextIn(Node.front());
			const bool bSays = Node.size() > 1 && Node[1].is_object();
			const FDocument& Says = bSays ? Node[1] : Website::MemberOf(Node, {}); // a list has no members: null, which says nothing
			if ((Name == "picture" || Name == "swatch") && (Allowed & Inline) != 0)
			{
				if (Name == "picture")
				{
					WritePicture(Says);
					return;
				}
				WriteSwatch(Says);
				return;
			}
			const auto Tag = std::ranges::find(Tags, Name, &FTag::Name);
			if (Tag == Tags.end() || (Tag->Is & Allowed) == 0 || (Tag->Is & Banned) != 0)
			{
				LeaveOut(Tag == Tags.end() ? "the tag" : "where it cannot stand, the tag", Name);
				return;
			}
			WriteTag(*Tag, Node, bSays ? 2 : 1, Says, Allowed, Banned, Level);
		}

		void RequireShort() const
		{
			if (Out.size() > Website::LongestDrawn)
			{
				throw Strata::FError(std::format("a tree is written with {} bytes at the most", Website::LongestDrawn));
			}
		}

		std::string Out{};

	private:
		const Website::FTreeOf& Of;
		const Website::FDrawing& On;
		std::vector<std::string>& LeftOut;
		int Nodes = 0;
		bool bSends = false; // the form whose attributes were written last: to an app, ...
		bool bKeeps = false; // ... or into a kept list

		void LeaveOut(std::string_view What, std::string_view Name) const
		{
			constexpr size_t MostSaid = 10; // for one piece: the log says what is wrong, not how often
			if (LeftOut.size() < MostSaid)
			{
				LeftOut.push_back(std::format("{} \"{}\"", What, Name.substr(0, LongestWord)));
			}
		}

		void WriteTag(const FTag& Tag, const FDocument& Node, size_t First, const FDocument& Says, unsigned Allowed, unsigned Banned, int Level)
		{
			Out.append("<").append(Tag.Name);
			bSends = false;
			bKeeps = false;
			WriteAttributes(Tag.Name, Says);
			const bool bToSend = bSends;
			const bool bToKeep = bKeeps; // what is in it may have marks of its own
			Out += '>';
			// A link holds what its own place could.
			const unsigned Holds = Tag.Name == "a" ? Tag.Holds & Allowed : Tag.Holds;
			for (size_t Nth = First; Nth < Node.size(); ++Nth)
			{
				Write(Node[Nth], Holds, Banned | Tag.Bans, Level + 1);
			}
			Out += bToSend ? Website::RobotsBox() : std::string();
			Out += bToSend || bToKeep ? Website::ScriptNote(On) : std::string();
			Out += bToSend ? std::string(Website::ProblemLine) : std::string();
			Out += Tag.Holds == 0 ? std::string() : std::format("</{}>", Tag.Name);
		}

		void WriteAttributes(std::string_view Tag, const FDocument& Says)
		{
			for (const auto& [Name, Value] : Says.items())
			{
				if (!WriteOne(Tag, Name, Value))
				{
					LeaveOut(std::format("on \"{}\", with what it says, the attribute", Tag), Name);
				}
			}
		}

		// Writes one attribute, a mark for the script or what is read out; false where it is none.
		bool WriteOne(std::string_view Tag, std::string_view Name, const FDocument& Value)
		{
			if (Name.starts_with("data-"))
			{
				return WriteMark(Tag, Name, Value);
			}
			return Name.starts_with("aria-") ? WriteSpoken(Name, Value) : WriteAttribute(Tag, Name, Value);
		}

		// ` name="value"`, an empty value as well: an option can have one.
		void Put(std::string_view Name, std::string_view Value)
		{
			Out += std::format(" {}=\"{}\"", Name, Escaped(Value));
		}

		bool WriteAttribute(std::string_view Tag, std::string_view Name, const FDocument& Value)
		{
			const auto Found = std::ranges::find_if(Attributes, [&](const FAttribute& One)
			{ return One.Name == Name && (One.On.empty() || Strata::HasPart(One.On, std::format(" {} ", Tag))); });
			if (Found == Attributes.end())
			{
				return false;
			}
			if (Found->Kind == EValue::Flag)
			{
				Out += Value == FDocument(true) ? std::format(" {}", Name) : std::string();
				return Value.is_boolean();
			}
			const std::optional<std::string> Text = TextFrom(Value);
			if (!Text || !Fits(*Text, Found->Kind, Website::AppOf(Of.Type)) || (Found->Kind == EValue::Id && Name == "id" && !Of.Ids->insert(*Text).second))
			{
				return false;
			}
			Put(Name, Found->Kind == EValue::Address ? Website::LinkInLanguage(*Text, Of.Language) : *Text);
			return true;
		}

		// What is said to who has the page read out: "aria-label", "aria-current".
		bool WriteSpoken(std::string_view Name, const FDocument& Value)
		{
			const std::optional<std::string> Text = Value.is_boolean() ? std::optional(Value.dump()) : TextFrom(Value);
			if (!Text || !IsMadeOf(Name, "-", LongestWord))
			{
				return false;
			}
			Put(Name, *Text);
			return true;
		}

		// A mark for the website's script (ScriptParts.h). A piece speaks of the list and to the methods of its own app alone.
		bool WriteMark(std::string_view Tag, std::string_view Name, const FDocument& Value)
		{
			const std::string_view App = Website::AppOf(Of.Type);
			const std::string_view Said = Website::TextIn(Value);
			const bool bForm = Tag == "form";
			const bool bOwn = Said == App;
			if (Name == "data-anew" && Value == FDocument(true))
			{
				Out += " data-anew";
				On.bAsks = true;
				return true;
			}
			if (Name == "data-kept" && bOwn && Of.bFromKept)
			{
				Put(Name, Said);
				Put("data-type", Of.Type);
				Put("data-language", Of.Language);
				On.bAsks = true;
				return true;
			}
			if (Name == "data-to" && bForm && Website::IsBroughtType(Said) && Website::AppOf(Said) == App)
			{
				Put(Name, Said);
				Put("data-failed", On.Own->TextOf(Website::EOwnWord::NotSent));
				Out += R"( method="post")"; // without the script it goes nowhere, and what was typed must not get into an address
				On.bAsks = true;
				bSends = true;
				return true;
			}
			if (bOwn && (Name == "data-counts" || (bForm && (Name == "data-adds" || Name == "data-sets" || Name == "data-with"))))
			{
				Put(Name, Said);
				bKeeps = bKeeps || Name == "data-adds" || Name == "data-sets";
				return true;
			}
			return false;
		}

		// A picture of the website by its name, or one the app gives out itself (`_picture_file`) by its address.
		void WritePicture(const FDocument& Says)
		{
			constexpr std::string_view Prefix = "/site/assets/picture/";
			const std::string_view Name = Website::TextAt(Says, "of");
			const bool bOwn = Name.starts_with(Prefix) && Website::IsPictureKey(Name.substr(Prefix.size()));
			const std::string Address = bOwn ? std::string(Name) : Website::PictureAddress(Name, On.Theme);
			if (Address.empty())
			{
				LeaveOut("the picture", Name);
				return;
			}
			Out += "<img";
			for (const std::string_view Key : {"class", "itemprop"})
			{
				if (Says.contains(Key) && !WriteAttribute("img", Key, Website::MemberOf(Says, Key)))
				{
					LeaveOut("on a picture the attribute", Key);
				}
			}
			Put("src", Address);
			Put("alt", Website::TextAt(Says, "alt"));
			Out += R"( loading="lazy">)";
		}

		// One colour, or two that share the square.
		void WriteSwatch(const FDocument& Says)
		{
			const FDocument& Colours = Website::MemberOf(Says, "colours");
			const bool bFits = Colours.is_array() && !Colours.empty() && Colours.size() <= 2 && std::ranges::all_of(Colours, [](const FDocument& One) noexcept
			{ return Website::IsColour(Website::TextIn(One)); });
			if (!bFits)
			{
				LeaveOut("a swatch of what is no colour,", Colours.is_array() && !Colours.empty() ? Website::TextIn(Colours.front()) : std::string_view());
				return;
			}
			const std::string_view Said = Website::TextAt(Says, "label");
			Out += R"(<svg class="swatch" viewBox="0 0 24 24")";
			Out += Said.empty() ? std::string(R"( aria-hidden="true")") : std::format(R"( role="img" aria-label="{}")", Escaped(Said));
			Out += std::format(R"(><path d="M0 0h24v24H0z" fill="{}"/>)", Website::TextIn(Colours.front()));
			Out += Colours.size() == 2 ? std::format(R"(<path d="M24 0v24H0z" fill="{}"/>)", Website::TextIn(Colours.back())) : std::string();
			Out += "</svg>";
		}
	};
} // namespace

std::string Website::WriteTree(const FDocument& Tree, const FTreeOf& Of, const FDrawing& On, std::vector<std::string>& LeftOut)
{
	FTreeWriter Writer(Of, On, LeftOut);
	Writer.Write(Tree, Flow, 0, 1);
	Writer.RequireShort(); // the last text of it was not looked at yet
	return std::move(Writer.Out);
}

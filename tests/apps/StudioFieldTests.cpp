// The fields people make in Studio (apps/studio, FieldKinds.h and FieldCheck.h): the kinds, the names, which models take a field,
// and what the definition an editor sends may say. The engine's answers are pretended (StudioFieldWorld.h).
#include "StudioFieldWorld.h"
#include "Harness.h"
#include "Strata/Base.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace StudioFields;

namespace
{
	// What somebody is told who defines this field, "taken" where it is taken.
	std::string Told(const FDocument& Definition, const std::string& Model = "shop.order")
	{
		const FPretendModels Models;
		try
		{
			const Studio::FDeclarations Declared = Models.Declared();
			Studio::FFieldCheck(Definition, Declared).Check(Model);
			return "taken";
		}
		catch (const Strata::FError& Refusal)
		{
			return Refusal.what();
		}
	}
	FDocument With(const std::string& Kind, const char* Member, const FDocument& Value)
	{
		FDocument Out = FieldOf(Kind);
		Out[Member] = Value;
		return Out;
	}
	FDocument StartingWith(const std::string& Kind, const FDocument& Value, const char* Word = "value")
	{
		FDocument Start = FDocument::object();
		Start[Word] = Value;
		return With(Kind, "start_with", Start);
	}
	FDocument Roles(size_t Count)
	{
		FDocument Out = FDocument::array();
		for (size_t Nth = 0; Nth < Count; ++Nth)
		{
			Out.push_back("shop.many" + std::to_string(Nth));
		}
		return Out;
	}
	FDocument Choices(size_t Count)
	{
		FDocument Out = FDocument::array();
		for (size_t Nth = 0; Nth < Count; ++Nth)
		{
			Out.push_back({{"key", "k" + std::to_string(Nth)}, {"label", "Choice"}});
		}
		return Out;
	}
	std::string Repeated(std::string_view Text, size_t Times)
	{
		std::string Out;
		for (size_t Nth = 0; Nth < Times; ++Nth)
		{
			Out += Text;
		}
		return Out;
	}

	constexpr const char* Unreadable = "This field cannot be read.";
	constexpr const char* NoStart = "The starting value does not fit this kind of field.";

	void NameTests()
	{
		Run("studio fields: a name begins with x_, has 3 to 40 small letters, digits and _, and nothing else", []
		{
			for (const std::string Good : {"x_a", "x_1", "x__", "x_studio_deposit", "x_abcdefghijklmnopqrstuvwxyz0123456789_a"})
			{
				CHECK(Studio::IsFieldName(Good));
			}
			CHECK(Studio::IsFieldName("x_" + std::string(38, 'a')));
			for (const std::string Bad : {"", "x", "x_", "id", "deposit", "X_a", "x_A", "x_a b", "x_a'", "x_a\"", "x_a.b", "x_a-b", "x_a/", "x_a:", "x_a`", "x_a{", "x_\xC3\xA4", " x_a", "xx_a"})
			{
				CHECK(!Studio::IsFieldName(Bad));
			}
			CHECK(!Studio::IsFieldName("x_" + std::string(39, 'a')));
		});
		Run("studio fields: a name is made of a label, and the next free one where it is taken", []
		{
			std::set<std::string> Taken;
			const auto Named = [&](const std::string& Label)
			{
				return Studio::NameFor(Label, [&](const std::string& Name)
				{ return Taken.contains(Name); });
			};
			CHECK_EQ(Named("Deposit"), "x_deposit");
			CHECK_EQ(Named("  Rest to pay (EUR)! "), "x_rest_to_pay_eur");
			CHECK_EQ(Named("AZ az 09 _"), "x_az_az_09");
			CHECK_EQ(Named("Gr\xC3\xB6\xC3\x9F"
			               "e"),
			         "x_gr_e");
			CHECK_EQ(Named("\xE5\x90\x8D\xE5\x89\x8D"), "x_field_1");
			CHECK_EQ(Named(""), "x_field_1");
			CHECK_EQ(Named(std::string(80, 'a')), "x_" + std::string(38, 'a'));
			CHECK_EQ(Named(std::string(37, 'a') + " b"), "x_" + std::string(37, 'a'));
			Taken = {"x_deposit", "x_field_1", "x_" + std::string(38, 'a')};
			CHECK_EQ(Named("Deposit"), "x_deposit_2");
			CHECK_EQ(Named("?"), "x_field_2");
			CHECK_EQ(Named(std::string(80, 'a')), "x_" + std::string(36, 'a') + "_2");
			for (int Number = 2; Number < 10; ++Number)
			{
				Taken.insert("x_deposit_" + std::to_string(Number));
			}
			CHECK_EQ(Named("Deposit"), "x_deposit_10");
		});
		Run("studio fields: only a model with records that people keep takes a field", []
		{
			CHECK(Fresh({}));
			for (const std::string Good : {"shop.order", "shop.customer", "res.company"})
			{
				CHECK_EQ(Told(FieldOf("text"), Good), "taken");
			}
			for (const std::string Bad : {"", "shop.nothing", "shop.abstract", "shop.window", "shop.log", "shop.team", "res.users", "res.groups", "ir.ui.menu", "studio.screen"})
			{
				CHECK_EQ(Told(FieldOf("text"), Bad), "No field can be added here.");
			}
		});
		Run("studio fields: a model of which the engine did not say everything takes no field", []
		{
			CHECK(Fresh({}));
			Studio::FDeclaredModel Said;
			Studio::FDeclarations Declared;
			Declared.Model = [&](const std::string&) noexcept
			{
				return std::optional(Said);
			};
			for (bool Studio::FDeclaredModel::* Left : {&Studio::FDeclaredModel::bAbstract, &Studio::FDeclaredModel::bPassing, &Studio::FDeclaredModel::bByCode, &Studio::FDeclaredModel::bGivesRights})
			{
				Said = ModelOf();
				CHECK(Studio::TakesFields("shop.order", Declared) && Studio::CanBeLinkedTo("shop.order", Declared));
				Said.*Left = Studio::FDeclaredModel().*Left;
				CHECK(!Studio::TakesFields("shop.order", Declared));
			}
			Said = {};
			CHECK(!Studio::CanBeLinkedTo("shop.order", Declared));
		});
	}

	void DefinitionTests()
	{
		Run("studio fields: a field of every kind is taken, with what it says and what it leaves out", []
		{
			CHECK(Fresh({}));
			const FPretendModels Models;
			const Studio::FDeclarations Declared = Models.Declared();
			for (const Studio::FFieldKind& Kind : Studio::FieldKinds)
			{
				const Studio::FFieldDefinition Made = Studio::FFieldCheck(FieldOf(std::string(Kind.Word)), Declared).Check("shop.order");
				CHECK(Made.Kind.Kind == Kind.Kind);
				CHECK_EQ(Made.Model + "/" + Made.Name + "/" + Made.Label + "/" + Made.Help, "shop.order/x_made/Made/");
				CHECK(!Made.bMustFill && !Made.bReadOnly && !Made.Formula && Made.StartsWith.is_null() && Made.MovingStart.empty());
				CHECK_EQ(Made.Digits, 2);
			}
			FDocument Sent = FieldOf("choice");
			Sent["help"] = "What it is";
			Sent["roles"] = {"shop.chief", "shop.boss"};
			Sent["must_fill"] = true;
			Sent["read_only"] = true;
			Sent["start_with"] = {{"value", "sale"}};
			const Studio::FFieldDefinition Made = Studio::FFieldCheck(Sent, Declared).Check("shop.order");
			CHECK_EQ(Made.Help, "What it is");
			CHECK_EQ(Made.Roles, (FStrings{"shop.chief", "shop.boss"}));
			CHECK(Made.bMustFill && Made.bReadOnly);
			CHECK_EQ(Made.StartsWith.dump(), "\"sale\"");
			CHECK_EQ(Made.Choices.size(), size_t{3});
			CHECK_EQ(Made.Choices[1].Key + "/" + Made.Choices[1].Label, "sale/Sold");
			CHECK_EQ(Studio::FFieldCheck(FieldOf("money"), Declared).Check("shop.order").CurrencyField, "currency_id");
			CHECK_EQ(Studio::FFieldCheck(FieldOf("link"), Declared).Check("shop.order").LinkedModel, "shop.customer");
			CHECK_EQ(Studio::FFieldCheck(With("decimal", "digits", 6), Declared).Check("shop.order").Digits, 6);
		});
		Run("studio fields: words, choices, roles and decimals are held to their limits", []
		{
			CHECK(Fresh({}));
			const std::string Umlaut = "\xC3\xA4";
			const std::string NoLabel = "Give the field a name of at most 80 characters, on one line.";
			const std::string NoHelp = "The help text is one line of at most 500 characters.";
			const std::string NoChoices = "Give 1 to 100 choices.";
			const std::string NoChoiceLabel = "Give each choice a name of at most 80 characters, on one line.";
			const std::string NoDigits = "A decimal number has 0 to 6 decimals.";
			const std::string LongRole = "There is no role '" + std::string(80, 'r') + "'.";
			const auto Choice = [](const std::string& Key, const std::string& Label)
			{
				const FDocument One{{"key", Key}, {"label", Label}};
				return With("choice", "choices", FDocument::array({One}));
			};
			const auto Says = [](const FDocument& Definition, const std::string& Answer)
			{ CHECK_EQ(Told(Definition), Answer); };
			Says(With("text", "label", Repeated(Umlaut, 80)), "taken");
			Says(With("text", "label", Repeated(Umlaut, 81)), NoLabel);
			Says(With("text", "label", ""), NoLabel);
			Says(With("text", "label", "   "), NoLabel);
			Says(With("text", "label", "a\nb"), NoLabel);
			Says(With("text", "label", "a\x7F"), NoLabel);
			Says(With("text", "label", std::string("a\0b", 3)), NoLabel);
			Says(With("text", "label", "a\xC2\x9F"), NoLabel);     // U+009F
			Says(With("text", "label", "a\xE2\x80\xA7"), "taken"); // U+2027: a point
			Says(With("text", "label", "a\xE2\x80\xA8"), NoLabel); // U+2028: the end of a line
			Says(With("text", "label", "a\xE2\x80\xAE"), NoLabel); // U+202E: from here on backwards
			Says(With("text", "label", "a\xE2\x81\xA5"), "taken"); // U+2065: none yet
			Says(With("text", "label", "a\xE2\x81\xA6"), NoLabel); // U+2066 and U+2069: a piece in another direction
			Says(With("text", "label", "a\xE2\x81\xA9"), NoLabel);
			Says(With("text", "label", "a\xE2\x81\xAA"), "taken"); // U+206A
			Says(With("text", "label", "a\xC2\xA0"
			                           "b"),
			     "taken");                                                                // U+00A0: a space
			Says(With("text", "label", "\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xAE"), "taken"); // Persian, with a letter that has no width
			Says(With("text", "label", "\xE2\x80\x8B"), NoLabel);                         // U+200B alone, and with other spaces
			Says(With("text", "label", " \xC2\xA0\xE3\x80\x80\xEF\xBB\xBF"), NoLabel);
			Says(With("text", "label", "\xE2\x80\x90"), "taken"); // U+2010: a hyphen
			Says(With("text", "help", "a\xE2\x80\xA8"
			                          "b"),
			     NoHelp);
			Says(With("text", "help", Repeated(Umlaut, 500)), "taken");
			Says(With("text", "help", Repeated(Umlaut, 501)), NoHelp);
			Says(With("text", "help", "a\tb"), NoHelp);
			Says(With("choice", "choices", Choices(100)), "taken");
			Says(With("choice", "choices", Choices(101)), NoChoices);
			Says(With("choice", "choices", FDocument::array()), NoChoices);
			Says(Choice(std::string(80, 'k'), "Cargo"), "taken");
			Says(Choice(std::string(81, 'k'), "Cargo"), Unreadable);
			Says(Choice("", "Cargo"), Unreadable);
			Says(Choice("a=b", "Cargo"), Unreadable);
			Says(Choice("a\nb", "Cargo"), Unreadable);
			Says(Choice("cargo", Repeated(Umlaut, 80)), "taken");
			Says(Choice("cargo", Repeated(Umlaut, 81)), NoChoiceLabel);
			Says(Choice("cargo", "Car\ngo"), NoChoiceLabel);
			Says(Choice("cargo", "Cargo = all"), "taken");
			Says(With("text", "roles", {"shop.chief"}), "taken");
			Says(With("text", "roles", {"shop.nobody"}), "There is no role 'shop.nobody'.");
			Says(With("text", "roles", {"shop.chief'"}), "There is no role 'shop.chief''.");
			Says(With("text", "roles", {std::string(1000, 'r')}), LongRole);
			Says(With("text", "roles", Roles(20)), "taken");
			Says(With("text", "roles", Roles(21)), "Choose at most 20 roles.");
			Says(With("text", "roles", {"shop.chief", "shop.boss", "shop.chief"}), Unreadable);
			Says(With("decimal", "digits", 0), "taken");
			Says(With("decimal", "digits", 6), "taken");
			Says(With("decimal", "digits", 7), NoDigits);
			Says(With("decimal", "digits", -1), NoDigits);
		});
		Run("studio fields: a label of which nothing is seen is refused, and one beside a letter that is seen is not", []
		{
			CHECK(Fresh({}));
			for (const std::string Unseen : {" ", "\xC2\xA0", "\xC2\xAD", "\xE2\x80\x80", "\xE2\x80\x8B", "\xE2\x80\x8F", "\xE2\x80\xAF", "\xE2\x81\x9F", "\xE2\x81\xA4", "\xE3\x80\x80", "\xE3\x85\xA4", "\xEF\xBB\xBF"})
			{
				CHECK(!Studio::IsLabel(Unseen));
				CHECK(!Studio::IsLabel(Unseen + Unseen));
				CHECK(Studio::IsLabel(Unseen + "a"));
				CHECK(Studio::IsLabel("a" + Unseen));
				CHECK(Studio::IsOneLine(Unseen, 1));
			}
			// The letters beside those.
			for (const std::string Seen : {"!", "\xC2\xA1", "\xC2\xAC", "\xC2\xAE", "\xE1\xBF\xBE", "\xE2\x80\x90", "\xE2\x80\xB0", "\xE2\x81\x9E", "\xE2\x81\xA5", "\xE3\x80\x81", "\xE3\x85\xA3", "\xE3\x85\xA5", "\xEF\xBB\xBC", "\xEF\xBC\x81"})
			{
				CHECK(Studio::IsLabel(Seen));
			}
			for (const std::string Control : {"\x01", "\x1F", "\x7F", "\xC2\x80", "\xC2\x9F", "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xAA", "\xE2\x80\xAE", "\xE2\x81\xA6", "\xE2\x81\xA9"})
			{
				CHECK(!Studio::IsOneLine("a" + Control + "b", 80));
			}
		});
		Run("studio fields: what a definition cannot say is refused, not passed over", []
		{
			CHECK(Fresh({}));
			FDocument TwoAlike = FieldOf("choice");
			TwoAlike["choices"].push_back({{"key", "sale"}, {"label", "Again"}});
			FDocument MoreInChoice = FieldOf("choice");
			MoreInChoice["choices"][0]["color"] = "red";
			for (const FDocument& Wrong : {With("text", "name", "deposit"), With("text", "name", "x_"), With("text", "kind", "picture"), With("text", "kind", ""), With("text", "owner", "me"), With("text", "must_fill", "yes"), With("text", "read_only", 1), With("text", "roles", {5}), TwoAlike, MoreInChoice})
			{
				CHECK_EQ(Told(Wrong), Unreadable);
			}
			for (const FDocument& Wrong : {FDocument(), FDocument(5), FDocument::array(), With("text", "label", 5), With("choice", "choices", "a"), With("decimal", "digits", "2"), With("decimal", "digits", 2.5)})
			{
				CHECK_EQ(Told(Wrong), "This arrangement cannot be read.");
			}
		});
		Run("studio fields: what only some kinds have a use for is refused on every other", []
		{
			CHECK(Fresh({}));
			const std::vector<std::tuple<const char*, FDocument, std::string>> Extras = {
				{"choices", Choices(1), " choice "},
				{"linked_model", "shop.customer", " link several "},
				{"currency_field", "currency_id", " money "},
				{"digits", 3, " decimal "},
			};
			for (const auto& [Member, Value, Kinds] : Extras)
			{
				for (const Studio::FFieldKind& Kind : Studio::FieldKinds)
				{
					const std::string Word(Kind.Word);
					CHECK_EQ(Word + ": " + Told(With(Word, Member, Value)), Word + ": " + (Has(Kinds, " " + Word + " ") ? "taken" : Unreadable));
				}
			}
		});
		Run("studio fields: a link leads to records that are there, and an amount has a currency of its record", []
		{
			CHECK(Fresh({}));
			for (const std::string Kind : {"link", "several"})
			{
				CHECK_EQ(Told(With(Kind, "linked_model", "res.users")), "taken");
				for (const std::string Model : {"", "shop.nothing", "shop.abstract", "shop.window"})
				{
					CHECK_EQ(Told(With(Kind, "linked_model", Model)), "Choose which kind of record this field links to.");
				}
			}
			CHECK_EQ(Told(With("money", "currency_field", "home_currency_id")), "taken");
			for (const std::string Field : {"", "nothing", "customer_id", "number", "shown_currency_id", "secret_currency_id"})
			{
				CHECK_EQ(Told(With("money", "currency_field", Field)), "An amount of money needs a currency, and there is none here to choose. Use a decimal number.");
			}
		});
	}

	void StartTests()
	{
		Run("studio fields: a starting value is one the field can hold", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<std::string, std::vector<FDocument>>> Fitting = {
				{"text", {"a", std::string(250, 'a')}},
				{"whole", {0, -5, 999999999999999999}},
				{"decimal", {0, 0.5, -2.25}},
				{"yes_no", {true, false}},
				{"date", {"2026-12-31", "0001-01-01", "9999-12-31"}},
				{"moment", {"2026-12-31 23:59:59", "2026-12-31"}},
				{"choice", {"draft", "big"}},
			};
			const std::vector<std::pair<std::string, std::vector<FDocument>>> Wrong = {
				{"text", {"", std::string(251, 'a'), "a\nb", 5, true, nullptr}},
				{"long_text", {"a"}},
				{"whole", {0.5, "5", true, 1000000000000000000, std::numeric_limits<uint64_t>::max()}},
				{"decimal", {"0.5", true, 1e18}},
				{"money", {5}},
				{"yes_no", {1, "yes", nullptr}},
				{"date", {"", "2026-02-30", "0000-12-31", "31.12.2026", 5}},
				{"moment", {"", "2026-12-31 24:00", "0000-12-31 10:00", 5}},
				{"choice", {"", "gone", 5}},
				{"link", {5}},
				{"several", {5, FDocument::array({5})}},
			};
			for (const auto& [Lists, Said] : {std::pair{&Fitting, "taken"}, std::pair{&Wrong, NoStart}})
			{
				for (const auto& [Kind, Values] : *Lists)
				{
					for (const FDocument& Value : Values)
					{
						CHECK_EQ(Kind + " " + Value.dump() + ": " + Told(StartingWith(Kind, Value)), Kind + " " + Value.dump() + ": " + Said);
					}
				}
			}
			FDocument Both = StartingWith("date", "2026-12-31");
			Both["start_with"]["what"] = "today";
			CHECK_EQ(Told(Both), Unreadable);
			CHECK_EQ(Told(With("date", "start_with", FDocument::object())), Unreadable);
		});
		Run("studio fields: today, now, whoever makes it and their company begin only the fields they fit", []
		{
			CHECK(Fresh({}));
			const std::vector<std::pair<std::string, std::string>> Fields = {{"date", ""}, {"moment", ""}, {"text", ""}, {"link", "res.users"}, {"link", "res.company"}, {"link", "shop.customer"}, {"several", "res.users"}};
			const std::vector<std::pair<std::string, size_t>> Fitting = {{"today", 0U}, {"now", 1U}, {"user", 3U}, {"company", 4U}, {"tomorrow", Fields.size()}, {"", Fields.size()}};
			for (const auto& [Word, Fits] : Fitting)
			{
				for (size_t Nth = 0; Nth < Fields.size(); ++Nth)
				{
					FDocument Definition = StartingWith(Fields[Nth].first, Word, "what");
					if (!Fields[Nth].second.empty())
					{
						Definition["linked_model"] = Fields[Nth].second;
					}
					CHECK_EQ(Told(Definition), Nth == Fits ? "taken" : NoStart);
				}
			}
		});
		Run("studio fields: a worked-out field has no starting value and is never to be filled in", []
		{
			CHECK(Fresh({}));
			const FDocument Good = WorkedOutBy("whole", {{"field", "pieces"}});
			CHECK_EQ(Told(Good), "taken");
			FDocument Filled = Good;
			FDocument Started = Good;
			FDocument ReadOnly = Good;
			FDocument NoTree = Good;
			Filled["must_fill"] = true;
			Started["start_with"] = {{"value", 5}};
			ReadOnly["read_only"] = true;
			NoTree["formula"] = nullptr;
			CHECK_EQ(Told(Filled), Unreadable);
			CHECK_EQ(Told(Started), Unreadable);
			CHECK_EQ(Told(ReadOnly), "taken");
			CHECK_EQ(Told(NoTree), "This formula cannot be read.");
		});
	}

	void AppsStudioFieldTestsEach()
	{
		NameTests();
		DefinitionTests();
		StartTests();
	}
} // namespace

extern const FArea AppsStudioFieldTests;
constinit const FArea AppsStudioFieldTests("studio fields", {}, AppsStudioFieldTestsEach);

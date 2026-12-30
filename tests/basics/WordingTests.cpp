// Values written out on the server as a person reads them: numbers, money, days and choices in several languages, through
// links, and with the rights of whoever asks (apps/base/models/ir_wording.cpp).
#include "basics/Texts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include <base/models/ir_wording.h>

using namespace Strata;

struct FWorded : TModel<FWorded>
{
	STRATA_MODEL_CLASS(FWorded)
	static constexpr auto _name = "tword.thing";
	static constexpr auto _description = "Thing";

	FChar Name = Char("name");
	FInteger Count = Integer("count");
	FFloat Weight = Float("weight");
	FFloat Length = Float("length").Digits(2);
	FFloat Share = Float("share").Digits(4);
	FFloat Whole = Float("whole").Digits(0);
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMonetary Price = Monetary("price");
	FDate Day = Date("day");
	FDatetime Moment = Datetime("moment");
	FBoolean Ready = Boolean("ready");
	FSelection Size = Selection("size", {{"s", "Small"}, {"l", "Large"}});
	FChar Inside = Char("inside").Groups("base.group_system");
	FMany2one ParentId = Many2one("parent_id", "tword.thing");
	FMany2many FriendIds = Many2many("friend_ids", "tword.thing");
	FJson Data = Json("data");
	FOne2many ChildIds = One2many("child_ids", "tword.thing", "parent_id");
	FBinary File = Binary("file");
	FChar SaidToThem = Char("said_to_them").Compute("_compute_said_to_them").Depends({"inside"});

	// What is written out of "inside" for the user these records are read for: asked inside the system's own work
	// when they are read as the system.
	STRATA_METHOD("_compute_said_to_them", ComputeSaidToThem)
	void ComputeSaidToThem_Implementation()
	{
		for (const FWorded& Thing : *this)
		{
			Thing.SaidToThem = std::string(Base::Worded(Thing.Sudo(false), "inside"));
		}
	}
};

namespace
{
	// No-break spaces, narrow or not, as plain ones: which of them a language uses changes with ICU's editions.
	std::string Plain(std::string_view Text)
	{
		std::string Out(Text);
		for (const char* Space : {"\xC2\xA0", "\xE2\x80\xAF"})
		{
			for (size_t At = 0; (At = Out.find(Space, At)) != std::string::npos;)
			{
				Out.replace(At, std::string_view(Space).size(), " ");
			}
		}
		return Out;
	}
} // namespace

STRATA_STATIC_APP(AppTword, "tword", "1.0", "base")
{
	App.Register<FWorded>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nthing,Things,model_tword_thing,base.group_user,1,0,0,0\n");
}

namespace
{
	void Tests()
	{
		Run("wording: a value reads as people write it in the language of the work", []
		{
			const FLoginWorld World(false, {"sale", "tword"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Euro = [&Env]
				{
					const FContextScope All = Env.WithContext({{"active_test", false}});
					return Base::Search(Env["res.currency"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "EUR"}});
				}();
				const FRecordset Parent = Base::Create(Env["tword.thing"], Env.Vals({{"name", "Top"}}));
				const FRecordset Thing = Base::Create(Env["tword.thing"], Env.Vals({{"name", "One"}, {"count", 12345}, {"weight", 0.125}, {"length", 1234.565}, {"currency_id", FValue::Ref(Euro.Id())}, {"price", 1234.5}, {"day", FDateValue::Of(2026, 12, 13)}, {"moment", FDatetimeValue::Of(2026, 12, 13, 23, 5)}, {"ready", true}, {"size", "l"}, {"parent_id", FValue::Ref(Parent.Id())}, {"friend_ids", FValue::Ids({Parent.Id()})}, {"data", "{}"}}));
				const auto In = [&](const char* Lang, const char* Path, const char* Zone = "")
				{
					const FContextScope Scope = Env.WithContext({{"lang", Lang}, {"tz", Zone}});
					return Plain(Base::Worded(Env["tword.thing"].Browse({Thing.Id()}), Path));
				};
				CHECK_EQ(In("", "name"), "One");
				CHECK_EQ(In("", "count"), "12,345");
				CHECK_EQ(In("fr", "count"), "12 345");
				CHECK_EQ(In("de_DE", "count"), "12.345");
				// What is no language counts as none, and never reaches the system's library: it opened nothing for the first
				// of these, and the server ended (475).
				for (const char* Odd : {"en@numbers=zzzz", "de@calendar=zzzz;numbers=zzzz", "de-DE", "DE", "d", "de_", "de_DE_x", "de_DE_POSIX_x", "de_DEUTSCH", "../de", "de\nDE", "german"})
				{
					CHECK_EQ(std::string(Odd) + " " + In(Odd, "count"), std::string(Odd) + " 12,345");
					CHECK_EQ(std::string(Odd) + " " + In(Odd, "moment"), std::string(Odd) + " Dec 13, 2026, 11:05 PM UTC");
					CHECK_EQ(std::string(Odd) + " " + In(Odd, "price"), std::string(Odd) + " €1,234.50");
				}
				CHECK_EQ(In(std::string(1000000, '_').c_str(), "count"), "12,345");
				CHECK_EQ(In("de_Latn_DE", "count"), "12.345");
				CHECK_EQ(In("fil", "count"), "12,345");
				CHECK_EQ(In("", "weight"), "0.125");
				CHECK_EQ(In("de_DE", "weight"), "0,125");
				CHECK_EQ(In("", "length"), "1,234.57");
				CHECK_EQ(In("", "price"), "\xE2\x82\xAC"
				                          "1,234.50");
				CHECK_EQ(In("fr_FR", "price"), "1 234,50 \xE2\x82\xAC");
				CHECK_EQ(In("", "day"), "Dec 13, 2026");
				CHECK_EQ(In("de", "day"), "13.12.2026");
				CHECK_EQ(In("", "moment"), "Dec 13, 2026, 11:05 PM UTC");
				CHECK_EQ(In("", "moment", "America/Chicago"), "Dec 13, 2026, 5:05 PM");
				CHECK_EQ(In("", "ready"), "Yes");
				CHECK_EQ(In("", "size"), "Large");
				CHECK_EQ(In("", "parent_id"), "Top");
				CHECK_EQ(In("", "parent_id.name"), "Top");
				CHECK_EQ(In("", "parent_id.parent_id.name"), "");
				CHECK_EQ(In("", "parent_id.size"), "");
				CHECK_EQ(In("", "friend_ids"), "Top");
				CHECK_EQ(In("", "data"), "");
				CHECK_EQ(Base::Worded(Env["tword.thing"].Browse({Parent.Id()}), "child_ids"), "One");
				const FRecordset Exact = Base::Create(Env["tword.thing"], Env.Vals({{"weight", 1.2345678}, {"length", 0.125}}));
				CHECK_EQ(Base::Worded(Exact, "weight"), "1.2345678"); // every digit the number has, where the field says none
				CHECK_EQ(Base::Worded(Exact, "length"), "0.13");      // a half goes up
				for (const auto& [Number, Words] : std::map<double, const char*>{{5.0, "5.00"}, {0.125, "0.125"}, {1234.00004, "1,234.00"}})
				{ // of more than two digits those that say something, as on the screens
					CHECK_EQ(Base::Worded(Base::Create(Env["tword.thing"], Env.Vals({{"share", Number}})), "share"), Words);
				}
				CHECK_EQ(Base::Worded(Base::Create(Env["tword.thing"], Env.Vals({{"whole", 1.5}})), "whole"), "2"); // a field of no decimals still rounds
				CHECK_EQ(Base::Worded(Base::Create(Env["tword.thing"], Env.Vals({{"weight", 0.1234567}})), "weight"), "0.1234567");
				CHECK_EQ(Base::Worded(Base::Create(Env["tword.thing"], Env.Vals({{"weight", 0.0000025}})), "weight"), "0.0000025"); // every digit, however small
				const FRecordset Big = Base::Create(Env["tword.thing"], Env.Vals({{"count", int64_t{9007199254740993}}}));
				CHECK_EQ(Base::Worded(Big, "count"), "9,007,199,254,740,993"); // 2^53 + 1, not through a double
				CHECK_EQ(Plain(Base::WordedMoney(Euro, -2)), "-\xE2\x82\xAC"
				                                             "2.00");
			});
		});

		Run("wording: nothing is written out that whoever asks may not see", []
		{
			const FLoginWorld World(false, {"sale", "tword"});
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::Create(Env["tword.thing"], Env.Vals({{"name", "One"}, {"inside", "secret"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Env.Commit();
			});
			const auto As = [&](st_id User, const char* Path)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(User);
				try
				{
					return std::string(Base::Worded(FEnv(Handle.get())["tword.thing"].Browse({Id}), Path));
				}
				catch (const FError& Problem)
				{
					return "refused: " + std::string(Problem.what());
				}
			};
			CHECK_EQ(As(World.Eva, "name"), "One");
			CHECK_EQ(As(World.Eva, "inside"), "");
			CHECK_EQ(As(World.Nia, "name"), "");
			CHECK_EQ(As(World.Eva, "parent_id.name"), ""); // nothing there
			{                                              // what an app reads as the system it may write out
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Eva);
				CHECK_EQ(Base::Worded(FEnv(Handle.get()).Sudo()["tword.thing"].Browse({Id}), "inside"), "secret");
			}
			// For the user's own records, also inside the system's work: what was left of it does not count (414)
			const auto ToThem = [&](st_id User)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(User);
				return std::string(FEnv(Handle.get()).Sudo()["tword.thing"].Browse({Id}).Get("said_to_them").AsStr());
			};
			CHECK_EQ(ToThem(World.Eva), std::string());
			CHECK_EQ(ToThem(Administrator()), std::string("secret"));
			for (const char* Wrong : {"", "no_such", "name.x", "friend_ids.name", "parent_id.", "parent_id.no_such"})
			{
				CHECK(As(World.Eva, Wrong).starts_with("refused"));
			}
			AsSystem([](FEnv& Env)
			{
				for (const char* Right : {"name", "parent_id", "parent_id.name", "parent_id.parent_id.price", "friend_ids", "inside", "currency_id.decimal_places"})
				{
					CHECK(Base::LeadsToField(Env, "tword.thing", Right));
				}
				for (const char* Wrong : {"", "no_such", "name.x", "friend_ids.name", "parent_id.", "parent_id.no_such", "data", "parent_id.data", "no_such.name", "file", "currency_id.count"})
				{
					CHECK(!Base::LeadsToField(Env, "tword.thing", Wrong));
				}
			});
		});
	}

	void NoLanguageTests()
	{
		Run("wording: a language's name is two or three small letters and up to two parts more; no other becomes the thread's", []
		{
			for (const std::string_view Good : {"de", "ast", "en_US", "es_419", "sr_Latn", "zh_Hans_HK", "ast_Latn_a1Z9"})
			{
				CHECK(Core::IsLanguageName(Good));
				Core::SetLanguage(Good);
				CHECK_EQ(std::string_view(Core::GLang), Good);
			}
			for (const std::string_view Wrong : {"", "_", "d", "dede", "De", "dE", "d3", "de_", "de_U", "de_Latin", "de__US", "_de", "de_US_", "de_US_x", "de_US_utf_8", "de-DE", "de_U-", "de_U@", "de_U[", "de_U`", "de_U{", "de_U/", "de_U:", "ast_Latn_a1Z9x"})
			{
				CHECK(!Core::IsLanguageName(Wrong));
				Core::SetLanguage("de");
				Core::SetLanguage(Wrong);
				CHECK(Core::GLang.IsEmpty());
			}
		});

		Run("wording: a language there is none of, however long its name, is written as en_US and ends nothing", []
		{
			const FLoginWorld World(false, {"sale", "tword"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Thing = Base::Create(Env["tword.thing"], Env.Vals({{"count", 1234567}, {"weight", 1234.5}, {"length", 1234.5}, {"price", 12.5}, {"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}, {"day", FDateValue::Of(2026, 12, 23)}, {"moment", FDatetimeValue::Of(2026, 12, 23, 10)}}));
				const auto In = [&](const std::string& Lang)
				{
					const FContextScope Of = Env.WithContext({{"lang", Env.Hold(Lang)}});
					std::string Out;
					for (const char* Field : {"count", "weight", "length", "price", "day", "moment"})
					{
						Out += Plain(Base::Worded(Env["tword.thing"].Browse({Thing.Id()}), Field)) + "|";
					}
					return Out;
				};
				const std::string Usual = In("en_US");
				CHECK(Has(Usual, "1,234,567|") && Has(In("de_DE"), "1.234.567|"));
				for (const std::string& None : {std::string(200, 'x'), std::string(5000, 'x'), std::string("en_") + std::string(300, 'Y'), std::string("de@") + std::string(400, 'k') + "=1", std::string("\x01\x02")})
				{
					CHECK(Has(In(None), "2026|") || Has(In(None), "2026,"));
				}
				CHECK_EQ(In(std::string(200, 'x')), Usual);
			});
		});
	}

	void BasicsWordingTestsEach()
	{
		Tests();
		NoLanguageTests();
	}
} // namespace

extern const FArea BasicsWordingTests;
constinit const FArea BasicsWordingTests("wording", {&AppTword}, BasicsWordingTestsEach);

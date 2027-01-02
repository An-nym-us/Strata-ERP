// An app at several versions (FIXTURE_STEP). Each step has what the one before has, and:
//   1 (1.0)  a typed-in note, a service, a rule on names, a rule on another app's table
//   2 (1.1)  the word under another name, a field filled by a step, stored fields worked out from the name, a field with a default, another rule on names
//   3 (1.2)  the note is worked out from now on, the title from the size as well; a step that fails
//   4 (1.3)  the same with a step that keeps the old notes, and none that fails
//   5 (1.4)  a method that gives something else than it did
// From step 3 on a text is worded differently, and translated as such. Every step counts how
// often it was installed, and from step 4 on declares its steps as 1.3, 1.1, 1.2, each relying on the one before.
#include "CaughtKind.h"
#include "Strata/Base.h"
#include <Strata/BaseModels.h>

#include <cstdint>
#include <string>
#include <string_view>

using namespace Strata;

#if FIXTURE_STEP >= 5
using FAnswer = bool;
static constexpr FAnswer Answer = true;
#else
using FAnswer = int64_t;
static constexpr FAnswer Answer = FIXTURE_STEP;
#endif
static constexpr TMethod<FAnswer()> Step{"t_step"}; // which version answers
#if FIXTURE_STEP >= 5
static constexpr TMethod<int64_t()> Fresh{"t_fresh"}; // new in the version that is refused
#endif
static constexpr TMethod<int64_t()> Served{"t_served"};                            // which version's service answers
static constexpr TMethod<std::string_view(std::string_view)> Refuses{"t_refuses"}; // "<whose> <kind>": an error of that kind, thrown for the caller ("throws") or caught here and told (Refusal)
static constexpr TMethod<void()> ComputeGuess{"_compute_guess"};
#if FIXTURE_STEP >= 2
static constexpr TMethod<void()> ComputeLoud{"_compute_loud"}, ComputeTitle{"_compute_title"}, ComputeHeard{"_compute_heard"};
#endif
#if FIXTURE_STEP >= 3
static constexpr TMethod<void()> ComputeNote{"_compute_note"};
#endif

// The name this version's check refuses.
#if FIXTURE_STEP == 1
static constexpr const char* Refused = "first";
#else
static constexpr const char* Refused = "second";
#endif

namespace
{
	// Kept for the whole database: the version that made it.
	struct FGrownService
	{
		int64_t MadeBy = FIXTURE_STEP;
	};

	// What the app catches: an error of its own ("own"), one that came to it through the host ("passed"), or the host's, for a
	// record there is none of ("host").
	std::string Refusal(const FEnv& Env, std::string_view Whose, uint32_t Kind)
	{
		return Caught([&]
		{
			if (Whose == "own")
			{
				Detail::Throw(Kind, "refused in the app, in words too long for a text to hold in itself");
			}
			if (Whose == "passed")
			{
				static_cast<void>(Refuses(Env["grown.refusal"], "throws " + std::to_string(Kind)));
			}
			static_cast<void>(Env["grown.thing"].Browse({999999}).Get("name"));
		});
	}
} // namespace

STRATA_APP()
{
	App.Service<FGrownService>("grown.service");
	App.Model("grown.refusal").Field("name", Char()).Method(Refuses, [](TCall<std::string_view(std::string_view)>& Self, std::string_view Asked)
	{
		const std::string_view Whose = Asked.substr(0, Asked.find(' '));
		const auto Kind = NumberAs<uint32_t>(Asked.back() - '0');
		if (Whose == "throws")
		{
			Detail::Throw(Kind, "refused in the app, for whoever called it");
		}
		return Self.Env().Hold(Refusal(Self.Env(), Whose, Kind));
	});
#if FIXTURE_STEP < 3
	App.Texts("fr", "msgctxt \"Grown,Thing\"\nmsgid \"Grown thing\"\nmsgstr \"Chose grandie\"\n");
#else
	App.Texts("fr", "msgctxt \"Grown,Thing\"\nmsgid \"A thing that grew\"\nmsgstr \"Une chose qui a grandi\"\n");
#endif
#if FIXTURE_STEP == 1
	App.Model("grown.first").Field("first", Char()).Field("rest", Integer());
#else // its first field under another name, and one that was never called what it says
	App.Model("grown.first").Field("one", Char().Default("nothing").RenamedFrom({"first"})).Field("rest", Integer());
#endif
#if FIXTURE_STEP >= 5
	App.Extend("grown.first").Method(Fresh, [](TCall<int64_t()>&)
	{ return int64_t{1}; });
#endif
	App.Model("grown.thing")
		.Field("name", Char())
		.Check("named", FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = Refused}}, "That name is not allowed in this version")
		.Method(Step, [](TCall<FAnswer()>&)
	{ return Answer; })
		.Method(Served, [](TCall<int64_t()>& Self)
	{ return Self.Env().Service<FGrownService>("grown.service").MadeBy; });
	App.Model("grown.heir").Delegate("grown.thing", "thing_id").Field("thing_id", Many2one("grown.thing").Required().OnDelete(Cascade));
	// A remark on a contact is about one of its fields, and is hidden with it.
	App.Model("grown.remark").Attr("access_through", "partner_id").AboutField("about").Field("about", Char()).Field("partner_id", Many2one("res.partner").Required().OnDelete(Cascade));
	App.OnInstall([](FEnv Env)
	{
		const FRecordset Kept = Base::Search(Env["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "grown.installed"}});
		if (Kept.IsEmpty())
		{
			Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "grown.installed"}, {"value", "1"}}));
		}
		else
		{
			Base::Write(Kept, Env.Vals({{"value", std::string(Kept.Get("value").AsStr()) + "+1"}}));
		}
	});
#if FIXTURE_STEP >= 4
	App.Extend("grown.thing").Field("kept", Char());
	App.Migrate("1.3", [](FEnv Env)
	{
		for (const FRecordset&& One : Base::Search(Env["grown.thing"], FDomain()))
		{
			const FValue Kept = One.Get("kept").AsStr() == "second" ? One.Get("note") : FValue("before its turn");
			Base::Write(One, Env.Vals({{"kept", Kept}}));
		}
	});
#endif
	App.Extend("res.partner").Field("grown", Char()).Check("not_grown_out", FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "Grown out"}}, "Not that name while grown is installed");
#if FIXTURE_STEP >= 2
	App.Extend("grown.thing").Field("size", Integer()).Field("loud", Char().Compute(ComputeLoud).Depends({"name"}).Stored()).Method(ComputeLoud, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("loud", std::string(One.Get("name").AsStr()) + "!");
		}
	});
	// Worked out from what is worked out itself, in another table.
	App.Extend("grown.heir").Field("heard", Char().Compute(ComputeHeard).Depends({"thing_id.loud"}).Stored()).Method(ComputeHeard, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("heard", std::string(One.Related("thing_id").Get("loud").AsStr()) + "?");
		}
	});
	App.Extend("grown.thing").Field("pieces", Integer().Default(5)).Field("mood", Char().Default("calm").RenamedFrom({"temper"}));
#	if FIXTURE_STEP == 2
	App.Extend("grown.thing").Field("title", Char().Compute(ComputeTitle).Depends({"name"}).Stored());
#	else
	App.Extend("grown.thing").Field("title", Char().Compute(ComputeTitle).Depends({"name", "size"}).Stored());
#	endif
	App.Extend("grown.thing").Method(ComputeTitle, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
#	if FIXTURE_STEP != 2
			One.Set("title", std::string(One.Get("name").AsStr()) + " of " + std::to_string(One.Get("size").AsInt()));
#	else
			One.Set("title", std::string(One.Get("name").AsStr()));
#	endif
		}
	});
	App.Migrate("1.1", [](FEnv Env)
	{ Base::Write(Base::Search(Env["grown.thing"], FDomain()), Env.Vals({{"size", 7}})); });
#endif
	// Worked out, unless somebody says otherwise; called something else before.
#if FIXTURE_STEP == 1
	App.Extend("grown.thing").Field("guess", Integer().Compute(ComputeGuess).Depends({"name"}).Stored().Readonly(false)).Method(ComputeGuess, [](TCall<void()>& Self)
	{ Base::Write(Self, Self.Env().Vals({{"guess", 2}})); });
#else
	App.Extend("grown.thing").Field("estimate", Integer().Compute(ComputeGuess).Depends({"name"}).Stored().Readonly(false).RenamedFrom({"guess"})).Method(ComputeGuess, [](TCall<void()>& Self)
	{ Base::Write(Self, Self.Env().Vals({{"estimate", 3}})); });
#endif
#if FIXTURE_STEP == 1
	App.Extend("grown.thing").Field("word", Char()).Field("next", Integer());
	App.Extend("res.partner").Field("grown_paper", File().Groups("base.group_system")).Field("grown_other", File());
#else // called "phrase" in between, in a version nobody here had
	App.Extend("grown.thing").Field("saying", Char().Default("nothing").RenamedFrom({"phrase", "word"})).Field("following", Integer().RenamedFrom({"next"}));
	App.Extend("res.partner").Field("grown_scan", File().Groups("base.group_system").RenamedFrom({"grown_paper"})).Field("grown_other", File());
#endif
#if FIXTURE_STEP < 3
	App.Extend("grown.thing").Field("note", Char());
#else
	App.Extend("grown.thing").Field("note", Char().Compute(ComputeNote).Depends({"name"}).Stored()).Method(ComputeNote, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("note", "worked out");
		}
	});
#endif
#if FIXTURE_STEP == 3
	App.Migrate("1.2", [](FEnv Env)
	{
		if (Env.Raw()) // always so: a lambda that cannot return would have to say it, and C++20 has no place for that
		{
			throw FError("this step fails on purpose");
		}
	});
#elif FIXTURE_STEP >= 4
	App.Migrate("1.2", [](FEnv Env)
	{
		for (const FRecordset&& One : Base::Search(Env["grown.thing"], FDomain()))
		{
			Base::Write(One, Env.Vals({{"kept", One.Get("size").AsInt() == 7 ? "second" : "too early"}}));
		}
	});
#endif
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}

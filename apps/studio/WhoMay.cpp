// Who may do what with the records of a screen (WhoMay.h): read from what the engine says of each role (`access_summary` of
// res.groups, as the Settings show it), so that no right is worked out here a second way.
#include "Documents.h"
#include "WhoMay.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;

namespace
{
	constexpr uint32_t MostRoles = 300; // looked at for one screen

	// What can be done with a record: as a summary calls it, and the field of ir.model.access that gives it.
	constexpr std::array<std::pair<const char*, std::string_view>, 4> Deeds{{{"read", "perm_read"}, {"write", "perm_write"}, {"create", "perm_create"}, {"unlink", "perm_unlink"}}};

	// The records that are asked about.
	struct FAsked
	{
		std::string Model{};
		std::string Called{};  // what people call them, by which a summary says whose a rule is
		bool bIsGiven = false; // whether any role, or everybody, is allowed something: where not they are the administrators' own
	};

	// A line that allows nothing and forbids nothing.
	Studio::FDocument EmptyLine()
	{
		return Studio::FDocument{{"name", ""}, {"read", false}, {"write", false}, {"create", false}, {"unlink", false}, {"never", Studio::FDocument::array()}, {"rules", Studio::FDocument::array()}};
	}

	// The records of a model in ir.model, none where nothing of it is kept: an abstract one, or one that went with its app.
	FRecordset KeptRecords(const FEnv& System, const std::string& Model)
	{
		const bool bIsKept = System.HasModel(Model) && !(System[Model].Raw().cache->model->flags & ST_MF_ABSTRACT);
		return bIsKept ? Base::Search(System["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}.Limit(1)) : System["ir.model"].Browse({});
	}

	// What the rows that allow something on these records give without any role, null where there is no such row.
	Studio::FDocument LineOfEverybody(const FRecordset& Allowing)
	{
		Studio::FDocument Line;
		for (const FRecordset&& Row : Allowing)
		{
			if (!Row.Related("group_id").IsEmpty())
			{
				continue;
			}
			if (Line.is_null())
			{
				Line = EmptyLine();
			}
			for (const auto& [Deed, Field] : Deeds)
			{
				const bool bMay = Row.Get(Field).AsBool();
				if (bMay)
				{
					Line.at(Deed) = true;
				}
			}
		}
		return Line;
	}

	// Allows all that is not forbidden: an administrator has the records no role is given anything on.
	void AllowTheRest(Studio::FDocument& Line)
	{
		const Studio::FDocument Never = Line.at("never");
		for (const auto& [Deed, Field] : Deeds)
		{
			const std::string Name = Deed;
			const bool bIsForbidden = std::ranges::any_of(Never, [&Name](const Studio::FDocument& One)
			{ return One.get<std::string>() == Name; });
			Line.at(Deed) = !bIsForbidden;
		}
	}

	// What the summary of a role says of these records, null where it says nothing of them. It names the records of a rule by what
	// people call them alone: where two kinds are called the same, the rules of both are here, and RightsOn says so ("alike").
	Studio::FDocument LineOfRole(const Studio::FDocument& Summary, const FAsked& Asked)
	{
		Studio::FDocument Line = EmptyLine();
		bool bSaysAnything = false;
		for (const Studio::FDocument& One : Summary.at("models"))
		{
			if (Studio::TextOf(One, "model") == Asked.Model)
			{
				bSaysAnything = true;
				for (const auto& [Deed, Field] : Deeds)
				{
					const bool bMay = One.at(Deed).get<bool>();
					Line.at(Deed) = bMay;
				}
				const Studio::FDocument Never = One.at("never");
				Line.at("never") = Never;
			}
		}
		if (!Asked.bIsGiven && Summary.at("rest").get<bool>())
		{
			bSaysAnything = true;
			AllowTheRest(Line);
		}
		for (const Studio::FDocument& Rule : Summary.at("rules"))
		{
			if (Studio::TextOf(Rule, "model") == Asked.Called)
			{
				bSaysAnything = true;
				Line.at("rules").push_back({{"text", Rule.at("text")}, {"forbid", Rule.at("forbid")}});
			}
		}
		return bSaysAnything ? Line : Studio::FDocument();
	}

	// Puts a line for each role that says something of these records into `Out`, and whether there are more roles than that.
	void AddRoles(const FEnv& System, const FAsked& Asked, Studio::FDocument& Out)
	{
		const FRecordset Roles = Base::Search(System["res.groups"], FDomain().Limit(MostRoles + 1)); // in the order of their names, as the Settings have them
		const uint32_t Most = std::min(Roles.Num(), MostRoles);
		for (uint32_t At = 0; At < Most; ++At)
		{
			const FRecordset Role = Roles[At];
			const Studio::FDocument Summary = Studio::Parsed(Role.Get("access_summary").AsStr()); // the first one read has those of all the roles worked out with it
			Studio::FDocument Line = LineOfRole(Summary, Asked);
			if (!Line.is_null())
			{
				const std::string Name = Studio::TextIn(Role, "full_name");
				Line.at("name") = Name;
				Out.at("roles").push_back(Line);
			}
		}
		const bool bMore = Roles.Num() > MostRoles;
		Out.at("more") = bMore;
	}
} // namespace

Studio::FDocument Studio::RightsOn(const FEnv& System, const std::string& Model)
{
	FDocument Out{{"records", false}, {"alike", false}, {"everybody", nullptr}, {"rules", FDocument::array()}, {"roles", FDocument::array()}, {"more", false}};
	const FRecordset Records = KeptRecords(System, Model);
	if (Records.IsEmpty())
	{
		return Out;
	}
	const FValue Number = FValue::Ref(Records.Id());
	const FRecordset Allowing = Base::Search(System["ir.model.access"], FDomain{{.Field = "model_id", .OperatorCode = ST_EQ, .Value = Number}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}, {.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}});
	const FAsked Asked{.Model = Model, .Called = TextIn(Records, "name"), .bIsGiven = !Allowing.IsEmpty()};
	const bool bAlike = Base::SearchCount(System["ir.model"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Asked.Called}}) > 1;
	const FDocument Everybody = LineOfEverybody(Allowing);
	Out.at("records") = true;
	Out.at("alike") = bAlike;
	Out.at("everybody") = Everybody;
	for (const FRecordset&& Rule : Base::Search(System["ir.rule"], FDomain{{.Field = "model_id", .OperatorCode = ST_EQ, .Value = Number}, {.Field = "global", .OperatorCode = ST_EQ, .Value = true}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("id")))
	{
		const std::string Sentence = TextIn(Rule, "name");
		Out.at("rules").push_back(Sentence);
	}
	AddRoles(System, Asked, Out);
	return Out;
}

// The app that tests/fixtures/Keeping.cpp has in several versions, set up in a database of its own, and notes of fields to put
// into that database by hand. For the tests of what an upgrade makes of values (KeptColumnsTests.cpp, FieldNotesTests.cpp).
#pragma once

#include "Harness.h"
#include "Strata/Host.h"
#include "mounting/AppsFolder.h"
#include "storage/Store.h"

#include <set>
#include <string>

// The app at its first version in a database of its own, with its newer ones put beside it as the test goes on.
struct FKeptWorld
{
	FFolder Folder{};
	std::set<std::string> Put{}; // the versions that are in the folder already
	st_id Partner = 0, First = 0, Second = 0;

	FKeptWorld() noexcept(false)
	{
		Folder.Put("keeping-1.0");
		Look();
		Begin({"keeping"});
		Partner = Made("res.partner", FJsonDoc{{"name", "Linked"}, {"keeping_rank", 4}});
		First = Made("keeping.thing", FJsonDoc{{"name", "one"}, {"count", 3}, {"code", 42}, {"size", "small"}, {"colour", "red"}, {"note", "plain"}, {"spare", "first spare"}, {"partner_id", Partner}, {"partner_ids", {{6, 0, {Partner}}}}});
		Second = Made("keeping.thing", FJsonDoc{{"name", "two"}, {"count", -7}, {"code", 0}, {"colour", "red"}, {"spare", "second spare"}, {"extra_id", Made("keeping.extra", FJsonDoc{{"name", "beside"}})}});
	}
	FKeptWorld(const FKeptWorld&) = delete;
	FKeptWorld& operator=(const FKeptWorld&) = delete;
	FKeptWorld(FKeptWorld&&) = delete;
	FKeptWorld& operator=(FKeptWorld&&) = delete;
	~FKeptWorld() = default;

	static void Look()
	{
		FStrings Errors;
		Strata::Host::LookAgain(Errors);
	}
	static st_id Made(const std::string& Model, const FJsonDoc& Values)
	{
		const FRemote Got = Post("/api/models/" + Model + "/create", FJsonDoc{{"values", Values}});
		CHECK_EQ(Got.Status, 200);
		return Got.Body.value("id", st_id{0});
	}
	static void Write(st_id Id, const FJsonDoc& Values)
	{
		CHECK_EQ(Post("/api/models/keeping.thing/write", FJsonDoc{{"ids", {Id}}, {"values", Values}}).Status, 200);
	}
	// The field of a thing, as people read it.
	static FJsonDoc Held(st_id Id, const char* Field)
	{
		return Post("/api/models/keeping.thing/read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}}).Body.at("records").at(0).at(Field);
	}
	// Upgrades the app to this version: "" or why it was refused.
	[[nodiscard]] std::string To(const char* Version)
	{
		std::string Why;
		if (Put.insert(Version).second)
		{
			Folder.Put(std::string("keeping-") + Version);
			Look();
		}
		return Strata::Host::Upgrade({"keeping"}, Why) ? std::string() : Why;
	}
};

// A note of a field, or of a model's records (`Field` ""), at a place of the database.
inline Strata::Core::FFieldNote NoteOf(const char* App, const char* Model, const char* Field, const char* Table, const std::string& Column)
{
	return {.Table = Table, .Column = Column, .App = App, .Model = Model, .Field = Field, .Label = "Left", .Kind = Column.empty() ? "many2many" : "char", .Detail = {}};
}

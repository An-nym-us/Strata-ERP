// Drafts, publishing and history of what people arrange (Version.h).
#include "Changes.h"
#include "Documents.h"
#include "Version.h"

#include <cstddef>
#include <cstdint>
#include <string>

#include <Strata/Base.h>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t LongestNote = 1000; // bytes
	constexpr uint32_t MostShown = 100;  // versions the history tells of; older ones are kept

	// Tells a draft, or none, from another one, from what it was before, and from one made for another state of the thing.
	std::string MarkOf(const FRecordset& Draft, const std::string& State)
	{
		return Draft.IsEmpty() ? State : std::to_string(Draft.Id()) + "." + std::to_string(Draft.Get("times_kept").AsInt()) + (State.empty() ? "" : ".") + State;
	}
} // namespace

std::string Studio::AuthorOf(const FRecordset& Version)
{
	const FRecordset Author = Version.IsEmpty() ? Version : Version.Related("author_id");
	return Author.IsEmpty() ? LOCTEXT("Somebody", "Somebody").ToString() : std::string(Author.Get("name").AsStr());
}

std::string_view FStudioVersion::ThingField_Implementation()
{
	return Studio::NamedField({});
}

void FStudioVersion::RequireEditor_Implementation(int64_t /*unused*/)
{
	throw FAccessError("a model built on studio.version says who may arrange its things");
}

void FStudioVersion::CheckContent_Implementation(int64_t /*unused*/, std::string_view Arrangement)
{
	Studio::Parsed(Arrangement);
}

void FStudioVersion::PutInPlace_Implementation(int64_t /*unused*/, std::string_view /*unused*/) noexcept(false)
{
}

std::string FStudioVersion::TurnName_Implementation(int64_t Thing)
{
	return "arranging " + Model() + " " + std::to_string(Thing);
}

void FStudioVersion::FitAnew_Implementation(int64_t /*unused*/, int64_t /*unused*/) noexcept(false)
{
}

std::string FStudioVersion::StateOfThing_Implementation(int64_t /*unused*/) noexcept(false)
{
	return {};
}

void FStudioVersion::RememberState_Implementation(int64_t /*unused*/, int64_t /*unused*/) noexcept(false)
{
}

std::string FStudioVersion::AsItStands_Implementation(int64_t Thing, int64_t Version)
{
	return Studio::FDocument{{"content", Studio::Parsed(VersionsOf(Thing, {{.Field = "id", .OperatorCode = ST_EQ, .Value = Version}}).Get("content").AsStr())}, {"unsure", ""}}.dump();
}

std::string FStudioVersion::StartingContent_Implementation(int64_t /*unused*/)
{
	return "[]";
}

bool FStudioVersion::Ships_Implementation(int64_t /*unused*/) noexcept(false)
{
	return false;
}

std::string FStudioVersion::TellAssistant_Implementation(int64_t Thing, std::string_view, std::string_view)
{
	RequireEditor(Thing);
	return {};
}

std::string FStudioVersion::WithAnswer_Implementation(int64_t Thing, std::string_view, std::string_view Answer, std::string_view)
{
	RequireEditor(Thing);
	if (!Answer.empty())
	{
		throw FError("a model built on studio.version says what an assistant may change of its things");
	}
	return {};
}

FRecordset FStudioVersion::VersionsOf(int64_t Thing, const FDomain& Among)
{
	return Base::Search(Env().Sudo()[Model()], (FDomain{{.Field = ThingField(), .OperatorCode = ST_EQ, .Value = FValue::Ref(Thing)}} && Among).OrderBy("number desc, id desc").Limit(MostShown));
}

FRecordset FStudioVersion::DraftOf(int64_t Thing)
{
	return VersionsOf(Thing, {{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env().Uid())}});
}

FRecordset FStudioVersion::PublishedOf(int64_t Thing)
{
	return VersionsOf(Thing, {{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}});
}

// Before anything is read: what was read earlier would still be as it was before the one waited for. Who has no right to the model
// at all does not get this far, and the others are refused right after.
void FStudioVersion::KeepToOneself(int64_t Thing)
{
	Env().LockKey(TurnName(Thing));
}

std::string FStudioVersion::WorkOn_Implementation(int64_t Thing)
{
	RequireEditor(Thing);
	const std::string ThingState = StateOfThing(Thing);
	const Studio::FDocument Starting = Studio::Parsed(StartingContent(Thing));
	const Studio::FDocument Shipped = Ships(Thing) ? Starting : Studio::FDocument();
	Studio::FDocument Out{{"published", 0}, {"content", Starting}, {"draft", nullptr}, {"history", Studio::FDocument::array()}, {"state", ThingState}, {"unsure", ""}, {"shipped", Shipped}};
	for (const FRecordset&& Version : VersionsOf(Thing, {{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}}))
	{
		if (Version.Get("state").AsStr() == "published")
		{
			Out["published"] = Version.Get("number").AsInt();
			Out.update(Studio::Parsed(AsItStands(Thing, Version.Id())));
		}
		Out["history"].push_back({{"number", Version.Get("number").AsInt()},
		                          {"author", Studio::AuthorOf(Version)},
		                          {"on", Version.Get("published_on").AsDatetime().ToString()},
		                          {"note", std::string(Version.Get("note").AsStr())}});
	}
	const FRecordset Draft = DraftOf(Thing);
	if (!Draft.IsEmpty())
	{
		const Studio::FDocument Standing = Studio::Parsed(AsItStands(Thing, Draft.Id()));
		Out["draft"] = {{"based_on", Draft.Get("based_on").AsInt()}, {"content", Standing["content"]}, {"mark", MarkOf(Draft, ThingState)}};
		Out["unsure"] = Standing["unsure"];
	}
	return Out.dump();
}

std::string FStudioVersion::KeepDraft_Implementation(int64_t Thing, std::string_view Arrangement, int64_t Based, std::string_view Mark)
{
	KeepToOneself(Thing);
	RequireEditor(Thing);
	Studio::Received(Arrangement);
	CheckContent(Thing, Arrangement);
	const std::string ThingState = StateOfThing(Thing);
	FRecordset Draft = DraftOf(Thing);
	if (MarkOf(Draft, ThingState) != Mark)
	{
		return {};
	}
	if (Draft.IsEmpty())
	{
		Draft = Base::Create(Env().Sudo()[Model()], Env().Vals({{ThingField(), FValue::Ref(Thing)}, {"author_id", FValue::Ref(Env().Uid())}, {"content", Arrangement}, {"based_on", Based}}));
	}
	else
	{
		Base::Write(Draft, Env().Vals({{"content", Arrangement}, {"based_on", Based}, {"times_kept", Draft.Get("times_kept").AsInt() + 1}}));
	}
	RememberState(Thing, Draft.Id());
	return MarkOf(Draft, ThingState);
}

bool FStudioVersion::DropDraft_Implementation(int64_t Thing, std::string_view Mark)
{
	KeepToOneself(Thing);
	RequireEditor(Thing);
	const FRecordset Draft = DraftOf(Thing);
	if (MarkOf(Draft, StateOfThing(Thing)) != Mark)
	{
		return false;
	}
	Base::Unlink(Draft);
	return true;
}

int64_t FStudioVersion::Publish_Implementation(int64_t Thing, std::string_view Reason, int64_t Based)
{
	KeepToOneself(Thing);
	RequireEditor(Thing);
	if (Reason.size() > LongestNote)
	{
		throw FError(LOCTEXT("LongNote", "The note is too long."));
	}
	const FRecordset Draft = DraftOf(Thing);
	if (Draft.IsEmpty())
	{
		throw FError(LOCTEXT("NoDraft", "There is no draft to publish."));
	}
	const FRecordset Current = PublishedOf(Thing);
	if ((Current.IsEmpty() ? 0 : Current.Get("number").AsInt()) != Based)
	{
		throw FError(FLocText::Format(LOCTEXT("Overtaken", "{0} published a newer version while you were working. Look at it first; your draft is kept."), Studio::AuthorOf(Current)));
	}
	FitAnew(Thing, Draft.Id());
	const std::string Arrangement = Studio::Parsed(AsItStands(Thing, Draft.Id()))["content"].dump();
	return PutOut(Thing, Draft, Arrangement, Reason);
}

int64_t FStudioVersion::PublishAs(int64_t Thing, std::string_view Arrangement, std::string_view Words)
{
	RequireEditor(Thing);
	return PutOut(Thing, Env().Sudo()[Model()], Arrangement, Words); // access: RequireEditor was asked just above
}

int64_t FStudioVersion::PutOut(int64_t Thing, const FRecordset& Version, std::string_view Arrangement, std::string_view Words)
{
	CheckContent(Thing, Arrangement);
	PutInPlace(Thing, Arrangement);
	return MakeNewest(Thing, Version, Arrangement, Words, FValue::Ref(Env().Uid()));
}

void FStudioVersion::NoteOutside(int64_t Thing, std::string_view Arrangement, std::string_view Words)
{
	const FRecordset Current = PublishedOf(Thing);
	if (Current.IsEmpty() || Studio::Parsed(Current.Get("content").AsStr()) != Studio::Parsed(Arrangement))
	{
		MakeNewest(Thing, Env().Sudo()[Model()], Arrangement, Words, FValue()); // access: RequireEditor, which whoever calls this asked
	}
}

int64_t FStudioVersion::MakeNewest(int64_t Thing, const FRecordset& Version, std::string_view Arrangement, std::string_view Words, const FValue& Author)
{
	const FRecordset Current = PublishedOf(Thing);
	const int64_t Next = (Current.IsEmpty() ? 0 : Current.Get("number").AsInt()) + 1;
	Base::Write(Current, Env().Vals({{"state", "past"}}));
	FVals Values = Env().Vals({{"state", "published"}, {"number", Next}, {"note", Words}, {"published_on", Now()}, {"content", Arrangement}});
	st_id Written = Version.Id();
	if (Version.IsEmpty())
	{
		Values.Set(ThingField(), FValue::Ref(Thing));
		Values.Set("author_id", Author);
		Written = Base::Create(Version, Values).Id();
	}
	else
	{
		Base::Write(Version, Values);
	}
	RememberState(Thing, Written);
	return Next;
}

std::string FStudioVersion::ContentOf_Implementation(int64_t Thing, int64_t Version)
{
	RequireEditor(Thing);
	const FRecordset Found = VersionsOf(Thing, {{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}, {.Field = "number", .OperatorCode = ST_EQ, .Value = Version}});
	if (Found.IsEmpty())
	{
		throw FMissingError(LOCTEXT("NoVersion", "There is no such version."));
	}
	return Studio::Parsed(AsItStands(Thing, Found.Id()))["content"].dump();
}

#undef LOCTEXT_NAMESPACE

// What Studio keeps of a thing people arrange (a screen, or something of another app): each person's draft, what is published,
// and every version published before it. An app with things of its own to arrange has a model built on this one.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>
#include <string_view>

// Abstract. A model built on it has the link to its thing, and says who may arrange it, what an arrangement may hold and
// what publishing does. Its records are made and changed by these methods alone, whoever asks. A model does not take _order,
// _rec_name and _by_code over from this one: it states them itself.
struct FStudioVersion : Strata::TModel<FStudioVersion>
{
	STRATA_MODEL_CLASS(FStudioVersion)
	static constexpr auto _name = "studio.version";
	static constexpr auto _description = "Version of an arrangement";
	static constexpr bool _abstract = true;
	static constexpr bool _by_code = true;

	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"published", "Published"}, {"past", "Past"}}).Required().Default("draft");
	Strata::FInteger Number = Integer("number").Default(0).Help("Counts what was published of one thing; a draft has none.");
	Strata::FInteger BasedOn = Integer("based_on").Default(0).Help("The number that was published when the draft began.");
	Strata::FInteger TimesKept = Integer("times_kept").Default(0).Help("Tells a draft from what it was when a window read it.");
	Strata::FJson Content = Json("content").Required().Default("[]");
	Strata::FChar Note = Char("note");
	Strata::FMany2one AuthorId = Many2one("author_id", "res.users").String("Author").OnDelete(Strata::SetNull);
	Strata::FDatetime PublishedOn = Datetime("published_on");

	// ---- what a model built on this one answers ----

	// The field that links to the thing.
	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	// Refuses who may not arrange this thing, and a thing that is not there.
	STRATA_METHOD("_require_editor", RequireEditor)
	[[noreturn]] void RequireEditor_Implementation(int64_t Thing);
	// Refuses an arrangement the thing cannot have.
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Thing, std::string_view Arrangement);
	// Makes an arrangement what everybody sees.
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Thing, std::string_view Arrangement) noexcept(false);

	// The name whoever changes what is arranged on a thing keeps until that is saved (FEnv::LockKey): two who publish, or one person
	// in two windows, take turns. As here, one for each thing.
	STRATA_METHOD("_turn_name", TurnName)
	std::string TurnName_Implementation(int64_t Thing);
	// Reads a version, by its id, anew before it is published, where more than people change the thing; as here nothing.
	STRATA_METHOD("_fit_anew", FitAnew)
	void FitAnew_Implementation(int64_t Thing, int64_t Version) noexcept(false);
	// Tells one state of a thing without what was arranged on it from another, where more than people change it: a draft that was
	// made for another state is not taken. Empty, as here, where nothing else does.
	STRATA_METHOD("_state_of_thing", StateOfThing)
	std::string StateOfThing_Implementation(int64_t Thing) noexcept(false);
	// Remembers of a version, by its id, what AsItStands goes by; as here nothing.
	STRATA_METHOD("_remember_state", RememberState)
	void RememberState_Implementation(int64_t Thing, int64_t Version) noexcept(false);
	// A version, by its id, as it is to be read now that the thing may have changed, as JSON: {"content", "unsure": what a person is
	// to look at before they go on, in words, empty for nothing}. As here, what it held. Never refused: who arranges the thing can
	// always open it.
	STRATA_METHOD("_as_it_stands", AsItStands)
	std::string AsItStands_Implementation(int64_t Thing, int64_t Version);

	// What the editor starts from while nothing was published yet, as JSON.
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Thing);
	// Whether the thing is an app's own, which is as it was shipped once nothing is arranged on it any more: that is what the editor
	// starts from then. As here, no: it was made by people.
	STRATA_METHOD("_ships", Ships)
	bool Ships_Implementation(int64_t Thing) noexcept(false);

	// What an assistant is told of an arrangement of the thing, the caller's draft as the server has it, as JSON: {"rules": how to
	// answer, the same for everybody, "told": what there is}. `Part`: the id of what is picked in it, "" for nothing. Empty, as
	// here: it cannot be asked about such things.
	STRATA_METHOD("_tell_assistant", TellAssistant)
	std::string TellAssistant_Implementation(int64_t Thing, std::string_view Arrangement, std::string_view Part);
	// That arrangement with the changes an answer names, looked at as if a person had made them; empty where it changes nothing.
	// `Wish`: what the caller asked for, in their own words. Refuses an answer that is not of the closed list of such things, and
	// as here every one but an empty one where there is no list; FMissingError where what it is about is not there (any more).
	STRATA_METHOD("_with_answer", WithAnswer)
	std::string WithAnswer_Implementation(int64_t Thing, std::string_view Arrangement, std::string_view Answer, std::string_view Wish);

	// ---- what the editor calls ----

	// What there is to work on, as JSON: {"published": its number, "content": what is published, "draft": the caller's own
	// {"based_on", "content", "mark"} or null, "history": [{"number", "author", "on", "note"}], the newest hundred, newest first,
	// "state": the mark to begin a draft with, "unsure": as in AsItStands, of the draft, else of what is published, "shipped": the
	// content that leaves the thing as its app ships it, null for one that was made by people}.
	STRATA_METHOD("work_on", WorkOn)
	std::string WorkOn_Implementation(int64_t Thing);
	// Keeps the caller's draft; `Based` is the published number it began from, `Mark` the one of the draft it goes on from, the
	// "state" of work_on for none. Gives its new mark, or "" when the draft is another one by now, as the caller went on with it in
	// another window, or the thing is: then nothing is kept.
	STRATA_METHOD("keep_draft", KeepDraft)
	std::string KeepDraft_Implementation(int64_t Thing, std::string_view Arrangement, int64_t Based, std::string_view Mark);
	// Throws the caller's draft away. `Mark` as above: false when it is another one by now, and the draft stays.
	STRATA_METHOD("drop_draft", DropDraft)
	bool DropDraft_Implementation(int64_t Thing, std::string_view Mark);
	// Publishes the caller's draft and gives its number. Refused when somebody published since `Based`: their work is not
	// written over by somebody who has not seen it.
	STRATA_METHOD("publish", Publish)
	int64_t Publish_Implementation(int64_t Thing, std::string_view Reason, int64_t Based);
	// What a version held, as JSON.
	STRATA_METHOD("content_of", ContentOf)
	std::string ContentOf_Implementation(int64_t Thing, int64_t Version);

	// Who publishes a thing, keeps or drops a draft of it, or takes it away does so one after the other: whoever comes second
	// waits here until the first is done. What they go by is read after this.
	void KeepToOneself(int64_t Thing);

	// Publishes this content with this note as the caller, whoever has a draft: those stay, and are told that somebody published since.
	// Gives the number. Whoever calls this keeps the turn of the thing already (KeepToOneself), and read what they go by after that.
	int64_t PublishAs(int64_t Thing, std::string_view Arrangement, std::string_view Words);

	// Notes what the thing is already as its newest version, by nobody, where people change it elsewhere too and it is not what was noted
	// last. Whoever calls this has asked RequireEditor, and keeps the turn as above.
	void NoteOutside(int64_t Thing, std::string_view Arrangement, std::string_view Words);

private:
	// What publishing does once all was asked: looks at the content, puts it in place and makes it the newest version, in this row, or
	// in a new one for none. Gives its number.
	int64_t PutOut(int64_t Thing, const Strata::FRecordset& Version, std::string_view Arrangement, std::string_view Words);
	// The last of that: the version is the newest now, and the one before it past. `Author`: of a new row.
	int64_t MakeNewest(int64_t Thing, const Strata::FRecordset& Version, std::string_view Arrangement, std::string_view Words, const Strata::FValue& Author);
	// What is published of the thing; none where nothing is.
	Strata::FRecordset PublishedOf(int64_t Thing);
	// The versions of the thing, read and written as the system: the methods above have asked RequireEditor first.
	Strata::FRecordset VersionsOf(int64_t Thing, const Strata::FDomain& Among = {});
	Strata::FRecordset DraftOf(int64_t Thing);
};

namespace Studio
{
	// Who published a version, by name; somebody who is no longer there, or nobody, has none. `Version`: under Sudo.
	std::string AuthorOf(const Strata::FRecordset& Version);
} // namespace Studio

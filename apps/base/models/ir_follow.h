// Being told of what changes on models that are named while the server runs: an app says which in a list it renews when it
// likes, and is told once for each save, last before it is kept. What the code of an app names itself is AfterChange.
#pragma once

#include <Strata/Model.h>

#include <string>
#include <string_view>
#include <vector>

namespace Strata
{

	// One line of the list: who is told, and of what. Every server has it before its next answer. Only the methods of
	// ir.follower write these.
	struct FIrFollow : TModel<FIrFollow>
	{
		STRATA_MODEL_CLASS(FIrFollow)
		static constexpr auto _name = "ir.follow";
		static constexpr auto _description = "Followed Model";
		static constexpr auto _rec_name = "res_model";
		static constexpr bool _by_code = true;
		static constexpr bool _log_access = false;

		FChar Model = Char("model").String("Told").Required().Readonly(); // goes with the app that is told, as with the one of the other
		FChar ResModel = Char("res_model").String("Model").Required().Readonly();
		FText FieldNames = Text("field_names").String("Fields").Readonly(); // with commas between them; "*": all that people or apps set
		FBoolean Made = Boolean("made").String("When one is made").Default(false).Readonly();
		FBoolean Deleted = Boolean("deleted").String("When one is deleted").Default(false).Readonly();
		FConstraint LineUnique = Unique("model_res_model_unique", {"model", "res_model"}, "This model is followed already."); // or its follower would be told twice
	};

	// What a model that wants to be told takes along (_inherit = "ir.follower").
	struct FIrFollower : TModel<FIrFollower>
	{
		STRATA_MODEL_CLASS(FIrFollower)
		static constexpr auto _name = "ir.follower";
		static constexpr auto _description = "Told of Changes";
		static constexpr bool _abstract = true;

		// Called with records of a followed model, as the system, with the person at work as the environment's user:
		//   "made"      new ones, with all their values;
		//   "changed"   ones that were there before and of which a followed field is another than it was before this save;
		//               Records.Before("field") says what it was. Changed and changed back is not changed;
		//   "deleted"   ones that are about to go and may: they can still be read. One made in the same save is not told of.
		// `bFromOutside`: somebody who is no colleague had a hand in it: a visitor's request, or what runs with
		// `from_outside` in its context, as a letter that came in does.
		// A great many deleted at once (delete_at_once) are told of as they go, in the job that deletes them. What an app's going
		// takes with it is told to nobody.
		// It is part of the save: an error refuses the save, and what is changed here is told to no follower. It may not commit.
		STRATA_METHOD("_told_of_followed", ToldOfFollowed)
		void ToldOfFollowed_Implementation(std::string_view What, FRecordset Records, bool bFromOutside) noexcept(false);

		// See Base::Follow.
		STRATA_METHOD("_follow", Follow)
		void Follow_Implementation(std::string_view Followed, std::string_view FieldNames, bool bMade, bool bDeleted); // ir_follow.cpp
		STRATA_METHOD("_follow_only", FollowOnly)
		void FollowOnly_Implementation(std::string_view Models); // ir_follow.cpp
	};

	namespace Base
	{
		// A model, the fields of it whose changes are told ("*": all that are set, not worked out), and whether new and
		// deleted records are. Only fields with one value kept with the record: no lists of records and no files.
		struct FFollowed
		{
			std::string Model;
			std::vector<std::string> Fields{};
			bool bMade = false;
			bool bDeleted = false;
		};
		inline constexpr TMethod<void(std::string_view, std::string_view, bool, bool)> FollowOne{"_follow"};
		inline constexpr TMethod<void(std::string_view)> FollowNoOther{"_follow_only"};
		// `Follower`, a model that has ir.follower, is told of these and nothing else from the next save on, on every server.
		//   Base::Follow(Env["studio.automation"], {{.Model = "sale.order", .Fields = {"state"}, .bMade = true}});
		// A model that is not there, or a field that cannot be followed, is refused by its name.
		// Who works the list out from records that people change waits first for those who do so just now (WaitToFollow).
		inline void WaitToFollow(const FRecordset& Follower)
		{
			Follower.Env().LockKey("ir.follow " + Follower.Model());
		}
		inline void Follow(const FRecordset& Follower, const std::vector<FFollowed>& All)
		{
			WaitToFollow(Follower);
			std::string Models;
			for (const FFollowed& One : All)
			{
				std::string Names;
				for (const std::string& Name : One.Fields)
				{
					Names += (Names.empty() ? "" : ",") + Name;
				}
				FollowOne(Follower, One.Model, Names, One.bMade, One.bDeleted);
				Models += (Models.empty() ? "" : ",") + One.Model;
			}
			FollowNoOther(Follower, Models);
		}
	} // namespace Base

} // namespace Strata

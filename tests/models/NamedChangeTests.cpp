// Being told of changes on models that are named while the server runs (base/models/ir_follow.h).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include <base/models/ir_follow.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	// One entry for each call: "made: Box=3", "changed: Box=3<2 outside" for records with their size now and before.
	constinit TOfTest<std::vector<std::string>> GHeard;
	enum class EDoes : uint8_t
	{
		Listens,
		Refuses,
		Commits,
		Changes,
		Deletes,
	};
	constinit TOfTest<EDoes> GDoes;
	// How many records came with each call.
	constinit TOfTest<std::vector<uint32_t>> GCounted;
} // namespace

struct FTWatchedParcel : TModel<FTWatchedParcel>
{
	STRATA_MODEL_CLASS(FTWatchedParcel)
	static constexpr auto _name = "t.parcel";

	FChar Name = Char("name");
	FInteger Size = Integer("size").Default(1);
	FInteger Paid = Integer("paid").Default(0);
	FInteger Twice = Integer("twice").Compute("_t_make_twice_parcel").Depends({"size"}).Store();
	FInteger Shown = Integer("shown").Compute("_t_make_shown_parcel").Depends({"size"});
	FMany2one NextId = Many2one("next_id", "t.parcel").OnDelete(SetNull);
	FMany2one InsideId = Many2one("inside_id", "t.parcel").OnDelete(Cascade);
	FOne2many InsideIds = One2many("inside_ids", "t.parcel", "inside_id");

	STRATA_METHOD("_t_make_twice_parcel", MakeTwice)
	void MakeTwice_Implementation()
	{
		for (const FTWatchedParcel& One : *this)
		{
			One.Twice = One.Size * 2;
		}
	}
	STRATA_METHOD("_t_make_shown_parcel", MakeShown)
	void MakeShown_Implementation()
	{
		for (const FTWatchedParcel& One : *this)
		{
			One.Shown = One.Size * 1;
		}
	}
};

struct FTListener : TModel<FTListener>
{
	STRATA_MODEL_CLASS(FTListener)
	static constexpr auto _name = "t.listener";
	static constexpr auto _inherit = "ir.follower";

	STRATA_METHOD("_told_of_followed", ToldOfFollowed)
	void ToldOfFollowed_Implementation(std::string_view What, FRecordset Records, bool bFromOutside)
	{
		std::string Heard = std::string(What) + ":";
		for (const FRecordset&& One : Records)
		{
			Heard += " " + std::string(One.Get("name").AsStr()) + "=" + std::to_string(One.Get("size").AsInt());
			Heard += What == "changed" ? "<" + std::to_string(One.Before("size").AsInt()) : "";
		}
		GHeard->push_back(Heard + (bFromOutside ? " outside" : ""));
		GCounted->push_back(Records.Num());
		if (*GDoes == EDoes::Deletes && What != "deleted")
		{
			Base::Unlink(Records[0]);
		}
		if (*GDoes == EDoes::Refuses)
		{
			throw FError("not this one");
		}
		if (*GDoes == EDoes::Commits)
		{
			Records.Env().Commit();
		}
		if (*GDoes == EDoes::Changes)
		{
			Base::Write(Records, Records.Env().Vals({{"size", 100}}));
		}
	}
};

// Another that is told, after t.listener.
struct FTListenerNext : TModel<FTListenerNext>
{
	STRATA_MODEL_CLASS(FTListenerNext)
	static constexpr auto _name = "t.listener.next";
	static constexpr auto _inherit = "ir.follower";

	STRATA_METHOD("_told_of_followed", ToldOfFollowed)
	void ToldOfFollowed_Implementation(std::string_view What, FRecordset Records, bool /*bFromOutside*/)
	{
		std::string Heard = "next " + std::string(What) + ":";
		for (const FRecordset&& One : Records)
		{
			Heard += " " + std::string(One.Get("name").AsStr());
		}
		GHeard->push_back(Heard);
	}
};

STRATA_STATIC_APP(AppTparcel, "tparcel", "1.0", "")
{
	App.Register<FTWatchedParcel, FTListener, FTListenerNext>();
}

namespace
{
	std::vector<Base::FFollowed> Sizes()
	{
		return {{.Model = "t.parcel", .Fields = {"size"}, .bMade = true, .bDeleted = true}};
	}

	// A database where t.listener follows this, and nothing was heard yet.
	void BeginFollowing(const std::vector<Base::FFollowed>& All)
	{
		Begin({"tparcel"});
		const auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		Base::Follow(Env["t.listener"], All);
		Env.Commit();
		GHeard->clear();
		GCounted->clear();
		*GDoes = EDoes::Listens;
	}
	FRecordset Parcel(const FEnv& Env, const std::string& Name, int64_t Size)
	{
		return Base::Create(Env["t.parcel"], Env.Vals({{"name", Name}, {"size", Size}}));
	}
	// What was heard since it was last asked, one after another.
	std::string Heard()
	{
		std::string Out;
		for (const std::string& One : *GHeard)
		{
			Out += (Out.empty() ? "" : "; ") + One;
		}
		GHeard->clear();
		return Out;
	}

	void EachKindOfChange()
	{
		Run("named changes: new, changed and deleted records are told of once a save, with what they were", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Box = Parcel(Env, "Box", 2);
			Base::Write(Box, Env.Vals({{"size", 3}}));
			CHECK_EQ(Heard(), "");
			Env.Commit();
			CHECK_EQ(Heard(), "made: Box=3");
			Base::Write(Box, Env.Vals({{"size", 4}}));
			Base::Write(Box, Env.Vals({{"size", 5}}));
			CHECK_EQ(Heard(), "");
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=5<3");
			Env.Commit();
			Base::Write(Box, Env.Vals({{"name", "Crate"}, {"paid", 7}})); // fields nobody follows
			Env.Commit();
			Base::Write(Box, Env.Vals({{"size", 6}}));
			Base::Write(Box, Env.Vals({{"size", 5}})); // and back
			Env.Commit();
			CHECK_EQ(Heard(), "");
			Base::Write(Box, Env.Vals({{"size", 8}}));
			Base::Unlink(Box);
			CHECK_EQ(Heard(), "deleted: Crate=8");
			Env.Commit();
			CHECK_EQ(Heard(), "");
			Base::Unlink(Parcel(Env, "Never", 1));
			Env.Commit();
			CHECK_EQ(Heard(), "");
		});
		Run("named changes: only what was asked for is told, and nothing once the list says no more", []
		{
			BeginFollowing({{.Model = "t.parcel", .Fields = {"*"}}});
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Box = Parcel(Env, "Box", 2);
			Env.Commit();
			CHECK_EQ(Heard(), "");
			Base::Write(Box, Env.Vals({{"paid", 1}}));
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=2<2");
			{ // another environment renews the list: this one goes by it from its next save on
				const auto Later = Host::NewEnv();
				const FEnv Other(Later.get());
				Base::Follow(Other["t.listener"], {{.Model = "t.parcel", .Fields = {"size"}}});
				Other.Commit();
			}
			Base::Write(Box, Env.Vals({{"paid", 2}}));
			Env.Commit();
			CHECK_EQ(Heard(), "");
			Base::Write(Box, Env.Vals({{"size", 3}}));
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=3<2");
			Base::Follow(Env["t.listener"], {});
			Env.Commit();
			Base::Write(Box, Env.Vals({{"size", 4}}));
			Base::Unlink(Box);
			Env.Commit();
			CHECK_EQ(Heard(), "");
			CHECK_EQ(Base::SearchCount(Env["ir.follow"], FDomain()), int64_t{0});
		});
		Run("named changes: a value worked out, and a link let go as its record is deleted, are changes too", []
		{
			BeginFollowing({{.Model = "t.parcel", .Fields = {"twice", "next_id"}, .bDeleted = true}});
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Next = Parcel(Env, "Next", 1);
			const FRecordset Box = Parcel(Env, "Box", 2);
			Base::Write(Box, Env.Vals({{"next_id", FValue::Ref(Next.Id())}}));
			const FRecordset Inside = Parcel(Env, "Inside", 4);
			Base::Write(Inside, Env.Vals({{"inside_id", FValue::Ref(Next.Id())}}));
			Env.Commit();
			CHECK_EQ(Heard(), "");
			Base::Write(Box, Env.Vals({{"size", 3}}));
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=3<3"); // only the size's own followers are told what it was
			Base::Unlink(Next);
			CHECK_EQ(Heard(), "deleted: Next=1; deleted: Inside=4");
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=3<3");
		});
	}

	void EachEdge()
	{
		Run("named changes: what was taken back is told to nobody", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Box = Parcel(Env, "Box", 2);
			Env.Commit();
			CHECK_EQ(Heard(), "made: Box=2");
			Base::Write(Box, Env.Vals({{"size", 3}}));
			CHECK_ERROR("not after all", Env.Atomic([&]
			{
				Base::Write(Box, Env.Vals({{"size", 4}}));
				Parcel(Env, "Gone", 1);
				throw FError("not after all");
			}));
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Box=3<2");
			Base::Write(Box, Env.Vals({{"size", 9}}));
			Env.Rollback();
			Env.Commit();
			CHECK_EQ(Heard(), "");
		});
		Run("named changes: whoever is told may refuse the save, and is told again when it is tried again", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Box = Parcel(Env, "Box", 2);
			*GDoes = EDoes::Refuses;
			CHECK_ERROR("not this one", Env.Commit());
			CHECK_EQ(Heard(), "made: Box=2");
			CHECK_ERROR("not this one", Env.Commit());
			CHECK_EQ(Heard(), "made: Box=2");
			*GDoes = EDoes::Listens;
			Env.Commit();
			CHECK_EQ(Heard(), "made: Box=2");
			*GDoes = EDoes::Refuses;
			CHECK_ERROR("not this one", Base::Unlink(Box));
			*GDoes = EDoes::Listens;
			Env.Commit();
			CHECK_EQ(Base::SearchCount(Env["t.parcel"], FDomain()), int64_t{1});
		});
		Run("named changes: what is changed while being told is saved, and told to no follower; committing there is refused", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Box = Parcel(Env, "Box", 2);
			*GDoes = EDoes::Changes;
			Env.Commit();
			CHECK_EQ(Heard(), "made: Box=2");
			CHECK_EQ(Box.Get("size").AsInt(), int64_t{100});
			*GDoes = EDoes::Commits;
			Base::Write(Box, Env.Vals({{"size", 3}}));
			CHECK_ERROR("cannot commit", Env.Commit());
		});
		Run("named changes: what one that is told deletes is not told of to the next, nor what goes with it", []
		{
			BeginFollowing({{.Model = "t.parcel", .Fields = {"size"}, .bMade = true}});
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Base::Follow(Env["t.listener.next"], {{.Model = "t.parcel", .Fields = {"size"}, .bMade = true, .bDeleted = true}});
			Env.Commit();
			*GDoes = EDoes::Deletes;
			const FRecordset Box = Parcel(Env, "Box", 1);
			const FRecordset Inside = Parcel(Env, "Inside", 2);
			Base::Write(Inside, Env.Vals({{"inside_id", FValue::Ref(Box.Id())}}));
			const FRecordset Other = Parcel(Env, "Other", 3);
			Env.Commit();
			CHECK_EQ(Heard(), "made: Box=1 Inside=2 Other=3; next made: Other");
			Base::Write(Other, Env.Vals({{"size", 4}}));
			Env.Commit();
			CHECK_EQ(Heard(), "changed: Other=4<3");
			CHECK_EQ(Base::SearchCount(Env["t.parcel"], FDomain()), int64_t{0});
		});
		Run("named changes: a great many are told of a thousand at a time, and of those that are left", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			std::vector<FVals> Many;
			for (int Nth = 0; Nth < 1001; ++Nth)
			{
				Many.push_back(Env.Vals({{"name", "Box"}, {"size", Nth}}));
			}
			const FRecordset All = Env["t.parcel"].CreateMany(Many);
			Env.Commit();
			CHECK(*GCounted == (std::vector<uint32_t>{1000, 1}));
			GCounted->clear();
			Base::Write(All[1000], Env.Vals({{"inside_id", FValue::Ref(All[0].Id())}, {"size", 5}}));
			Base::Write(All[0], Env.Vals({{"size", 6}}));
			*GDoes = EDoes::Deletes;
			Env.Commit();
			CHECK(*GCounted == (std::vector<uint32_t>{2}));
			CHECK_EQ(Base::SearchCount(Env["t.parcel"], FDomain()), int64_t{999});
		});
		Run("named changes: a model is in the list of whoever follows it once, however it came there", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_ERROR("followed already", Base::Create(Env["ir.follow"], Env.Vals({{"model", "t.listener"}, {"res_model", "t.parcel"}})));
		});
		Run("named changes: who renews a list waits for whoever renews the same one", []
		{
			BeginFollowing(Sizes());
			const auto First = Host::NewEnv();
			const FEnv One(First.get());
			Base::WaitToFollow(One["t.listener"]);
			const auto Second = Host::NewEnv();
			const FEnv Two(Second.get());
			CHECK(!Core::Owner(Two.Raw())->Store().TakeKeyIfFree("ir.follow t.listener"));
			CHECK(Core::Owner(Two.Raw())->Store().TakeKeyIfFree("ir.follow t.listener.next"));
			Two.Rollback();
			One.Commit();
			Base::Follow(Two["t.listener"], {});
			Two.Commit();
			CHECK_EQ(Base::SearchCount(Two["ir.follow"], FDomain()), int64_t{0});
		});
		Run("named changes: what somebody from outside had a hand in is told apart", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Parcel(Env, "Ours", 1);
			{
				const FContextScope Letter = Env.WithContext({{"from_outside", true}});
				Parcel(Env, "Theirs", 2);
			}
			Env.Commit();
			CHECK_EQ(Heard(), "made: Ours=1; made: Theirs=2 outside");
			const auto Visit = Host::NewEnv();
			const FEnv Visitor(Visit.get());
			Core::Owner(Visitor.Raw())->Named.WorkForOutside(); // as a public route has it
			Parcel(Visitor, "Asked", 3);
			Visitor.Commit();
			CHECK_EQ(Heard(), "made: Asked=3 outside");
			Base::Unlink(Base::Search(Visitor["t.parcel"], FDomain{{"name", ST_EQ, "Ours"}}));
			CHECK_EQ(Heard(), "deleted: Ours=1 outside");
		});
		Run("named changes: what is done in another person's name within a save is told of with the rest", []
		{
			BeginFollowing(Sizes());
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Parcel(Env, "Mine", 1);
			Core::WorkAsUser(*Core::Owner(Env.Raw()), 1, [](Core::FEnv& Theirs)
			{ Parcel(FEnv(&Theirs.Abi).Sudo(), "Theirs", 2); });
			CHECK_EQ(Heard(), "");
			Env.Commit();
			CHECK_EQ(Heard(), "made: Mine=1 Theirs=2");
		});
		Run("named changes: a model that is not there and a field that is not kept with the record are refused by name", []
		{
			Begin({"tparcel"});
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Listener = Env["t.listener"];
			CHECK_ERROR("'nothing' of 't.parcel' cannot be followed: there is none", Base::Follow(Listener, {{.Model = "t.parcel", .Fields = {"nothing"}}}));
			CHECK_ERROR("'shown' of 't.parcel' cannot be followed: it is not one value", Base::Follow(Listener, {{.Model = "t.parcel", .Fields = {"shown"}}}));
			CHECK_ERROR("'inside_ids' of 't.parcel' cannot be followed", Base::Follow(Listener, {{.Model = "t.parcel", .Fields = {"inside_ids"}}}));
			CHECK_ERROR("t.nowhere", Base::Follow(Listener, {{.Model = "t.nowhere"}}));
			CHECK_ERROR("keeps no records", Base::Follow(Listener, {{.Model = "ir.follower"}}));
		});
	}

	void ModelsNamedChangeTestsEach()
	{
		EachKindOfChange();
		EachEdge();
	}
} // namespace

extern const FArea ModelsNamedChangeTests;
constinit const FArea ModelsNamedChangeTests("named changes", {&AppTparcel}, ModelsNamedChangeTestsEach);

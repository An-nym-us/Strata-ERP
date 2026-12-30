// Pictures people add to the website: who adds one, what is a picture, its address that nobody can guess, the parts that are
// cut out of one, and keeping those that are shown somewhere. And how pictures are shown: whole or filling their place, in another
// shape on a phone, in every way a wall is arranged, and as the sign beside the name of the website.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>
#include <website/Content.h>
#include <website/Pieces.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr FFixedText Png = "\x89PNG\r\n\x1a\n and what else is in it";

	struct FPictureWorld : FWebsiteWorld
	{
		FPictureWorld() = default;
		FPictureWorld(const FPictureWorld&) = delete;
		FPictureWorld& operator=(const FPictureWorld&) = delete;
		FPictureWorld(FPictureWorld&&) = delete;
		FPictureWorld& operator=(FPictureWorld&&) = delete;
		~FPictureWorld() = default;

		const FKeptFiles Kept{};

		// A file somebody sent, as the picture of that name; `More`: what else is said of it.
		static FRemote Add(const Server::FHeaders& Who, const char* Name, const std::string& Bytes, const FJsonDoc& More = FJsonDoc::object())
		{
			const FRemote Begun = AskAs(Who, "POST", "/api/files", {{"name", "a file"}, {"size", Bytes.size()}});
			CHECK_EQ(Begun.Status, 200);
			const std::string File = Begun.Body["id"].dump();
			CHECK_EQ(Server::Handle("POST", "/api/files/" + File + "/0", Bytes, Who).Status, 200);
			FJsonDoc Values{{"name", Name}, {"picture", Begun.Body["id"]}, {"key", "my own"}};
			Values.update(More);
			return On(Who, "website.picture", "create", {{"values", Values}});
		}
		[[nodiscard]] FJsonDoc Find(const FRemote& Made) const
		{
			CHECK_EQ(Made.Error(), std::string());
			return On(Writer, "website.picture", "read", {{"ids", {Made.Body["id"]}}, {"fields", {"name", "key", "picture", "original_id", "cut"}}}).Body.at("records").at(0);
		}
		[[nodiscard]] FRemote Delete(const FJsonDoc& Picture) const
		{
			return On(Writer, "website.picture", "unlink", {{"ids", {Picture["id"]}}});
		}
	};
	// A part of a picture, as the editor says how it was cut.
	FJsonDoc GoodCut()
	{
		return {{"x", 100}, {"y", 0}, {"w", 900}, {"h", 1000}, {"turn", 3}, {"tilt", -15}, {"mirrored", true}};
	}
	FJsonDoc PartOf(const FJsonDoc& Original, const FJsonDoc& Cut = GoodCut())
	{
		return {{"original_id", Original["id"]}, {"cut", Cut}};
	}

	std::string AddressOf(const FJsonDoc& Picture)
	{
		return "/site/assets/picture/" + Picture["key"].get<std::string>();
	}
	std::string PictureNamed(const FJsonDoc& Picture)
	{
		return "file:" + Picture["key"].get<std::string>();
	}

	void AddingTests()
	{
		Run("website pictures: an editor adds one, and whoever knows its address is given it as it was sent", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc Other = World.Find(FPictureWorld::Add(World.Second, "The mill", Png));
			CHECK(Picture["name"] == "The mill" && Picture["picture"]["kind"] == "image/png");
			const std::string Key = Picture["key"].get<std::string>();
			CHECK(Key.size() == 32 && Key != Other["key"].get<std::string>() && std::set<char>(Key.begin(), Key.end()).size() > 4 && Key.substr(0, 8) != Key.substr(8, 8));
			const Server::FReply Given = Visit(AddressOf(Picture));
			CHECK_EQ(Given.Status, 200);
			CHECK_EQ(Given.Body, Png);
			CHECK_EQ(Given.Header("Content-Type"), std::string("image/png"));
			CHECK_EQ(Given.Header("Content-Security-Policy"), std::string("default-src 'none'; style-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'self'"));
			CHECK_EQ(Given.Header("Cache-Control"), std::string("public, max-age=31536000, immutable"));
			for (const std::string& Nowhere : {std::string("/site/assets/picture/"), AddressOf(Picture) + "0", AddressOf(Picture).substr(0, 52), "/site/assets/picture/" + Picture["id"].dump(), "/site/assets/picture/" + std::string(32, '0')})
			{
				CHECK_EQ(Visit(Nowhere).Status, 404);
			}
		});

		Run("website pictures: who is no editor adds, sees and deletes none", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			CHECK_EQ(World.Add(World.Reader, "Mine", Png).Status, 404);
			for (const Server::FHeaders& Who : {World.Reader, Server::FHeaders{}})
			{
				CHECK(On(Who, "website.picture", "search", {{"fields", {"key"}}}).Status != 200);
				CHECK(On(Who, "website.picture", "unlink", {{"ids", {Picture["id"]}}}).Status != 200);
			}
			CHECK_EQ(Visit(AddressOf(Picture)).Status, 200);
		});

		Run("website pictures: only what every browser shows and holds no script is one, up to 5 MB", []
		{
			const FPictureWorld World;
			for (const std::string& Good : {std::string("\xff\xd8\xff and more"), std::string("GIF89a and more"), std::string("RIFF\x04\x01\x01\x01WEBPVP8 ")})
			{
				CHECK_EQ(World.Add(World.Writer, "Good", Good).Error(), std::string());
			}
			for (const std::string& Bad : {std::string("<svg xmlns=\"http://www.w3.org/2000/svg\"><script>alert(1)</script></svg>"), std::string("<html><script>alert(1)</script>"), std::string("%PDF-1.7"), std::string("words")})
			{
				CHECK(Has(World.Add(World.Writer, "Bad", Bad).Error(), "is a PNG, JPEG, WebP or GIF file"));
			}
			CHECK_EQ(On(World.Writer, "website.picture", "search", FJsonDoc::object()).Body.at("ids").size(), size_t{3});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			const auto Sized = [&](size_t Bytes)
			{
				std::string Large = Png;
				Large.resize(Bytes, 'x');
				const st_id File = Base::AddFile(Env, "large.png", Large).Id();
				return Env.Vals({{"name", "Large"}, {"picture", FValue::Ref(File)}});
			};
			constexpr size_t Most = size_t{5} * 1024 * 1024;
			CHECK_EQ(Base::Create(Env["website.picture"], Sized(Most)).Num(), 1U);
			CHECK_ERROR("5 MB at the most", Base::Create(Env["website.picture"], Sized(Most + 1)));
		});

		Run("website pictures: one stays what it is, since browsers keep it, and only its name changes", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc Other = World.Find(FPictureWorld::Add(World.Writer, "Another", Png));
			const auto Write = [&](const FJsonDoc& Values)
			{ return On(World.Writer, "website.picture", "write", {{"ids", {Picture["id"]}}, {"values", Values}}); };
			CHECK(Has(Write({{"key", std::string(32, 'a')}}).Error(), "A picture stays what it is"));
			CHECK(Has(Write({{"picture", Other["picture"]["id"]}}).Error(), "A picture stays what it is"));
			CHECK_EQ(Write({{"name", "The old mill"}}).Status, 200);
			CHECK_EQ(Visit(AddressOf(Picture)).Status, 200);
		});
	}

	void CutTests()
	{
		Run("website pictures: a part cut out of one is a picture like any other, which knows its original and how it was cut", []
		{
			const FPictureWorld World;
			const FJsonDoc Whole = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			CHECK(Whole["original_id"].is_null() && Whole["cut"].is_null());
			const FJsonDoc Part = World.Find(FPictureWorld::Add(World.Second, "The mill", Png + ", a part", PartOf(Whole)));
			CHECK(Part["original_id"]["id"] == Whole["id"] && Part["cut"] == GoodCut());
			CHECK(Part["key"] != Whole["key"]);
			CHECK_EQ(Visit(AddressOf(Part)).Body, Png + ", a part");
			CHECK_EQ(Visit(AddressOf(Whole)).Body, Png);
			CHECK_EQ(World.Add(World.Reader, "Mine", Png, PartOf(Whole)).Status, 404);
			// The original can go: what was cut out of it stays, and is a whole picture from then on.
			CHECK_EQ(World.Delete(Whole).Status, 200);
			const FJsonDoc Alone = On(World.Writer, "website.picture", "read", {{"ids", {Part["id"]}}, {"fields", {"original_id"}}}).Body.at("records").at(0);
			CHECK(Alone["original_id"].is_null());
			CHECK_EQ(Visit(AddressOf(Part)).Status, 200);
			CHECK_EQ(World.Add(World.Writer, "A part of it", Png, PartOf(Part)).Error(), std::string());
		});
	}

	void CutRefusalTests()
	{
		Run("website pictures: a part says how it was cut, and is cut out of a whole picture", []
		{
			const FPictureWorld World;
			const FJsonDoc Whole = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc Part = World.Find(FPictureWorld::Add(World.Writer, "A part", Png, PartOf(Whole)));
			const auto Refusal = [&](const FJsonDoc& More)
			{ return FPictureWorld::Add(World.Writer, "Odd", Png, More).Error(); };
			const std::string NoWhole = "A part is cut out of a whole picture of the website, and not out of another part.";
			const std::string Odd = "This part of the picture cannot be read. Cut it out again.";
			CHECK_EQ(Refusal({{"cut", GoodCut()}}), NoWhole);
			CHECK_EQ(Refusal(PartOf(Part)), NoWhole);
			CHECK_EQ(Refusal({{"original_id", Whole["id"]}}), Odd);
			const auto With = [&](const char* Key, const FJsonDoc& Value)
			{
				FJsonDoc Cut = GoodCut();
				Cut[Key] = Value;
				return Refusal(PartOf(Whole, Cut));
			};
			const std::vector<std::pair<const char*, FJsonDoc>> Good = {{"x", 0}, {"w", 1}, {"h", 1}, {"turn", 0}, {"tilt", 15}, {"tilt", 0}, {"mirrored", false}};
			for (const auto& [Key, Value] : Good)
			{
				CHECK_EQ(With(Key, Value), std::string());
			}
			// The first two reach past the right and the lower edge by one.
			const std::vector<std::pair<const char*, FJsonDoc>> Bad = {{"x", 101}, {"y", 1}, {"x", -1}, {"y", -1}, {"w", 0}, {"h", 0}, {"w", 1001}, {"turn", 4}, {"turn", -1}, {"tilt", 16}, {"tilt", -16}, {"x", 1.5}, {"tilt", "3"}, {"mirrored", 1}, {"h", nullptr}, {"film", 1}};
			for (const auto& [Key, Value] : Bad)
			{
				CHECK_EQ(With(Key, Value), Odd);
			}
			FJsonDoc Short = GoodCut();
			Short.erase("mirrored");
			for (const FJsonDoc& Cut : {Short, FJsonDoc::array(), FJsonDoc::array({100, 0, 900, 1000, 3, -15, true}), FJsonDoc("all of it"), FJsonDoc(7)})
			{
				CHECK_EQ(Refusal(PartOf(Whole, Cut)), Odd);
			}
		});

		Run("website pictures: how a part was cut, and out of what, stays as it is", []
		{
			const FPictureWorld World;
			const FJsonDoc Whole = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc Other = World.Find(FPictureWorld::Add(World.Writer, "Another", Png));
			const FJsonDoc Part = World.Find(FPictureWorld::Add(World.Writer, "A part", Png, PartOf(Whole)));
			for (const FJsonDoc& Values : {FJsonDoc{{"cut", GoodCut()}}, FJsonDoc{{"original_id", Other["id"]}}, FJsonDoc{{"original_id", nullptr}}})
			{
				CHECK(Has(On(World.Writer, "website.picture", "write", {{"ids", {Part["id"]}}, {"values", Values}}).Error(), "A picture stays what it is"));
			}
			const FJsonDoc After = On(World.Writer, "website.picture", "read", {{"ids", {Part["id"]}}, {"fields", {"original_id", "cut"}}}).Body.at("records").at(0);
			CHECK(After["original_id"]["id"] == Whole["id"] && After["cut"] == GoodCut());
		});
	}

	void UseTests()
	{
		Run("website pictures: one that is shown on a page, in the header or in a draft is not deleted, and any other is", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc Unused = World.Find(FPictureWorld::Add(World.Writer, "Unused", Png));
			const FJsonDoc With = PageOf(FJsonDoc::array({{{"type", "picture"}, {"art", PictureNamed(Picture)}, {"alt", "A mill"}}}));
			const auto Refused = [&](const std::string& Where)
			{ CHECK_EQ(World.Delete(Picture).Error(), "\"The mill\" is shown on " + Where + ". Choose another picture there first."); };
			CHECK_EQ(Keep(World.Second, World.Home, With).Status, 200); // somebody else's draft, which the writer does not see
			Refused("a draft of the page \"Home\" by eva");
			CHECK_EQ(Drop(World.Second, World.Home).Body.at("result"), true);
			World.Release(World.Home, With, 0);
			CHECK(Has(Visit("/site").Body, "<img src=\"" + AddressOf(Picture) + "\" alt=\"A mill\" loading=\"lazy\">"));
			Refused("the page \"Home\"");
			World.Release(World.Home, GoodContent(), 1);
			FJsonDoc Shared = World.Shared();
			const FJsonDoc Before = Shared;
			Shared["header"]["art"] = PictureNamed(Picture);
			CHECK_EQ(KeepShared(World.Second, World.Site, Shared).Status, 200);
			Refused("a draft of the header or footer by eva");
			CHECK_EQ(Keep(World.Second, World.Home, With, 2).Status, 200);
			World.Share(Shared, 0);
			CHECK(Has(Visit("/site").Body, "<link rel=\"icon\" href=\"" + AddressOf(Picture) + "\">"));
			Refused("every page, in the header or footer"); // what visitors see, before the drafts that show it as well
			CHECK_EQ(Drop(World.Second, World.Home).Body.at("result"), true);
			CHECK_EQ(AskShared(World.Second, "drop_draft", FJsonDoc::array({World.Site, MarkIn(AskShared(World.Second, "work_on", FJsonDoc::array({World.Site})))})).Body.at("result"), true);
			CHECK_EQ(World.Delete(Unused).Status, 200);
			CHECK_EQ(Visit(AddressOf(Unused)).Status, 404);
			CHECK_EQ(Visit(AddressOf(Picture)).Status, 200);
			World.Share(Before, 1);
			const FRemote Kept = On(World.Second, "website.section", "create", {{"values", {{"name", "Mill"}, {"content", With["sections"][0]}}}});
			CHECK_EQ(Kept.Error(), std::string());
			Refused("the kept section \"Mill\"");
			CHECK_EQ(On(World.Second, "website.section", "unlink", {{"ids", {Kept.Body["id"]}}}).Status, 200);
			const FRemote Template = On(World.Second, "website.template", "create", {{"values", {{"name", "Mill"}, {"content", With}}}});
			CHECK_EQ(Template.Error(), std::string());
			Refused("the template \"Mill\"");
			CHECK_EQ(On(World.Second, "website.template", "unlink", {{"ids", {Template.Body["id"]}}}).Status, 200);
			CHECK_EQ(World.Delete(Picture).Status, 200); // an older version of a page does not hold it back
			CHECK_EQ(Visit(AddressOf(Picture)).Status, 404);
		});

		Run("website pictures: one that is not there is put on no page, in no header, and kept in no section or template", []
		{
			const FPictureWorld World;
			const std::string Gone = "file:" + std::string(32, 'a');
			const std::string Why = ": this picture is not there any more. Choose another one.";
			CHECK_EQ(Keep(World.Writer, World.Home, Changed("/sections/0/items/3/art", Gone)).Error(), "Section 1, item 4" + Why);
			CHECK_EQ(Keep(World.Writer, World.Home, Changed("/sections/0/background", "art:" + Gone)).Error(), "Section 1" + Why);
			FJsonDoc Wall = PieceOf("wall");
			Wall["list"].push_back({{"art", Gone}});
			CHECK_EQ(Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Wall}))).Error(), "Section 1, item 1, line 2" + Why);
			CHECK(WorkOn(World.Writer, World.Home)["draft"].is_null());
			FJsonDoc Shared = World.Shared();
			Shared["header"]["art"] = Gone;
			CHECK_EQ(KeepShared(World.Writer, World.Site, Shared).Error(), "The header" + Why);
			const FJsonDoc Page = Changed("/sections/0/items/3/art", Gone);
			CHECK_EQ(On(World.Writer, "website.section", "create", {{"values", {{"name", "Mill"}, {"content", Page["sections"][0]}}}}).Error(), "Section 1, item 4" + Why);
			CHECK_EQ(On(World.Writer, "website.template", "create", {{"values", {{"name", "Mill"}, {"content", Page}}}}).Error(), "Section 1, item 4" + Why);
			for (const auto& [Model, Good, Bad] : {std::tuple{"website.section", GoodContent().at("sections").at(0), Page["sections"][0]}, std::tuple{"website.template", GoodContent(), Page}})
			{
				const FRemote Made = On(World.Writer, Model, "create", {{"values", {{"name", "Mill"}, {"content", Good}}}});
				CHECK_EQ(Made.Error(), std::string());
				CHECK_EQ(On(World.Writer, Model, "write", {{"ids", {Made.Body["id"]}}, {"values", {{"content", Bad}}}}).Error(), "Section 1, item 4" + Why);
				PutRaw(std::string_view(Model) == "website.section" ? "website_section" : "website_template", Made.Body["id"].get<st_id>(), "content", FValue(std::string_view(Bad.dump())));
				FJsonDoc Other = Bad;
				const FJsonDoc::json_pointer Room(std::string_view(Model) == "website.section" ? "/room" : "/sections/0/room");
				Other[Room] = "small";
				CHECK_EQ(On(World.Writer, Model, "write", {{"ids", {Made.Body["id"]}}, {"values", {{"content", Other}}}}).Error(), std::string()); // it lacked that picture already
				// What cannot be shown any more still gets another name.
				PutRaw(std::string_view(Model) == "website.section" ? "website_section" : "website_template", Made.Body["id"].get<st_id>(), "content", FValue("{}"));
				CHECK_EQ(On(World.Writer, Model, "write", {{"ids", {Made.Body["id"]}}, {"values", {{"name", "Lake"}}}}).Error(), std::string());
			}
		});

		Run("website pictures: a page that lacks one is changed and published as ever, and a draft that lacks one is not published", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc With = Changed("/sections/0/items/3/art", PictureNamed(Picture));
			const std::string Why = "Section 1, item 4: this picture is not there any more. Choose another one.";
			const auto TakeAway = [&] // as another program could, or a database brought from elsewhere
			{ PutRaw("website_picture", Picture["id"].get<st_id>(), "key", FValue("none")); };
			CHECK_EQ(Keep(World.Writer, World.Home, With).Error(), std::string());
			TakeAway();
			CHECK_EQ(Keep(World.Writer, World.Home, With).Error(), std::string()); // what the draft has already is kept
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), Why);
			CHECK_EQ(Keep(World.Second, World.Home, With).Error(), Why); // somebody else's draft is not one's own
			PutRaw("website_page", World.Home, "content", FValue(std::string_view(With.dump())));
			World.Release(World.Home, With, 0);
			CHECK_EQ(Keep(World.Second, World.Home, With, 1).Error(), std::string());
			FJsonDoc Shared = World.Shared();
			const FJsonDoc Other = World.Find(FPictureWorld::Add(World.Writer, "The lake", Png));
			Shared["header"]["art"] = PictureNamed(Other);
			CHECK_EQ(KeepShared(World.Writer, World.Site, Shared).Error(), std::string());
			PutRaw("website_picture", Other["id"].get<st_id>(), "key", FValue("gone"));
			CHECK_EQ(KeepShared(World.Writer, World.Site, Shared).Error(), std::string());
			const auto PublishShared = [&]
			{ return AskShared(World.Writer, "publish", FJsonDoc::array({World.Site, "", 0})).Error(); };
			CHECK_EQ(PublishShared(), std::string("The header: this picture is not there any more. Choose another one."));
			PutRaw("website", World.Site, "content", FValue(std::string_view(Shared.dump())));
			CHECK_EQ(PublishShared(), std::string());
		});

		Run("website pictures: one that was deleted is not brought back by going back to what showed it", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			const FJsonDoc With = Changed("/sections/0/items/3/art", PictureNamed(Picture));
			CHECK_EQ(Keep(World.Writer, World.Home, With).Error(), std::string());
			CHECK_EQ(Keep(World.Writer, World.Home, GoodContent()).Error(), std::string());
			CHECK_EQ(World.Delete(Picture).Error(), std::string());
			CHECK_EQ(Keep(World.Writer, World.Home, With).Error(), std::string("Section 1, item 4: this picture is not there any more. Choose another one."));
			CHECK(!Has(WorkOn(World.Writer, World.Home)["draft"].dump(), PictureNamed(Picture)));
		});

		Run("website pictures: a draft of somebody who arranges no pages any more holds no picture back", []
		{
			const FPictureWorld World;
			const FJsonDoc Picture = World.Find(FPictureWorld::Add(World.Writer, "The mill", Png));
			CHECK_EQ(Keep(World.Second, World.Home, PageOf(FJsonDoc::array({{{"type", "picture"}, {"art", PictureNamed(Picture)}}}))).Status, 200);
			const auto Give = [&](st_id Role, auto Way)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, Way)}}));
					Env.Commit();
				});
			};
			st_id Editor = 0;
			st_id Above = 0;
			AsSystem([&](FEnv& Env)
			{
				Editor = Env.Ref("website.group_website_editor").Id();
				Above = Base::Create(Env["res.groups"], Env.Vals({{"name", "Shop window"}, {"implied_ids", FValue::Ids({Editor})}})).Id();
				Env.Commit();
			});
			Give(Editor, ST_IDS_REMOVE);
			Give(Above, ST_IDS_ADD); // a role built on the editor's is the editor's as well
			CHECK(Has(World.Delete(Picture).Error(), "a draft of the page \"Home\" by eva"));
			Give(Above, ST_IDS_REMOVE);
			CHECK_EQ(World.Delete(Picture).Status, 200);
		});
	}

	// How the page of a visitor has the only piece on it. The page is published.
	std::string PieceShown(const FWebsiteWorld& World, const FJsonDoc& Piece)
	{
		const std::string Page = InTag(Shown(World, PageOf(FJsonDoc::array({Piece})).dump()), "main");
		const size_t From = Page.find("<div class=\"item");
		const size_t Begin = Page.find('>', From) + 1;
		return Page.substr(Begin, Page.find("</div></div></section>", Begin) - Begin);
	}
	FJsonDoc WithMore(FJsonDoc Piece, const FJsonDoc& More)
	{
		Piece.update(More);
		return Piece;
	}
	// A drawing of ours in a frame of these classes.
	std::string FrameOf(const std::string& Class, const std::string& Attributes = "", const std::string& Art = "bike")
	{
		return "<span class=\"frame" + (Class.empty() ? "" : " " + Class) + "\"" + Attributes + "><img src=\"/site/assets/art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/" + Art + ".svg\" alt=\"\" loading=\"lazy\"></span>";
	}

	void WholeTests()
	{
		Run("website pictures: one that is shown whole fills no shape, and has a shape of its own on a phone", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Bike{{"type", "picture"}, {"art", "bike"}};
			constexpr auto Cases = std::to_array<std::pair<const char*, const char*>>({
				{R"({})", "shape-rounded"},
				{R"({"fit": "fill", "phone_shape": ""})", "shape-rounded"},
				{R"({"fit": "whole"})", "shape-plain whole phone-own"},
				{R"({"fit": "whole", "shape": "arch", "hover": "tilt", "focus": "top", "mirrored": true})", "shape-plain whole hover-tilt focus-top mirrored phone-own"},
				{R"({"fit": "whole", "shape": "round"})", "shape-plain whole phone-own"}, // a circle would cut it
				{R"({"fit": "whole", "phone_shape": "square"})", "shape-plain whole phone-square"},
				{R"({"phone_shape": "own"})", "shape-rounded phone-own"},
				{R"({"phone_shape": "wide", "shape": "arch"})", "shape-arch phone-wide"},
				{R"({"fit": "huge", "phone_shape": "huge"})", "shape-rounded"},
			});
			for (const auto& [More, Class] : Cases)
			{
				CHECK_EQ(PieceShown(World, WithMore(Bike, ParseJson(More))), "<figure class=\"picture\">" + FrameOf(Class) + "</figure>");
			}
			// A circle and a figure behind the picture have a size of their own on a phone.
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"shape", "round"}, {"phone_shape", "tall"}})), "<figure class=\"picture\"><span class=\"round-room\">" + FrameOf("shape-round") + "</span></figure>");
			const std::string Before = PieceShown(World, WithMore(Bike, {{"figure", "blob"}, {"phone_shape", "tall"}, {"fit", "whole"}, {"shape", "round"}}));
			CHECK(Has(Before, "<span class=\"mount figure-second\">") && Has(Before, FrameOf("shape-plain whole")));
		});

		Run("website pictures: one that opens large says what closes it, and one that is a link says where it opens", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Bike{{"type", "picture"}, {"art", "bike"}, {"large", true}};
			CHECK_EQ(PieceShown(World, Bike), "<figure class=\"picture\" data-close=\"Close\">" + FrameOf("shape-rounded", " data-large") + "</figure>");
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"art", ""}})), std::string("<figure class=\"picture\"></figure>"));
			const std::string Image = R"("><img src="/site/assets/art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/bike.svg" alt="" loading="lazy"></a>)";
			const std::string Link = R"(<figure class="picture"><a class="frame shape-rounded" href="/site/more")";
			const std::string Note = R"(<span class="unseen"> (opens in a new tab)</span>)";
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"to", "/site/more"}})), Link + Image.substr(1) + "</figure>");
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"to", "/site/more"}, {"new_tab", true}})), Link + " target=\"_blank\" rel=\"noopener" + Image + Note + "</figure>");
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"to", "tel:123"}, {"new_tab", true}})), R"(<figure class="picture"><a class="frame shape-rounded" href="tel:123)" + Image + "</figure>");
			CHECK_EQ(PieceShown(World, WithMore(Bike, {{"to", "/site/more"}, {"new_tab", true}, {"art", ""}})), std::string("<figure class=\"picture\"></figure>")); // no words of a link that is not there
		});

		Run("website pictures: slides are shown whole where that is said, each of them", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Slides{{"type", "slides"}, {"list", {{{"art", "bike"}}, {{"art", "kids"}}}}};
			CHECK(Has(PieceShown(World, Slides), "<ul><li>" + FrameOf("") + "</li><li>" + FrameOf("", "", "kids") + "</li></ul>"));
			CHECK(Has(PieceShown(World, WithMore(Slides, {{"fit", "whole"}})), "<ul><li>" + FrameOf("whole") + "</li><li>" + FrameOf("whole", "", "kids") + "</li></ul>"));
		});
	}

	void WallTests()
	{
		Run("website pictures: a wall is arranged as it says, and one that says nothing as walls always were", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Wall{{"type", "wall"}, {"list", {{{"art", "bike"}}}}};
			struct FCase
			{
				const char* More;
				const char* Class;
				const char* Frame;
			};
			constexpr const char* Always = "shape-rounded hover-closer";
			constexpr auto Cases = std::to_array<FCase>({
				{R"({})", "", Always},
				{R"({"arrangement": "even", "beside": 0, "gap": "usual", "shape": "rounded", "fit": "fill"})", "", Always},
				{R"({"arrangement": "first", "beside": 1})", " wall-first beside-1", Always},
				{R"({"arrangement": "uneven", "beside": 6, "gap": "none"})", " wall-uneven beside-6 gap-none", Always},
				{R"({"beside": 2, "gap": "large", "shape": "plain"})", " beside-2 gap-large", "shape-plain hover-closer"},
				{R"({"fit": "whole", "shape": "rounded"})", "", "shape-plain hover-closer whole"},
				// What stands in the database past every check.
				{R"({"arrangement": "heap", "beside": 7, "gap": "huge", "shape": "round"})", "", Always},
				{R"({"beside": -1})", "", Always},
				{R"({"beside": "3"})", "", Always},
			});
			for (const auto& [More, Class, Frame] : Cases)
			{
				CHECK_EQ(PieceShown(World, WithMore(Wall, ParseJson(More))), std::string("<div class=\"wall") + Class + "\"><figure>" + FrameOf(Frame) + "</figure></div>");
			}
			// One row can be stepped on, to be pushed along by the arrow keys.
			CHECK_EQ(PieceShown(World, WithMore(Wall, {{"arrangement", "row"}, {"large", true}})), R"(<div class="wall wall-row" tabindex="0" data-close="Close" data-back="Back" data-on="On"><figure>)" + FrameOf(Always, " data-large") + "</figure></div>");
		});

		Run("website pictures: a wall takes none and forty pictures, whatever way it is arranged, and not one more", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			for (const char* const Way : {"even", "first", "uneven", "row"})
			{
				FJsonDoc Wall{{"type", "wall"}, {"arrangement", Way}, {"list", FJsonDoc::array()}};
				CHECK(!Has(PieceShown(World, Wall), "<figure"));
				for (int Nth = 0; Nth < 40; ++Nth)
				{
					Wall["list"].push_back({{"art", "bike"}});
				}
				CHECK_EQ(Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Wall})), 1).Error(), std::string());
				const std::string Forty = PieceShown(World, Wall);
				size_t Count = 0;
				for (size_t At = Forty.find("<figure>"); At != std::string::npos; At = Forty.find("<figure>", At + 1))
				{
					++Count;
				}
				CHECK_EQ(Count, size_t{40});
				Wall["list"].push_back({{"art", "bike"}});
				CHECK(!Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Wall})), 1).Error().empty());
			}
		});

		Run("website pictures: every word that can be chosen for them has its rule in the stylesheet, and the first has none", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const auto Check = [&](const std::string& Start, const auto& Words)
			{
				CHECK(!Words.empty());
				for (size_t Nth = 0; Nth < Words.size(); ++Nth)
				{
					CHECK_EQ(Has(Styles, "." + Start + std::string(Words[Nth])), Nth > 0);
				}
			};
			Check("wall-", Website::WallWays);
			Check("gap-", Website::Gaps);
			Check("logo-", Website::LogoSizes);
			Check("phone-", Website::PhoneShapes);
			CHECK(Has(Styles, ".whole img{object-fit:contain}"));
			for (int64_t Beside = 1; Beside <= Website::MostBeside; ++Beside)
			{
				CHECK(Has(Styles, ".beside-" + std::to_string(Beside) + "{--beside:" + std::to_string(Beside) + "}"));
			}
		});
	}

	void SignTests()
	{
		Run("website pictures: the sign beside the name is shown whole and in a size, and the name goes only where there is a sign", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Before = World.Shared();
			const auto Brand = [&](const FJsonDoc& More)
			{
				FJsonDoc Shared = Before;
				Shared["header"] = {{"name", "Mill"}};
				Shared["header"].update(More);
				PutRaw("website", World.Site, "content", FValue(std::string_view(Shared.dump())));
				const std::string Page = Visit("/site").Body;
				const size_t Begin = Page.find("<a class=\"brand\"");
				return Page.substr(Begin, Page.find("</a>", Begin) - Begin);
			};
			const std::string Link = R"(<a class="brand" href="/site">)";
			const std::string Name = "<span>Mill</span>";
			const std::string Unseen = "<span class=\"unseen\">Mill</span>";
			CHECK_EQ(Brand(FJsonDoc::object()), Link + Name);
			CHECK_EQ(Brand({{"art", "bike"}}), Link + FrameOf("") + Name);
			CHECK_EQ(Brand({{"art", "bike"}, {"logo_size", "large"}}), Link + FrameOf("") + Name); // only one that is whole has a size
			CHECK_EQ(Brand({{"art", "bike"}, {"fit", "whole"}}), Link + FrameOf("whole") + Name);
			CHECK_EQ(Brand({{"art", "bike"}, {"fit", "whole"}, {"logo_size", "small"}}), Link + FrameOf("whole logo-small") + Name);
			CHECK_EQ(Brand({{"art", "bike"}, {"fit", "whole"}, {"logo_size", "large"}, {"logo_alone", true}}), Link + FrameOf("whole logo-large") + Unseen);
			CHECK_EQ(Brand({{"art", "bike"}, {"logo_alone", true}}), Link + FrameOf("") + Unseen);
			for (const char* const None : {"", "no such drawing", "file:gone/../"})
			{
				CHECK_EQ(Brand({{"art", None}, {"logo_alone", true}, {"fit", "whole"}}), Link + Name);
			}
		});

		Run("website pictures: the editor finds the name on the page also where the sign stands alone", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["header"]["art"] = "bike";
			Shared["header"]["logo_alone"] = true;
			CHECK(Has(World.Drawn(GoodContent(), Shared), "<span class=\"unseen\" data-label=\"name\">"));
		});
	}

	void AppsWebsitePictureTestsEach()
	{
		AddingTests();
		CutTests();
		CutRefusalTests();
		UseTests();
		WholeTests();
		WallTests();
		SignTests();
	}
} // namespace

extern const FArea AppsWebsitePictureTests;
constinit const FArea AppsWebsitePictureTests("website pictures", {}, AppsWebsitePictureTestsEach);

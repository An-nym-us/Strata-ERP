// Pictures people add to the website: who adds one, what is a picture, its address that nobody can guess, and keeping those
// that are shown somewhere.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>

#include <cstddef>
#include <set>
#include <string>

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

		// A file somebody sent, as the picture of that name.
		static FRemote Add(const Server::FHeaders& Who, const char* Name, const std::string& Bytes)
		{
			const FRemote Begun = AskAs(Who, "POST", "/api/files", {{"name", "a file"}, {"size", Bytes.size()}});
			CHECK_EQ(Begun.Status, 200);
			const std::string File = Begun.Body["id"].dump();
			CHECK_EQ(Server::Handle("POST", "/api/files/" + File + "/0", Bytes, Who).Status, 200);
			return On(Who, "website.picture", "create", {{"values", {{"name", Name}, {"picture", Begun.Body["id"]}, {"key", "my own"}}}});
		}
		[[nodiscard]] FJsonDoc Find(const FRemote& Made) const
		{
			CHECK_EQ(Made.Error(), std::string());
			return On(Writer, "website.picture", "read", {{"ids", {Made.Body["id"]}}, {"fields", {"name", "key", "picture"}}}).Body.at("records").at(0);
		}
		[[nodiscard]] FRemote Delete(const FJsonDoc& Picture) const
		{
			return On(Writer, "website.picture", "unlink", {{"ids", {Picture["id"]}}});
		}
	};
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
			CHECK_EQ(World.Delete(Picture).Status, 200); // an older version of a page does not hold it back
			CHECK_EQ(Visit(AddressOf(Picture)).Status, 404);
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

	void AppsWebsitePictureTestsEach()
	{
		AddingTests();
		UseTests();
	}
} // namespace

extern const FArea AppsWebsitePictureTests;
constinit const FArea AppsWebsitePictureTests("website pictures", {}, AppsWebsitePictureTestsEach);

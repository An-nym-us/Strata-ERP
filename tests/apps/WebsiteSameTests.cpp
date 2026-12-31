// The website while no page of it is private: what stands at each address is the same to the byte as it was before a page could be
// for some people alone. The lines below were taken down from the program as it was then, and the work on private pages never
// changes them. Whoever changes on purpose how pages look, or the stylesheet or script, takes them down anew from what fails here.
#include "WebsitePictureWorld.h"
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// An address and what is answered there: the status, how many bytes, and a print of the headers and the bytes.
	struct FKnownAnswer
	{
		std::string_view Address, Said;
	};
	constexpr auto AsBefore = std::to_array<FKnownAnswer>({
		{"/site", "200, 15348 bytes, 64a3825158f407baf0ae1351410a5f16f58300dccf01f9181f6b961b17701bc1"},
		{"/site/fr", "200, 15527 bytes, 14433c217ba0af4f95567be18dc9e6b6c06b1aed3aa45b1799398feb313a9286"},
		{"/site/rides", "200, 3662 bytes, 14f887d1e604e6d4cab03671a71c79790e2372901fa33d1f7ba9228dc36bb24a"},
		{"/site/rides/", "200, 3662 bytes, 14f887d1e604e6d4cab03671a71c79790e2372901fa33d1f7ba9228dc36bb24a"},
		{"/site/fr/rides", "200, 3652 bytes, 37a853cb23875dbf7c45c6376aceebeaff44bf5e7db4aeece7b74c85190f48e6"},
		{"/site/hidden", "200, 3516 bytes, 09a7e8ae5602a438928c56056a281ff9f6ea882f50f2f5e77f83ec3cefc147d6"},
		{"/site/tours", "301, 0 bytes, e7e1ace3e87bb6c8f0cbcb4a74359c47c307ea9c4c484f32f1d9f3381b134ff8"},
		{"/site/fr/tours", "301, 0 bytes, 880193d5ff69e6227e2b892a80fe24d8e36bd53583d03aa26a2c1172b7c49082"},
		{"/site/nothing", "404, 2603 bytes, 5307cf27bc318bf4e8afc6f5626fad9b1fc80e43a880153f34fc1dde874c19a8"},
		{"/site/fr/nothing", "404, 2679 bytes, 50063898e86e737711792364f2893d9e0742cdc0e2643d85a67cadae509f13fa"},
		{"/site/waiting", "404, 2603 bytes, 5307cf27bc318bf4e8afc6f5626fad9b1fc80e43a880153f34fc1dde874c19a8"},
		{"/site/down", "404, 2603 bytes, 5307cf27bc318bf4e8afc6f5626fad9b1fc80e43a880153f34fc1dde874c19a8"},
		{"/site/assets/nothing", "404, 2603 bytes, 5307cf27bc318bf4e8afc6f5626fad9b1fc80e43a880153f34fc1dde874c19a8"},
		{"/site/assets/picture/00000000000000000000000000000000", "404, 2603 bytes, 5307cf27bc318bf4e8afc6f5626fad9b1fc80e43a880153f34fc1dde874c19a8"},
		{"/site/assets/picture/0123456789abcdef0123456789abcdef", "200, 31 bytes, a52fc6af2d5dba77fcb812316e4328428e9d58b20a79f82195edd811de52e387"},
		{"/site/assets/site.css", "200, 46500 bytes, fdcf25def808bb36138dda24015d7cc757ea538fea33f935617871b16cdbd5dd"},
		{"/site/assets/site.js", "200, 36654 bytes, e980bc0e033bbbfb8fa3886fd32e2a50ffd497c715e10644cc047d1f9f94ab4e"},
		{"/site/sitemap.xml", "200, 316 bytes, f7c6e066c980ae0a2c6c594219be3638c2a4d280b5b857b907fb06361f1b3f45"},
		{"/robots.txt", "200, 85 bytes, e216ec2a6eb0ac3995b7873bf72ded240443739c4ddd3e9b6c391caed7fb186c"},
	});
	constexpr std::string_view RefusedForm = "404, 84 bytes, 17e4c9ae8e44b1667a8f17f36d69be92bbdc586854b5acb231fab040681bf914";

	// Texts are never compared by themselves: a page is long, and a failure prints both.
	std::string SaidOfAnswer(const Server::FReply& Answer)
	{
		std::string Whole;
		for (const auto& [Name, Value] : Answer.Headers)
		{
			Whole += Name + ": " + Value + "\n";
		}
		Whole += "\n" + Answer.Body;
		return std::format("{}, {} bytes, {}", Answer.Status, Answer.Body.size(), Core::Crypto::Sha256Hex(Whole));
	}

	// Two languages, a menu with a list in it, a page of every piece, a picture, and pages that are hidden, moved, taken down and
	// not shown yet.
	struct FWholeWebsite : FPictureWorld
	{
		FWholeWebsite() noexcept(false)
		{
			constexpr std::string_view Key = "0123456789abcdef0123456789abcdef";
			const FJsonDoc Picture = Find(Add(Writer, "The mill", Png));
			PutRaw("website_picture", Picture["id"].get<st_id>(), "key", FValue(Key));
			SetOwnAddress("https://example.com");
			FJsonDoc All = Shared();
			All["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			All["header"].update(ParseJson(R"({"label": "Write to us", "to": "/site/rides#s1"})"));
			All["menu"] = ParseJson(R"([{"id": "m1", "title": "Rides", "to": "/site/tours?from=menu"}, {"id": "m2", "title": "More", "to": "", "list": [
				{"id": "m3", "title": "Hidden", "to": "/site/hidden/"}, {"id": "m4", "title": "Outside", "to": "https://example.com/site/rides"}]}])");
			const FJsonDoc Below = PageOf(ParseJson(R"([{"type": "words", "text": [{"t": "Find us", "to": "/site/rides"}]}])"));
			All["footer"] = Below.at("sections");
			All["texts"] = ParseJson(R"({"fr": {"Rides": "Balades", "Find us": "Nous trouver"}})");
			Share(All, 0);
			FJsonDoc Every = PageOf(EveryPiece());
			Every["texts"] = ParseJson(R"({"fr": {"Our workshop": "Notre atelier"}})");
			Release(Home, Every, 0);
			FJsonDoc Ride = GoodContent();
			Ride["sections"][0]["background"] = "art:file:" + std::string(Key);
			Ride["sections"][0]["items"][3]["art"] = "file:" + std::string(Key);
			const st_id Rides = PageNamed({{"name", "Rides"}, {"path", "tours"}, {"description", "Where we go"}, {"picture", "file:" + std::string(Key)}}, Ride);
			CHECK_EQ(On(Writer, "website.page", "write", {{"ids", {Rides}}, {"values", {{"path", "rides"}}}}).Error(), std::string());
			PageNamed({{"name", "Hidden"}, {"is_unlisted", true}}, GoodContent());
			PageNamed({{"name", "Waiting"}, {"publish_at", "2199-01-01 00:00:00"}}, GoodContent());
			const st_id Down = PageNamed({{"name", "Down"}}, GoodContent());
			CHECK_EQ(On(Writer, "website.page", "call/take_down", {{"ids", {Down}}, {"args", FJsonDoc::array()}}).Error(), std::string());
		}
		FWholeWebsite(const FWholeWebsite&) = delete;
		FWholeWebsite& operator=(const FWholeWebsite&) = delete;
		FWholeWebsite(FWholeWebsite&&) = delete;
		FWholeWebsite& operator=(FWholeWebsite&&) = delete;
		~FWholeWebsite() = default;

		// A new page with these values, which holds this and was published.
		st_id PageNamed(const FJsonDoc& Values, const FJsonDoc& Content) const
		{
			const FRemote Made = On(Writer, "website.page", "create", {{"values", Values}});
			CHECK_EQ(Made.Error(), std::string());
			const st_id Page = Made.Body.at("id").get<st_id>();
			Release(Page, Content, 0);
			return Page;
		}
	};

	void AppsWebsiteSameTestsEach()
	{
		Run("website same: while no page is private, every address answers as it did before a page could be, to the byte", []
		{
			const FWholeWebsite World;
			for (const FKnownAnswer& Known : AsBefore)
			{
				const std::string Address(Known.Address);
				const std::string Said = Address + " " + std::string(Known.Said);
				CHECK_EQ(Address + " " + SaidOfAnswer(Visit(Address)), Said);
				CHECK_EQ(Address + " " + SaidOfAnswer(Visit(Address, World.Reader)), Said); // whoever asks
			}
			const FJsonDoc Form{{"path", "nothing"}, {"form", "f1"}, {"edition", "00000000"}, {"answers", FJsonDoc::array()}, {"website", ""}};
			CHECK_EQ(SaidOfAnswer(Server::Handle("POST", "/site/assets/send", Form.dump())), std::string(RefusedForm));
		});
	}
} // namespace

extern const FArea AppsWebsiteSameTests;
constinit const FArea AppsWebsiteSameTests("website same", {}, AppsWebsiteSameTestsEach);

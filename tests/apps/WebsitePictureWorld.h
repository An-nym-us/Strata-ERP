// The world of the website with pictures an editor added to it, for every test that needs some.
#pragma once

#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <string>

namespace WebsiteTests
{
	inline constexpr FFixedText Png = "\x89PNG\r\n\x1a\n and what else is in it";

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
		static FRemote Add(const Strata::Server::FHeaders& Who, const char* Name, const std::string& Bytes, const FJsonDoc& More = FJsonDoc::object())
		{
			const FRemote Begun = AskAs(Who, "POST", "/api/files", {{"name", "a file"}, {"size", Bytes.size()}});
			CHECK_EQ(Begun.Status, 200);
			const std::string File = Begun.Body["id"].dump();
			CHECK_EQ(Strata::Server::Handle("POST", "/api/files/" + File + "/0", Bytes, Who).Status, 200);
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
	inline FJsonDoc GoodCut()
	{
		return {{"x", 100}, {"y", 0}, {"w", 900}, {"h", 1000}, {"turn", 3}, {"tilt", -15}, {"mirrored", true}};
	}
	inline FJsonDoc PartOf(const FJsonDoc& Original, const FJsonDoc& Cut = GoodCut())
	{
		return {{"original_id", Original["id"]}, {"cut", Cut}};
	}

	inline std::string AddressOf(const FJsonDoc& Picture)
	{
		return "/site/assets/picture/" + Picture["key"].get<std::string>();
	}
	inline std::string PictureNamed(const FJsonDoc& Picture)
	{
		return "file:" + Picture["key"].get<std::string>();
	}
} // namespace WebsiteTests

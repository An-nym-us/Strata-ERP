// A contact's form of an app's own that is arranged in Studio, for the tests of what stays kept from people on it: what other apps
// change of it, who sees what of it then, and what the administrator is told.
#pragma once

#include "Harness.h"
#include "Strata/Base.h"
#include "StudioWorld.h"

#include <pugixml.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace StudioTests
{
	// Whoever may arrange screens, as the list of roles KeepTo takes.
	inline FStrings SystemRole()
	{
		return {"base.group_system"};
	}

	// The names a sentence about what is hidden to be safe ends with: "phone, City".
	inline std::string NamedIn(const std::string& Told)
	{
		const std::string Before = "does not see this either: ";
		const size_t From = Told.find(Before);
		return From == std::string::npos ? Told : Told.substr(From + Before.size(), Told.find(". Look whether", From) - From - Before.size());
	}

	// A contact's form of an app's own, which is the first people get, and what other apps change of it.
	struct FCardWorld : FStudioWorld
	{
		st_id Screen = 0;

		explicit FCardWorld(const std::string& Sheet = R"(<group name="top"><field name="name"/><field name="kind"/></group>
			<group string="Private"><field name="email"/><field name="phone"/></group><group string="Open"><field name="vat"/></group><field name="lang"/>)") noexcept(false)
		{
			Screen = AddOf("form", 0, "<form><sheet>" + Sheet + "</sheet></form>");
		}
		FCardWorld(const FCardWorld&) = delete;
		FCardWorld& operator=(const FCardWorld&) = delete;
		FCardWorld(FCardWorld&&) = delete;
		FCardWorld& operator=(FCardWorld&&) = delete;
		~FCardWorld() = default;

		// What somebody sees of it from top to bottom: each field by its name, all else by its words. What is there but hidden
		// counts not, nor do the smart buttons the engine adds by itself: they are in no view, and lead only to what the reader may read.
		static std::string Shown(const Strata::Server::FHeaders& Who)
		{
			const std::string Arch = ScreenOf(Who);
			pugi::xml_document Document;
			CHECK(Document.load_buffer(Arch.data(), Arch.size()));
			std::string Out;
			for (const pugi::xpath_node& One : Document.select_nodes("//sheet//*[(self::field or @string) and not(@made) and not(ancestor::field)]"))
			{
				const pugi::xml_node Node = One.node();
				const std::string Words = std::string(Node.name()) == "field" ? Node.attribute("name").value() : "[" + std::string(Node.attribute("string").value()) + "]";
				Out += Node.attribute("invisible").as_bool() ? std::string() : (Out.empty() ? "" : " ") + Words;
			}
			return Out;
		}
		[[nodiscard]] std::string Both() const
		{
			return Shown(Seller) + " / " + Shown(Ada);
		}
		void Arrange(const FJsonDoc& Changes, int64_t Based = 0) const
		{
			CHECK_EQ(Publish(Admin, Changes, Based, "", Screen), Based + 1);
		}
		static void Rewrite(st_id View, const std::string& Arch)
		{
			Rewrite(View, "arch_db", Arch);
		}
		static void Rewrite(st_id View, const char* Field, const Strata::FValue& Value)
		{
			AsSystem([&](Strata::FEnv& Env)
			{
				Strata::Base::Write(Env["ir.ui.view"].Browse({View}), Env.Vals({{Field, Value}}));
				Env.Commit();
			});
		}
	};

	// What an app's view puts at a place of another one, and several of those together.
	inline std::string AtPlace(const std::string& Place, const char* Where, const std::string& Element)
	{
		return "<xpath expr=\"" + Place + "\" position=\"" + Where + "\">" + Element + "</xpath>";
	}
	inline std::string Together(const std::string& One, const std::string& Other)
	{
		return "<data>" + One + Other + "</data>";
	}
} // namespace StudioTests

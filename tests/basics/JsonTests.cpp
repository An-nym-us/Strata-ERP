// JSON asked for what it does not have: refused in every build, a finished one too, and never read from stray memory
// (include/Strata/Json.h).
#include "Harness.h"
#include "json.hpp"

#include <server/ServerReply.h>

#include <cstddef>
#include <functional>
#include <limits>
#include <string>

namespace
{
	bool IsRefused(const std::function<void()>& Look)
	{
		try
		{
			Look();
		}
		catch (const nlohmann::json::exception&)
		{
			return true;
		}
		return false;
	}
	template <typename JsonType, typename KeyType>
	bool HasNone(const JsonType& Json, KeyType Key)
	{
		return IsRefused([&]
		{ static_cast<void>(Json[Key]); });
	}

	// What holds of JSON that sorts its names and of JSON that keeps them in order.
	template <typename JsonType>
	void CheckLookups()
	{
		const JsonType Named{{"b", 1}, {"d", nullptr}};
		CHECK(Named["b"] == 1);
		CHECK(!HasNone(Named, "d")); // there, and null
		for (const char* Missing : {"", "a", "c", "e", "B"})
		{
			CHECK(HasNone(Named, Missing));
			CHECK(HasNone(Named, std::string(Missing)));
		}
		CHECK(HasNone(JsonType::object(), "b"));
		CHECK(HasNone(Named, size_t{0})); // an object has names and no places

		for (const JsonType& NoObject : {JsonType(), JsonType::array({1}), JsonType(3), JsonType("b"), JsonType(true)})
		{
			CHECK(HasNone(NoObject, "b"));
		}

		const JsonType List = JsonType::array({"first", "last"});
		CHECK(List[0] == "first" && List[1] == "last");
		CHECK(HasNone(List, size_t{2}));
		CHECK(HasNone(List, std::numeric_limits<size_t>::max()));
		const JsonType Empty = JsonType::array();
		CHECK(HasNone(Empty, size_t{0}));
		CHECK(HasNone(JsonType("text"), size_t{0}));
		CHECK(IsRefused([&]
		{ static_cast<void>(Empty.front()); }));

		JsonType Growing = JsonType::array({1});
		Growing[2] = 3; // one that may be changed grows, as the library has it
		CHECK(Growing == JsonType::array({1, nullptr, 3}));
		auto& Items = Growing.template get_ref<typename JsonType::array_t&>(); // and its bare list does not
		Items[2] = 4;
		CHECK(Growing[2] == 4);
		CHECK(IsRefused([&]
		{ Items[3] = 5; }));
	}

	void BasicsJsonTestsEach()
	{
		Run("json: a name or a place that is not there is refused, and what is there is read", []
		{
			CheckLookups<nlohmann::json>();
			CheckLookups<nlohmann::ordered_json>();
		});

		Run("json: a text of anybody's is read as deep as was said and no deeper, and what is none is no value", []
		{
			const auto Deep = [](size_t Levels, const std::string& Within = "")
			{ return std::string(Levels, '[') + Within + std::string(Levels, ']'); };
			CHECK(Strata::ReadJson(Deep(64)).is_array());
			CHECK(Strata::ReadJson(Deep(65)).is_discarded());
			CHECK(Strata::ReadJson(Deep(1000000)).is_discarded());
			CHECK(Strata::ReadJson(Deep(2), 2).is_array() && Strata::ReadJson(Deep(3), 2).is_discarded());
			CHECK(Strata::ReadJson(R"({"a": {"b": [1]}})", 3).is_object() && Strata::ReadJson(R"({"a": {"b": [1]}})", 2).is_discarded());
			CHECK_EQ(Strata::ReadJson("[[1], [2], [3]]", 2).size(), size_t{3}); // beside each other, not within
			const std::string Brackets = R"("[[[\"[[[")";
			CHECK_EQ(Strata::ReadJson(Deep(1, Brackets), 1)[0].get<std::string>(), "[[[\"[[["); // in a text they are letters
			for (const char* const None : {"", "[", "none", "[1] 2"})
			{
				const nlohmann::json Read = Strata::ReadJson(None);
				CHECK(Read.is_discarded() && !Read.is_object() && !Read.is_array());
			}
		});

		Run("json: a request that looks up what was not sent is told that it is misshapen, and nothing of the server", []
		{
			using FSent = Strata::Server::FJson;
			const FSent Sent{{"ids", FSent::array({7})}};
			const auto Answered = [&](const auto... Keys)
			{
				return Strata::Server::AnswerOrProblem("the work", [&]
				{
					std::reference_wrapper<const FSent> Found = std::cref(Sent);
					((Found = std::cref(Found.get()[Keys])), ...);
					return Strata::Server::Reply(Found.get());
				});
			};
			CHECK_EQ(Answered("ids", size_t{0}).Body, "7");
			for (const Strata::Server::FReply& Got : {Answered("secret_name"), Answered("ids", "secret_name"), Answered("ids", size_t{1})})
			{
				CHECK_EQ(Got.Status, 400);
				CHECK_EQ(ParseJson(Got.Body.c_str())["error"]["message"].get<std::string>(), "the request is not shaped the way this action expects");
				CHECK(!Has(Got.Body, "secret_name") && !Has(Got.Body, "json"));
			}
		});
	}
} // namespace

extern const FArea BasicsJsonTests;
constinit const FArea BasicsJsonTests("json", {}, BasicsJsonTestsEach);

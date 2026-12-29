// HTTP routes an app answers itself (part of Strata/Sdk.h).
#pragma once

#include "SdkBoundary.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata
{

	// Generic app route ABI and trampoline: request/reply memory is copied into the environment,
	// public/user identity is chosen by the host, and exceptions never cross back through the C interface.
	// What a route handler is given. `Path` is the path, decoded, with a '%', '?', '#', space, control byte or DEL of its own
	// written %XX (so that undoing %XX once gives it back), then '?' and the query string when there was one: the first '?'
	// always starts the query.
	struct FRouteRequest
	{
		// One field of a form: the text typed, or a file. `FileName` has no folder in it and is empty for a text. What the
		// sender says of a file (its name, `ContentType`) may be anything: answer it only as a download.
		struct FField
		{
			std::string Name{}, Value{}, FileName{}, ContentType{};
			[[nodiscard]] bool IsFile() const noexcept
			{
				return !FileName.empty();
			}
		};

		std::string Method{}, Path{}, Body{};
		// What a form held, in the order it was sent, for a public route that takes forms (FPublicRoute::TakesForms); `Body`
		// is then empty.
		std::vector<FField> Form = {};
		// The first field of that name, or null.
		[[nodiscard]] const FField* FieldOf(std::string_view Name) const noexcept
		{
			for (const FField& Field : Form)
			{
				if (Field.Name == Name)
				{
					return &Field;
				}
			}
			return nullptr;
		}
	};

	// Where the web client always is, whatever answers "/": what a letter or a page links to.
	//   Address + ClientPage + "#/a/" + Action + "/" + Id
	inline constexpr const char* ClientPage = "/web";

	// What a public route says of itself beyond its prefix (FApp::PublicRoute):
	//   App.PublicRoute("/site/contact", FPublicRoute().TakesForms(2 << 20).AtMost(10, 3600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply) { ... });
	class FPublicRoute
	{
	public:
		// It answers "/" as well, once an administrator chose its app as the front page in Settings. The handler is then given
		// the path "/". The web client stays at ClientPage.
		FPublicRoute& AnswersFrontPage() noexcept
		{
			Flags |= uint32_t{ST_ROUTE_FRONT_PAGE};
			return *this;
		}
		// It takes what a browser sends of a <form method="post">, with enctype="multipart/form-data" files too, `MostBytes`
		// in all (10 MB at the most). Only a page of this server may send one.
		FPublicRoute& TakesForms(uint64_t MostBytes = uint64_t{64} * 1024) noexcept
		{
			Flags |= uint32_t{ST_ROUTE_FORMS};
			FormBytes = MostBytes;
			return *this;
		}
		// One sender may ask for it so often within `Seconds` (a day at the most) of their first time; then they are answered
		// 429 until that time is over and the handler is not called. Everybody of one network is one sender, and each server
		// counts by itself: what must hold over all servers is counted in the database, by FEnv::RouteSender().
		FPublicRoute& AtMost(uint32_t Requests, uint32_t Seconds) noexcept
		{
			MostRequests = Requests;
			WithinSeconds = Seconds;
			return *this;
		}

	private:
		friend class FApp;
		uint32_t Flags = 0, MostRequests = 0, WithinSeconds = 0;
		uint64_t FormBytes = 0;
	};

	// What a route handler answers. The host copies the text and headers before the handler's environment closes.
	struct FRouteReply
	{
		int Status = 404;
		std::string ContentType = "application/json";
		std::string Body{};
		std::vector<std::pair<std::string, std::string>> Headers{};
	};

	namespace Detail
	{

		template <class F>
		struct TRouteTramp
		{
			// untested: checked when compiled; a test that broke it would not build
			static_assert(IsLambdaWithoutCaptures<F>, "a route is given as a lambda without captures: [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply) { ... }. To use a named function, call it from one");
			static const char* Keep(st_env* Env, std::string_view Text, uint64_t& Length) noexcept
			{
				Length = Text.size();
				if (Text.empty())
				{
					return nullptr;
				}
				char* const Kept = static_cast<char*>(GApi->alloc(Env, Text.size()));
				if (Kept == nullptr)
				{
					Length = 0;
					return nullptr;
				}
				std::ranges::copy(Text, ListOf(Kept, Text.size()).begin());
				return Kept;
			}

			// A 500 with nothing in it: the host undoes the route's work, as for any answer of 400 or more.
			static void Fail(st_env* Env, st_route_reply* Target) noexcept
			{
				GApi->clear_error(Env); // why the host gave no memory for it
				*Target = st_route_reply{};
				Target->status = 500; // untested: the host answers 500 for a status that is none, too
			}

			// Whether `Text` was kept whole: nothing lost for want of memory.
			static bool KeptWhole(std::string_view Text, const char* Kept) noexcept
			{
				return Text.empty() || (Kept != nullptr);
			}

			// The answer, copied where the host keeps it. Where the host has no memory for a part of it, or it has more
			// headers than an app is given (64), it becomes a 500 and the route's work is undone: never a 200 that says less.
			static void Write(st_env* Env, const FRouteReply& From, st_route_reply* Target)
			{
				*Target = st_route_reply{};
				Target->status = From.Status;
				Target->content_type = Keep(Env, From.ContentType, Target->content_type_len);
				Target->body = Keep(Env, From.Body, Target->body_len);
				const size_t Count = From.Headers.size();
				auto* Headers = (Count != 0U) && Count <= 64 ? static_cast<st_route_header*>(GApi->alloc(Env, sizeof(st_route_header) * Count)) : nullptr;
				if (!KeptWhole(From.ContentType, Target->content_type) || !KeptWhole(From.Body, Target->body) || ((Count != 0U) && (Headers == nullptr)))
				{
					Fail(Env, Target);
					return;
				}
				auto Given = From.Headers.begin();
				for (st_route_header& Header : ListOf(Headers, Count))
				{
					const auto& [Name, Value] = *Given;
					Header.name = Keep(Env, Name, Header.name_len);
					Header.value = Keep(Env, Value, Header.value_len);
					if (!KeptWhole(Name, Header.name) || !KeptWhole(Value, Header.value))
					{
						Fail(Env, Target);
						return;
					}
					++Given;
				}
				Target->headers = (Count != 0U) ? Headers : nullptr;
				Target->header_count = NumberAs<uint32_t>(Count);
			}

			static std::string TextOf(const char* Text, uint64_t Length)
			{
				return (Text != nullptr) ? std::string(Text, Length) : std::string();
			}

			static void ReadForm(st_env* Env, FRouteRequest& Request)
			{
				const st_form_field* Fields = nullptr;
				uint32_t Count = 0;
				if (GApi->route_form(Env, &Fields, &Count) == 0)
				{
					throw std::bad_alloc(); // untested: only a host without memory for the list
				}
				for (const st_form_field& Field : ListOf(Fields, Count))
				{
					Request.Form.push_back({.Name = TextOf(Field.name, Field.name_len), .Value = TextOf(Field.value, Field.value_len), .FileName = TextOf(Field.file_name, Field.file_name_len), .ContentType = TextOf(Field.content_type, Field.content_type_len)});
				}
			}

			static void STRATA_CALL FunctionPointer(st_env* RawEnv, const st_route_request* RawRequest, st_route_reply* RawReply) noexcept
			{
				try
				{
					FRouteReply Reply;
					FRouteRequest Request;
					if (RawRequest != nullptr)
					{
						Request.Method = TextOf(RawRequest->method, RawRequest->method_len);
						Request.Path = TextOf(RawRequest->path, RawRequest->path_len);
						Request.Body = TextOf(RawRequest->body, RawRequest->body_len);
						ReadForm(RawEnv, Request);
					}
					F{}(FEnv(RawEnv), Request, Reply);
					Write(RawEnv, Reply, RawReply);
				}
				catch (...)
				{ // nothing is made here: memory that ran out on the way does not end the server
					static constexpr std::string_view JsonType = "application/json";
					static constexpr std::string_view JsonBody = R"({"error":{"message":"the app could not answer"}})";
					*RawReply = st_route_reply{.status = 500, .content_type = JsonType.data(), .content_type_len = JsonType.size(), .body = JsonBody.data(), .body_len = JsonBody.size(), .headers = nullptr, .header_count = 0};
				}
			}
		};

	} // namespace Detail

} // namespace Strata

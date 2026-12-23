// HTTP routes an app answers itself (part of Strata/Sdk.h).
#pragma once

#include "SdkBoundary.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace Strata
{

	// review: fable: generic app route ABI and trampoline: request/reply memory is copied into the environment,
	// public/user identity is chosen by the host, and exceptions never cross back through the C interface.
	// What a route handler is given. `Path` is the path, decoded, with a '%', '?', '#', space, control byte or DEL of its own
	// written %XX (so that undoing %XX once gives it back), then '?' and the query string when there was one: the first '?'
	// always starts the query.
	struct FRouteRequest
	{
		std::string Method, Path, Body;
	};

	// What a route handler answers. The host copies the text and headers before the handler's environment closes.
	struct FRouteReply
	{
		int Status = 404;
		std::string ContentType = "application/json";
		std::string Body;
		std::vector<std::pair<std::string, std::string>> Headers;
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
				char* Kept = static_cast<char*>(GApi->alloc(Env, Text.size()));
				if (!Kept)
				{
					Length = 0;
					return nullptr;
				}
				std::memcpy(Kept, Text.data(), Text.size());
				return Kept;
			}

			// A 500 with nothing in it: the host undoes the route's work, as for any answer of 400 or more.
			static void Fail(st_route_reply* To) noexcept
			{
				*To = st_route_reply{};
				To->status = 500; // untested: the host answers 500 for a status that is none, too
			}

			// Whether `Text` was kept whole: nothing lost for want of memory.
			static bool KeptWhole(std::string_view Text, const char* Kept) noexcept
			{
				return Text.empty() || Kept;
			}

			// The answer, copied where the host keeps it. Where the host has no memory for a part of it, or it has more
			// headers than an app is given (64), it becomes a 500 and the route's work is undone: never a 200 that says less.
			static void Write(st_env* Env, const FRouteReply& From, st_route_reply* To) noexcept
			{
				*To = st_route_reply{};
				To->status = From.Status;
				To->content_type = Keep(Env, From.ContentType, To->content_type_len);
				To->body = Keep(Env, From.Body, To->body_len);
				const size_t Count = From.Headers.size();
				auto* Headers = Count && Count <= 64 ? static_cast<st_route_header*>(GApi->alloc(Env, sizeof(st_route_header) * Count)) : nullptr;
				if (!KeptWhole(From.ContentType, To->content_type) || !KeptWhole(From.Body, To->body) || (Count && !Headers))
				{
					return Fail(To);
				}
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Headers[Index].name = Keep(Env, From.Headers[Index].first, Headers[Index].name_len);
					Headers[Index].value = Keep(Env, From.Headers[Index].second, Headers[Index].value_len);
					if (!KeptWhole(From.Headers[Index].first, Headers[Index].name) || !KeptWhole(From.Headers[Index].second, Headers[Index].value))
					{
						return Fail(To);
					}
				}
				To->headers = Count ? Headers : nullptr;
				To->header_count = static_cast<uint32_t>(Count);
			}

			static void STRATA_CALL FunctionPointer(st_env* RawEnv, const st_route_request* RawRequest, st_route_reply* RawReply) noexcept
			{
				FRouteReply Reply;
				try
				{
					FRouteRequest Request;
					if (RawRequest)
					{
						Request.Method.assign(RawRequest->method ? RawRequest->method : "", static_cast<size_t>(RawRequest->method_len));
						Request.Path.assign(RawRequest->path ? RawRequest->path : "", static_cast<size_t>(RawRequest->path_len));
						Request.Body.assign(RawRequest->body ? RawRequest->body : "", static_cast<size_t>(RawRequest->body_len));
					}
					F{}(FEnv(RawEnv), Request, Reply);
				}
				catch (...)
				{
					Reply.Status = 500;
					Reply.ContentType = "application/json";
					Reply.Body = "{\"error\":{\"message\":\"the app could not answer\"}}";
					Reply.Headers.clear();
				}
				Write(RawEnv, Reply, RawReply);
			}
		};

	} // namespace Detail

} // namespace Strata

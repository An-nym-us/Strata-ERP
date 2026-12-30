// See PretendBucket.h.
#include "PretendBucket.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "server/BucketRequest.h"
#include "worlds/PretendMail.h"

#include <basics/Crypto.h>

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkDates.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Pretend
{
	namespace
	{
		std::string Unescaped(const std::string& Text)
		{
			std::string Out;
			for (size_t At = 0; At < Text.size(); ++At)
			{
				const bool bEscaped = Text.at(At) == '%' && At + 2 < Text.size();
				Out += bEscaped ? static_cast<char>(std::stoi(Text.substr(At + 1, 2), nullptr, 16)) : Text.at(At);
				At += bEscaped ? 2 : 0;
			}
			return Out;
		}

		int64_t Now() noexcept
		{
			return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		}
	} // namespace

	FBucketHouse::FBucketHouse(bool bTls) noexcept(false)
	{
		Listener = std::make_unique<FListener>(bTls, [this](FTalk& Talk)
		{ Serve(Talk); });
	}

	Strata::Server::FBucketPlace FBucketHouse::Place() const
	{
		Strata::Server::FBucketPlace Out;
		Out.Address = "http://" + Listener->Address + ":" + std::to_string(Listener->Port);
		Out.Region = "here";
		Out.Bucket = "the-bucket";
		Out.AccessKey = "who";
		Out.SecretKey = "what nobody else knows";
		return Out;
	}

	std::map<std::string, FBucketHouse::FKept> FBucketHouse::All() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Objects;
	}

	void FBucketHouse::Set(const std::string& Name, const FKept& Object)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Objects[Name] = Object;
	}

	void FBucketHouse::Forget(const std::string& Name)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Objects.erase(Name);
	}

	std::vector<std::string> FBucketHouse::Asked() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Requests;
	}

	int FBucketHouse::Unsigned() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return WrongSignatures;
	}

	// Signed with the right key over what has come: the headers it says it signed, the address, and the sum of the bytes.
	bool FBucketHouse::IsSigned(const FAsked& Request) const
	{
		const auto Held = [&Request](const char* Name)
		{
			const auto Found = Request.Headers.find(Name);
			return Found == Request.Headers.end() ? std::string() : Found->second;
		};
		const std::string Said = Held("authorization");
		const std::string Start = "SignedHeaders=";
		const size_t Begin = std::min(Said.find(Start), Said.size() - std::min(Said.size(), Start.size())) + Start.size();
		std::map<std::string, std::string> Signed;
		for (const std::string& Name : Strata::Core::Split(Said.substr(std::min(Begin, Said.size()), Said.find(',', Begin) - Begin), ';'))
		{
			Signed[Name] = Held(Name.c_str());
		}
		Strata::Server::FBucketRequest Again;
		Again.Method = Request.Method;
		Again.Query = Request.Query;
		Again.Body = Request.Body;
		const std::string Path = "/the-bucket" + (Request.Object.empty() ? "" : "/" + Request.Object);
		const bool bCopySigned = !Request.Headers.contains("x-amz-copy-source") || Signed.contains("x-amz-copy-source"); // else another object could be named
		return bCopySigned && Signed.contains("host") && Signed.contains("x-amz-content-sha256") && Signed["x-amz-content-sha256"] == Strata::Core::Crypto::Sha256Hex(Request.Body) &&
		       Said == Strata::Server::SignBucketRequest(Place(), Again, Path, Signed, Held("x-amz-date"));
	}

	FBucketHouse::FSaid FBucketHouse::List(const std::map<std::string, std::string>& Query) const
	{
		const std::string Beginning = Query.at("prefix");
		const std::string After = Query.contains("continuation-token") ? Query.at("continuation-token").substr(6) : "";
		std::string Out;
		std::string Last;
		size_t Count = 0;
		bool bMore = false;
		for (auto One = Objects.upper_bound(After); One != Objects.end(); ++One)
		{
			if (!One->first.starts_with(Beginning))
			{
				continue;
			}
			if (Count == MostListed)
			{
				bMore = true;
				break;
			}
			++Count;
			Last = One->first;
			std::string Written = Strata::FDatetimeValue{One->second.Written * 1000000}.ToString(); // "2026-12-31 23:59:59"
			Written.at(10) = 'T';
			Out += "<Contents><Key>" + One->first + "</Key><LastModified>" + Written + ".000Z</LastModified><Size>" +
			       std::to_string(One->second.Bytes.size()) + "</Size></Contents>";
		}
		// The word to go on with holds letters that have to be escaped, as Amazon's do.
		Out += bMore ? "<IsTruncated>true</IsTruncated><NextContinuationToken>on+/=*" + Last + "</NextContinuationToken>" : "<IsTruncated>false</IsTruncated>";
		return {.Status = "200 OK", .Body = R"(<?xml version="1.0" encoding="UTF-8"?><ListBucketResult xmlns="http://s3.amazonaws.com/doc/2006-03-01/">)" + Out + "</ListBucketResult>"};
	}

	// An object's bytes, or the part that was asked for.
	FBucketHouse::FSaid FBucketHouse::Give(const FAsked& Request) const
	{
		const auto Found = Objects.find(Request.Object);
		if (Found == Objects.end())
		{
			return {.Status = "404 Not Found", .Body = "<Error><Code>NoSuchKey</Code></Error>"};
		}
		const std::string& Bytes = Found->second.Bytes;
		if (!Request.Headers.contains("range"))
		{
			return {.Status = "200 OK", .Body = Bytes};
		}
		if (bGivesAll)
		{
			return {.Status = "206 Partial Content", .Body = Bytes};
		}
		const std::string Range = Request.Headers.at("range"); // "bytes=5-9"
		const size_t First = std::stoull(Range.substr(6));
		const size_t Upto = std::stoull(Range.substr(Range.find('-') + 1));
		return First < Bytes.size() || bNothingIsPart ? FSaid{.Status = "206 Partial Content", .Body = Bytes.substr(std::min(First, Bytes.size()), Upto - First + 1)} : FSaid{.Status = "416 Range Not Satisfiable", .Body = "<Error><Code>InvalidRange</Code></Error>"};
	}

	// A copy inside the store, of the object it names as Amazon does: "/bucket/name", escaped.
	FBucketHouse::FSaid FBucketHouse::Copy(const FAsked& Request)
	{
		const std::string Source = Unescaped(Request.Headers.at("x-amz-copy-source"));
		const std::string Start = "/the-bucket/";
		const auto Found = Source.starts_with(Start) ? Objects.find(Source.substr(Start.size())) : Objects.end();
		if (Found == Objects.end())
		{
			return {.Status = "404 Not Found", .Body = "<Error><Code>NoSuchKey</Code></Error>"};
		}
		if (CopyErrorsInside > 0)
		{
			--CopyErrorsInside;
			return {.Status = "200 OK", .Body = "<Error><Code>InternalError</Code></Error>"};
		}
		const std::string Bytes = Found->second.Bytes;
		Objects[Request.Object] = {.Bytes = Bytes, .Written = Now()};
		return {.Status = "200 OK", .Body = "<CopyObjectResult><ETag>\"copied\"</ETag></CopyObjectResult>"};
	}

	FBucketHouse::FSaid FBucketHouse::Answer(const FAsked& Request)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Requests.push_back(Request.Method + " " + Request.Object);
		if (!IsSigned(Request))
		{
			++WrongSignatures;
			return {.Status = "403 Forbidden", .Body = "<Error><Code>SignatureDoesNotMatch</Code></Error>"};
		}
		if (BusyTimes > 0)
		{
			static constexpr std::array<const char*, 3> Says = {{"500 Internal Server Error", "429 Too Many Requests", "503 Slow Down"}};
			return {.Status = Says.at(Strata::NumberAs<size_t>(--BusyTimes) % Says.size()), .Body = ""};
		}
		if ((Refuses != 0) && (RefusedMethod.empty() || RefusedMethod == Request.Method))
		{
			return {.Status = std::to_string(Refuses) + " No", .Body = ""};
		}
		if (Request.Object.empty())
		{
			return List(Request.Query);
		}
		if (Request.Method == "PUT" && Request.Headers.contains("x-amz-copy-source"))
		{
			return Copy(Request);
		}
		if (Request.Method == "PUT")
		{
			if (!bIgnoresConditions && Request.Headers.contains("if-none-match") && Objects.contains(Request.Object))
			{
				return {.Status = "412 Precondition Failed", .Body = ""};
			}
			Objects[Request.Object] = {.Bytes = Request.Body, .Written = Now()};
			return {.Status = "200 OK", .Body = ""};
		}
		if (Request.Method == "DELETE")
		{
			Objects.erase(Request.Object);
			return {.Status = "204 No Content", .Body = ""};
		}
		return Give(Request);
	}

	void FBucketHouse::Serve(FTalk& Talk)
	{
		std::string First;
		if (!Talk.ReadLine(First))
		{
			return;
		}
		FAsked Request;
		for (std::string Line; Talk.ReadLine(Line) && !Line.empty();)
		{
			const std::string Name = Strata::Ascii::Lower(Line.substr(0, Line.find(": ")));
			Request.Headers[Name] = Line.substr(std::min(Line.size(), Name.size() + 2));
		}
		const std::vector<std::string> Parts = Strata::Core::Split(First, ' ');
		const std::string& Path = Parts.at(1);
		const std::string Start = "/the-bucket";
		const size_t Question = std::min(Path.find('?'), Path.size());
		Request.Method = Parts.at(0);
		Request.Object = Question > Start.size() ? Path.substr(Start.size() + 1, Question - Start.size() - 1) : "";
		if (Path.find_first_of("/+*", Question) != std::string::npos)
		{ // Amazon signs the escaped text: what is not escaped is signed otherwise there
			Talk.Write("HTTP/1.1 400 Not Escaped\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
			return;
		}
		for (const std::string& One : Question < Path.size() ? Strata::Core::Split(Path.substr(Question + 1), '&') : std::vector<std::string>())
		{
			Request.Query[Unescaped(One.substr(0, One.find('=')))] = Unescaped(One.substr(One.find('=') + 1));
		}
		if (Request.Headers.contains("content-length"))
		{
			Request.Body = Talk.ReadBytes(std::stoul(Request.Headers["content-length"]));
		}
		const FSaid Said = Answer(Request);
		if (HangUpTimes > 0)
		{
			--HangUpTimes;
			return;
		}
		Talk.Write("HTTP/1.1 " + Said.Status + "\r\nContent-Length: " + std::to_string(Said.Body.size()) + "\r\nConnection: close\r\n\r\n" + (Request.Method == "HEAD" ? "" : Said.Body));
	}

} // namespace Pretend

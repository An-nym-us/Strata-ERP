// See BucketRequest.h.
#include "wire/HttpLibrary.h"

#include "Strata/Sdk.h"
#include "server/BucketRequest.h"
#include "server/CheckedClient.h"
#include "server/KeptConnections.h"

#include "basics/Crypto.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <iostream>
#include <pugixml.hpp>
#include <thread>

namespace Strata::Server
{
	namespace Crypto = Core::Crypto;

	namespace
	{

		constexpr size_t MostBucketAnswer = size_t{72} << 20U; // the largest letter's file, asked for at once, and some room
		constexpr int Tries = 3;

		// A name or a value as it stands in an address: all but letters, digits and - _ . ~ as %XX. Amazon signs the escaped text,
		// and httplib's own leaves five more letters as they are.
		std::string Escaped(const std::string& Text)
		{
			std::string Out;
			for (const char Letter : Text)
			{
				const auto Byte = NumberCutTo<unsigned char>(Letter);
				const bool bPlain = (std::isalnum(Byte) != 0) || Strata::HasPart(std::string_view("-_.~"), Letter);
				Out += bPlain ? std::string(1, Letter) : std::format("%{:02X}", Byte);
			}
			return Out;
		}

		// The values behind an address, in the order of their names, as both the address and the signature have them.
		std::string QueryText(const std::map<std::string, std::string>& Query)
		{
			std::string Out;
			for (const auto& [Name, Value] : Query)
			{
				Out += (Out.empty() ? "" : "&") + Escaped(Name) + "=" + Escaped(Value);
			}
			return Out;
		}

		// The host an address names, with its port when it says one: "127.0.0.1:9000".
		std::string HostOf(const std::string& Address)
		{
			return Address.substr(Address.find("//") + 2);
		}

		std::string Now()
		{
			std::string Out = Strata::FDatetimeValue{Strata::Now().Micros / 1000000 * 1000000}.ToString(); // "2026-12-31 23:59:59"
			std::erase_if(Out, [](char Letter) noexcept
			{ return Letter == '-' || Letter == ':'; });
			std::ranges::replace(Out, ' ', 'T');
			return Out + "Z";
		}

		// "2009-10-12T17:50:30.000Z" as seconds since 1970; 0 when it is none, which is older than anything looked for.
		int64_t MomentOf(const std::string& Text)
		{
			Strata::FDatetimeValue Moment;
			return Text.ends_with('Z') && Strata::FDatetimeValue::Parse(std::string_view(Text).substr(0, Text.size() - 1), Moment) ? Moment.Micros / 1000000 : 0;
		}

	} // namespace

	std::string WhyNoBucketAddress(const std::string& Address)
	{
		const bool bEncrypted = Address.starts_with("https://");
		if (!bEncrypted && !Address.starts_with("http://"))
		{
			return "s3_endpoint is an address that begins with https://, such as https://s3.eu-central-1.amazonaws.com";
		}
		const std::string Host = HostOf(Address);
		if (Host.empty() || Host.find_first_of("/?#@ \t\r\n") != std::string::npos)
		{
			return "s3_endpoint is only a computer's name and perhaps a port: the bucket goes into s3_bucket";
		}
		const std::string Name = Host.substr(0, Host.rfind(':') == std::string::npos ? Host.size() : Host.rfind(':'));
		if (!bEncrypted && Name != "127.0.0.1" && Name != "localhost" && Name != "[::1]")
		{
			return "s3_endpoint has to begin with https://: only a store on this computer is asked without encryption";
		}
		return "";
	}

	std::string WhyNoBucketName(const std::string& Name)
	{
		const bool bPlain = std::ranges::all_of(Name, [](char Letter) noexcept
		{ return Ascii::IsSmallLetter(Letter) || Ascii::IsDigit(Letter) || Letter == '-' || Letter == '.'; });
		return bPlain && Name.size() >= 3 && Name.size() <= 63 ? "" : "s3_bucket is 3 to 63 small letters, digits, - and .";
	}

	std::string SignBucketRequest(const FBucketPlace& Place, const FBucketRequest& Request, const std::string& Path, const std::map<std::string, std::string>& Headers, const std::string& Moment)
	{
		std::string Lines;
		std::string Names;
		for (const auto& [Name, Value] : Headers)
		{
			Lines.append(Name).append(":").append(Value).append("\n");
			Names += (Names.empty() ? "" : ";") + Name;
		}
		const std::string Whole = Request.Method + "\n" + Path + "\n" + QueryText(Request.Query) + "\n" + Lines + "\n" + Names + "\n" + Crypto::Sha256Hex(Request.Body);
		const std::string Day = Moment.substr(0, 8);
		const std::string Scope = Day + "/" + Place.Region + "/s3/aws4_request";
		const std::string ForDay = Crypto::SealBytes("AWS4" + Place.SecretKey, Day);
		const std::string Key = Crypto::SealBytes(Crypto::SealBytes(Crypto::SealBytes(ForDay, Place.Region), "s3"), "aws4_request");
		return "AWS4-HMAC-SHA256 Credential=" + Place.AccessKey + "/" + Scope + ",SignedHeaders=" + Names +
		       ",Signature=" + Crypto::Sealed(Key, "AWS4-HMAC-SHA256\n" + Moment + "\n" + Scope + "\n" + Crypto::Sha256Hex(Whole));
	}

	FBucketList ReadBucketList(const std::string& Xml)
	{
		pugi::xml_document Document;
		// fuzzed: BucketList
		if (!Document.load_buffer(Xml.data(), Xml.size()) || std::string_view(Document.document_element().name()) != "ListBucketResult")
		{
			throw FError("the file store answered with something that is no list");
		}
		FBucketList Out;
		for (const pugi::xml_node& One : Document.document_element().children("Contents"))
		{
			Out.Objects.push_back({.Name = One.child_value("Key"), .Size = One.child("Size").text().as_ullong(), .Written = MomentOf(One.child_value("LastModified"))});
		}
		if (std::string_view(Document.document_element().child_value("IsTruncated")) == "true")
		{
			Out.More = Document.document_element().child_value("NextContinuationToken");
		}
		return Out;
	}

	FBucket::FBucket(FBucketPlace InPlace)
		: Place(std::move(InPlace)), Connections(std::make_unique<FKeptConnections>([Address = Place.Address, Certificates = Place.Certificates]
	{
		auto Out = std::make_unique<httplib::Client>(Address);
		Out->set_path_encode(false);                           // it is escaped already, the way it is signed
		Out->set_keep_alive(true);                             // untested: without it, each request takes longer
		Out->set_connection_timeout(std::chrono::seconds(10)); // untested: one that is not there is waited for longer
		Out->set_read_timeout(std::chrono::seconds(60));       // untested: one that does not answer is waited for longer
		Out->set_write_timeout(std::chrono::seconds(60));      // untested: as above
		Out->set_payload_max_length(MostBucketAnswer);         // untested: only what was asked for comes; this is for a store gone wrong
		CheckServersOf(*Out, Certificates);
		return Out;
	}))
	{
	}

	FBucket::~FBucket() = default;

	FBucketAnswer FBucket::Ask(const FBucketRequest& Request) const
	{
		const std::string Path = "/" + Place.Bucket + (Request.Object.empty() ? "" : "/" + Request.Object);
		const std::string Address = Path + (Request.Query.empty() ? "" : "?" + QueryText(Request.Query));
		std::string Trouble;
		for (int Failed = 0; Failed < Tries; ++Failed)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(200) * Failed); // untested: a busy store is given a moment
			std::map<std::string, std::string> Signed = Request.Headers;
			const std::string Moment = Now();
			Signed["host"] = HostOf(Place.Address);
			Signed["x-amz-date"] = Moment;
			Signed["x-amz-content-sha256"] = Crypto::Sha256Hex(Request.Body);
			httplib::Request Sent;
			Sent.method = Request.Method;
			Sent.path = Address;
			Sent.headers = httplib::Headers(Signed.begin(), Signed.end());
			Sent.headers.emplace("Authorization", SignBucketRequest(Place, Request, Path, Signed, Moment));
			Sent.body = Request.Body;
			std::unique_ptr<httplib::Client> Connection = Connections->TakeOne();
			const httplib::Result Answer = Connection->send(Sent);
			if (Answer && (Answer->status < 500 || Answer->status == 507) && Answer->status != 429) // 507: it is full, and stays so
			{
				Connections->GiveBack(std::move(Connection)); // untested: as where they are taken
				return {.Status = Answer->status, .Body = Answer->body};
			}
			Trouble = Answer ? "it answered " + std::to_string(Answer->status) : httplib::to_string(Answer.error()); // untested: it is for the log
		}
		std::cerr << Core::PlainText("strata: the file store " + Place.Address + " could not be asked: " + Trouble, Core::EReader::Log) << "\n";
		throw FError("The file store does not answer.");
	}

	FBucketList FBucket::List(const std::string& Beginning, const std::string& More) const
	{
		FBucketRequest Request;
		Request.Query = {{"list-type", "2"}, {"prefix", Beginning}};
		if (!More.empty())
		{
			Request.Query["continuation-token"] = More;
		}
		const FBucketAnswer Answer = Ask(Request);
		if (Answer.Status != 200)
		{
			throw FError("the file store refuses to list its files: it answered " + std::to_string(Answer.Status));
		}
		return ReadBucketList(Answer.Body);
	}

	FBucketAnswer FBucket::Copy(const std::string& From, const std::string& To) const
	{
		std::string Source = "/" + Place.Bucket;
		for (const std::string& Part : Core::Split(From, '/'))
		{
			Source += "/" + Escaped(Part); // untested (always so): the names of pieces hold nothing that is escaped
		}
		FBucketRequest Request;
		Request.Method = "PUT";
		Request.Object = To;
		Request.Headers["x-amz-copy-source"] = Source; // signed with the rest
		FBucketAnswer Answer = Ask(Request);
		if (Answer.Status == 200 && !Strata::HasPart(Answer.Body, "<CopyObjectResult"))
		{
			Answer.Status = 500; // it failed after the answer had begun: what it says then is an error
		}
		return Answer;
	}

} // namespace Strata::Server

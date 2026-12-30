// Asking an object store (Amazon S3, or any that speaks as it does) over HTTPS: one request at a time, each
// signed as Amazon lays down (Signature Version 4). The sums are OpenSSL's, the connection is cpp-httplib's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{

	// Where the bucket is and who asks: s3_... in strata.conf.
	struct FBucketPlace
	{
		std::string Address{}; // "https://s3.eu-central-1.amazonaws.com", "http://127.0.0.1:9000"
		std::string Region = "us-east-1", Bucket{}, AccessKey{}, SecretKey{};
		std::string Certificates{}; // a PEM file with who signed the store's certificate, when the system does not know them
	};

	// One request. Names and values are as they are meant: they are escaped for the address where it is made.
	struct FBucketRequest
	{
		std::string Method = "GET", Object = {}; // the object's name; empty: the bucket itself
		std::map<std::string, std::string> Query = {};
		std::map<std::string, std::string> Headers = {}; // in small letters; signed with the rest
		std::string_view Body = {};
	};

	struct FBucketAnswer
	{
		int Status = 0;
		std::string Body;
	};

	// An object as the bucket lists it.
	struct FBucketObject
	{
		std::string Name;
		uint64_t Size = 0;
		int64_t Written = 0; // seconds since 1970
	};
	struct FBucketList
	{
		std::vector<FBucketObject> Objects{};
		std::string More{}; // what to ask with for those that follow; empty: these are the last
	};

	// What an address in the settings is refused for; empty when it can be used. What is not encrypted is only for a store on
	// this computer.
	std::string WhyNoBucketAddress(const std::string& Address);
	// The same for a bucket's name: it stands in the address as it is.
	std::string WhyNoBucketName(const std::string& Name);
	// The header "Authorization" of a request sent at `Moment` ("20130524T000000Z"), to `Host`. `Headers` are all that are
	// signed, the host and the moment among them.
	std::string SignBucketRequest(const FBucketPlace& Place, const FBucketRequest& Request, const std::string& Path, const std::map<std::string, std::string>& Headers, const std::string& Moment);
	// A list of objects as the store writes it (ListObjectsV2). Throws an FError when it is none.
	FBucketList ReadBucketList(const std::string& Xml);

	// Asks the store, again when it is busy or does not answer: everything asked of it can be asked twice. Its connections are
	// kept for the next request. Throws an FError when no answer comes.
	class FKeptConnections;

	class FBucket
	{
	public:
		explicit FBucket(FBucketPlace InPlace);
		~FBucket();
		FBucket(const FBucket&) = delete;
		FBucket& operator=(const FBucket&) = delete;
		FBucket(FBucket&&) = delete;
		FBucket& operator=(FBucket&&) = delete;

		[[nodiscard]] FBucketAnswer Ask(const FBucketRequest& Request) const;
		// The objects whose names begin so, in the order of their names; from `More` of a list on.
		[[nodiscard]] FBucketList List(const std::string& Beginning, const std::string& More) const;
		// Copies an object to another name in the bucket, its bytes never passing here (CopyObject). The status is 200 only when
		// the store says it copied: Amazon may answer 200 and put an error inside.
		FBucketAnswer Copy(const std::string& From, const std::string& To) const;
		[[nodiscard]] const std::string& Name() const noexcept
		{
			return Place.Bucket;
		}

	private:
		FBucketPlace Place;
		std::unique_ptr<FKeptConnections> Connections;
	};

} // namespace Strata::Server

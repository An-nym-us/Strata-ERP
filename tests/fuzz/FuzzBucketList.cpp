// Fuzz target: what an object store answers when it is asked which files it keeps (BucketRequest.cpp). Whatever it says is
// read as a list or refused.
#include "Fuzz.h"

#include <string>

#include <server/BucketRequest.h>

STRATA_FUZZ_TARGET(BucketList)
{
	const Strata::Server::FBucketList List = Strata::Server::ReadBucketList(std::string(Input));
	Strata::Fuzz::Expect(List.Objects.size() <= Input.size(), "a list holds more objects than it has letters");
}

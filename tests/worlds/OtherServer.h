// What another server of the same database leaves in it when it changed its classes, for tests of a server that has older ones.
#pragma once

#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "storage/Store.h"

#include <cstdint>
#include <string>

// Another server changed the classes: the number it gave them, with the digest it notes beside it ("": none, as one of a build
// before the digests). In memory there is no other way in than this server's own.
inline int64_t ChangeClassesElsewhere(const std::string& Digest = {})
{
	Strata::Core::IStore& Other = Strata::Core::TheRuntime().OwningDatabase().Connections.LiveSchema();
	Other.Begin();
	const int64_t Number = Other.NewClassesNumber(Digest);
	Other.Commit();
	return Number;
}

// The number of the classes this server works with.
inline int64_t ClassesNumberHere()
{
	return Strata::Core::TheRuntime().OwningDatabase().ModelRegistry->NumberInDatabase();
}

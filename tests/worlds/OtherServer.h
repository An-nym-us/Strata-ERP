// What another server of the same database leaves in it when it changed its classes, for tests of a server that has older ones.
#pragma once

#include "Harness.h"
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

// All that says which classes the database has: its columns, the notes of the fields, the apps and the number.
inline std::string WhatIsStored()
{
	Strata::Core::IStore& Store = Strata::Core::TheRuntime().OwningDatabase().Connections.LiveSchema();
	std::string Out = std::to_string(Store.ClassesNumberNow());
	for (const std::string& App : Sorted(Store.LoadApps()))
	{
		Out += " " + App;
	}
	for (const auto& [Table, Columns] : Store.ColumnSorts())
	{
		if (Table.starts_with("strata_"))
		{
			continue; // the store's own (its servers, when the classes were tried to be changed): in memory one is listed once it has a row
		}
		for (const auto& [Column, Sort] : Columns)
		{
			Out += "\n" + Table + "." + Column;
		}
	}
	for (const Strata::Core::FFieldNote& Note : Store.LoadFieldNotes())
	{
		Out += "\n" + Note.Table + "." + Note.Column + " of " + Note.App + (Note.bGone ? ", gone" : "");
	}
	return Out;
}

// The number of the classes this server works with.
inline int64_t ClassesNumberHere()
{
	return Strata::Core::TheRuntime().OwningDatabase().ModelRegistry->NumberInDatabase();
}

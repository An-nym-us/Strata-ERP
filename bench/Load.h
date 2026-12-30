// What the benchmarks on PostgreSQL share: opening a schema of their own there, and filling a model with rows.
#pragma once

#include <Strata/Host.h>
#include <Strata/Model.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

// A name for the schema a run works in: the prefix and the second it began.
inline std::string SchemaOfThisRun(const std::string& Prefix)
{
	return Prefix + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

// Opens the schema in the database of `Settings` with these apps, and installs the one wanted with those it needs. Says why
// when it cannot.
inline bool OpenWithApps(const std::string& Settings, const std::string& Schema, const std::vector<st_entry_fn>& Apps, const std::string& Wanted)
{
	std::string ErrorText;
	bool bOk = true;
	for (st_entry_fn Entry : Apps)
	{
		bOk = bOk && Strata::Host::RegisterStatic(Entry, ErrorText);
	}
	bOk = bOk && Strata::Host::Open("postgres[" + Schema + "]:" + Settings, ErrorText) && Strata::Host::Install({Wanted}, ErrorText);
	if (!bOk)
	{
		std::cout << "could not start: " << ErrorText << "\n";
	}
	return bOk;
}

// Measures, and closes the database after it. Gives what the program ends with: 1 when it had to stop, which is said.
template <class F>
int MeasureAndClose(const F& Measure)
{
	try
	{
		Measure();
	}
	catch (const std::exception& Problem)
	{
		std::cout << "stopped: " << Problem.what() << "\n";
		return 1;
	}
	std::string ErrorText;
	Strata::Host::Close(ErrorText);
	return 0;
}

// Makes the records numbered From up to Rows, 10,000 to a call. Each call has an environment and a
// transaction of its own: an environment keeps what it has made until it goes away.
// ValuesOf(Chunk, Number) gives the values of record Number.
template <class F>
void LoadInChunks(const char* Model, int64_t From, int64_t Rows, const F& ValuesOf)
{
	for (int64_t Done = From; Done < Rows;)
	{
		const int64_t Count = std::min<int64_t>(10000, Rows - Done);
		auto ChunkHandle = Strata::Host::NewEnv();
		const Strata::FEnv Chunk(ChunkHandle.get());
		std::vector<Strata::FVals> Many;
		Many.reserve(Strata::NumberAs<size_t>(Count));
		for (int64_t Index = 0; Index < Count; ++Index)
		{
			Many.push_back(ValuesOf(Chunk, Done + Index));
		}
		Chunk[Model].CreateMany(Many);
		Chunk.Commit();
		Done += Count;
	}
}

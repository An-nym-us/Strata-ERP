// Which of the library's five classes an error is caught as: asked by an app and by the host, each with classes of its own.
#pragma once

#include <Strata/Sdk.h>

#include <string>

// The kind (st_error_kind) of what the work throws, and its words: "3 no such place". Empty when it throws nothing.
template <class WorkType>
std::string Caught(const WorkType& Work)
{
	const auto Said = [](uint32_t Kind, const Strata::FError& Error)
	{ return std::to_string(Kind) + " " + Error.what(); };
	try
	{
		Work();
		return {};
	}
	catch (const Strata::FAccessError& Error)
	{
		return Said(ST_ERROR_ACCESS, Error);
	}
	catch (const Strata::FValidationError& Error)
	{
		return Said(ST_ERROR_INVALID, Error);
	}
	catch (const Strata::FMissingError& Error)
	{
		return Said(ST_ERROR_MISSING, Error);
	}
	catch (const Strata::FFault& Error)
	{
		return Said(ST_ERROR_FAULT, Error);
	}
	catch (const Strata::FError& Error)
	{
		return Said(ST_ERROR_REFUSAL, Error);
	}
}

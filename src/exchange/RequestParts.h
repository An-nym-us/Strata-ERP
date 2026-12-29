// What a request to the exchange says, read one by one with a refusal in words, and how a file is answered.
#pragma once

#include "exchange/Exchange.h"
#include "exchange/Sheets.h"

#include <initializer_list>

namespace Strata::Server::Exchange
{

	// The request is not put together as it should be.
	[[noreturn]] void RefuseImport(const std::string& What);
	std::string TextOf(const FJson& In, const char* Key, const char* Otherwise);
	bool FlagOf(const FJson& In, const char* Key);
	// One of a few words; the first is what nothing said means.
	std::string OneOf(const FJson& In, const char* Key, std::initializer_list<const char*> Words);
	const FJson& ListOf(const FJson& In, const char* Key, const char* What);
	// Refuses more values than one file may have (Sheets::MostWritten), before they are made.
	void RequireFewLines(size_t Lines, size_t Width);
	// Writes a file of this format, "xlsx" or "csv", for so many rows.
	std::unique_ptr<Core::Sheets::ISheetWriter> WriterOf(const std::string& Name, size_t Rows, const std::string& Format);
	// A file a client can save: {"name", "data" (base64)}, counted before it is made.
	FJson FileJson(const std::string& Name, std::string_view Bytes);

} // namespace Strata::Server::Exchange

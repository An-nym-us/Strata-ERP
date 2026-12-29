// Files over the remote interface: /api/files.
#pragma once
#include "server/ServerRequest.h"

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	// Below this path a request's body is the bytes of a file, not JSON.
	inline constexpr std::string_view FilesPath = "/api/files/";

	// Adding a file piece by piece, and reading it.
	FReply AnswerFiles(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body, const FHeaders& In);

	// A file as a value of a record: {"id", "name", "kind", "size", "small"}.
	FJson FileJson(const FRequest& ClientRequest, st_id Id);
	// Refuses a record that is to be given a file which is not there, or which who asks may not see: in the same words, so that
	// nobody learns of a file by naming it (496). Whether it is theirs to give is asked when the record is saved
	// (Core::SettleFiles).
	void RequireFilesSeen(const FRequest& ClientRequest, const std::vector<st_id>& Ids);
	// Refuses (429) a file of `Size` bytes more to someone who holds as many not yet saved on a record as the settings let
	// them, or a quarter of what all files of the database may take (files_most_mb), and (503) any file where the server keeps none.
	void RefuseTooManyUnsaved(const FRequest& ClientRequest, int64_t Size);
	// The name it keeps meanwhile (FEnv::LockKey), so that one at a time is counted: a person's, or everybody's together (0),
	// as in a public demo.
	std::string UnsavedFilesKey(st_id Whose);
	// Refuses (507) `Bytes` more where the files of the database may not have them.
	void RequireRoomFor(const FRequest& ClientRequest, uint64_t Bytes);
	// The name (FEnv::LockKey) kept from the count until the file is there, where all files have a limit: of two begun at the
	// same moment that do not fit together one is refused, and not every piece of both.
	inline constexpr const char* FileRoomKey = "room for files";
} // namespace Strata::Server

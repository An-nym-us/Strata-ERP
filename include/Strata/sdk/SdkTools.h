// Small generic tools the host offers apps (part of Strata/Sdk.h).
#pragma once

#include "SdkEnv.h"

#include <string>
#include <string_view>

namespace Strata
{

	// Generic digest hook exposed to apps; it returns only a SHA-256 hex digest of caller bytes,
	// and the thread-local result is copied immediately by this wrapper.
	// SHA-256 of the text as 64 lower-case hexadecimal characters. Stable across servers and processes.
	inline std::string Sha256Hex(std::string_view Text)
	{
		const st_str Digest = GApi->sha256_hex(Text.data(), Text.size());
		return (Digest.ptr != nullptr) && (Digest.len != 0U) ? std::string(Digest.ptr, Digest.len) : std::string();
	}

} // namespace Strata

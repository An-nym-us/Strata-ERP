// Crash reports for Sentry, the pure part: reading a server's address, putting one crash into an envelope, keeping
// it as JSON and reading that back, and scrubbing personal data from the words before they leave. Nothing here sends.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Strata::Crashes
{
	// One frame of a crash: the module it was in, the offset of the instruction in that module, and the name of
	// the function when it is known.
	struct FCrashFrame
	{
		std::string Module{};
		uint64_t Offset = 0;
		std::string Function{};
	};

	// One crash, as much as is kept of it: what happened, when, in which build and system, and the stack with the
	// innermost frame first. It holds no host name, login, address, request, SQL or database name.
	struct FCrashReport
	{
		std::string Id{}; // 32 small hexadecimal digits
		int64_t When = 0; // seconds since 1 January 1970
		std::string Type{}, Message{}, Release{}, System{};
		std::vector<FCrashFrame> Frames{}; // innermost first
	};

	// Where a Sentry server or one that speaks its protocol is: the parts of the address it was given.
	struct FSentryPlace
	{
		std::string Scheme{}, Host{};
		int Port = 0;
		std::string Path{}, PublicKey{}, Project{};
	};

	// Reads the address of a Sentry server, https://<key>@<host>[:port][/path]/<project>. Throws an FError saying
	// what is wrong with anything else, and never repeats the key in its message.
	FSentryPlace ReadSentryAddress(const std::string& Dsn);

	// The path to which the envelope of this place is posted.
	std::string EnvelopePath(const FSentryPlace& Place);

	// The value of the X-Sentry-Auth header of this place: protocol version 7, client strata/1.0, the public key.
	std::string SentryAuthorization(const FSentryPlace& Place);

	// The envelope that carries one crash: one event, native, fatal, with its frames from the outermost to the
	// innermost. The message and the type are without personal data, only the file name of a module is sent, and a
	// function name only when it holds letters, digits and a little punctuation.
	std::string EnvelopeOf(const FCrashReport& Report);

	// What is left of an error's words before they go to a server outside: words are separated by single spaces; the
	// first word with a quote, bracket, operator, path or address mark, or a byte above 0x7F, becomes one ellipsis and
	// ends the text; a word with a host, IP address or file name (a dot or colon between letters or digits), three
	// digits or more, or 20 letters and digits or more becomes an ellipsis, keeping a trailing . : , ;. At most 300
	// characters; text that is not valid UTF-8 becomes one ellipsis.
	std::string WithoutPersonalData(std::string Text);

	// The crash report as JSON, to be kept in a file until the next start of the server.
	std::string ReportAsText(const FCrashReport& Report);

	// The crash report kept in such a file. Throws an FError when the text is damaged, not exactly of that shape,
	// more than 1 MB, has more than 200 frames, an id that is not 32 hex digits or a text over 2,000 bytes.
	FCrashReport ReportFromText(const std::string& Text);
} // namespace Strata::Crashes

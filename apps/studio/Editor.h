// The editor's own page: its files are built from editor/ (EditorFiles.cmake) and travel inside the app.
#pragma once

#include <Strata/Sdk.h>

#include <string_view>

namespace Studio
{
	// One file of an editor as the build packed it.
	struct FPackedFile
	{
		std::string_view Name; // "index.html", "assets/index-1a2b.js"
		std::string_view Type; // "text/html; charset=utf-8"
		std::string_view Bytes;
	};

	// Answers a request for a file of an editor packed into an app and served under `Prefix` ("/studio"): the prefix alone is
	// index.html. The files say nothing about anybody's data, so whoever asks may have them; what they show is asked
	// for by the person's own browser, with the person's own rights.
	inline void AnswerFile(Strata::TListView<const FPackedFile> Files, std::string_view Prefix, const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply)
	{
		std::string_view Name = std::string_view(Request.Path).substr(0, Request.Path.find('?'));
		Name.remove_prefix(std::min(Name.size(), Prefix.size()));
		while (Name.starts_with('/'))
		{
			Name.remove_prefix(1);
		}
		Name = Name.empty() ? std::string_view("index.html") : Name;
		for (const FPackedFile& File : Files) // the answer is a 404 until one is found
		{
			if (File.Name == Name)
			{
				Reply.Status = 200;
				Reply.ContentType = File.Type;
				Reply.Body = File.Bytes;
				// Files under assets/ are named after what is in them, and may be kept for good.
				Reply.Headers = {{"Cache-Control", Name.starts_with("assets/") ? "public, max-age=31536000, immutable" : "no-cache"},
				                 {"Content-Security-Policy", "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; "
				                                             "object-src 'none'; base-uri 'none'; form-action 'self'; frame-src 'self'; frame-ancestors 'none'"},
				                 {"X-Frame-Options", "DENY"}};
				return;
			}
		}
		Reply.ContentType = "text/plain; charset=utf-8";
		Reply.Body = Files.empty() ? "This Strata was built without Studio's editor: build it with Node.js and the client's packages there." : "There is no such file.";
	}
} // namespace Studio

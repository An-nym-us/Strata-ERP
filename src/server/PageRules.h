// What a browser may do with a page of this server: the rules the web client's pages are sent with, and those of a page an
// app answers, which may ask for less and never for more than a fixed list.
#pragma once
#include "Strata/Server.h"

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	// What a browser may do with the client's pages: run only the scripts that came from this
	// server (so text that reached a screen can never run as code), load nothing from elsewhere,
	// send what it reads to nowhere else, and never show the pages inside another site's frame. Frames show only this
	// server's pages and the PDFs a page made itself (blob:): Chrome counts blob: as no 'self', and the Print Station
	// prints from such a frame (problem 354).
	inline constexpr const char* UsualPageRules = "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; "
												  "connect-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'; "
												  "frame-src 'self' blob:";

	// The Content-Security-Policy that is sent when an app asks for `Asked`: of each part it names, the sources that are on the
	// list (PageRules.cpp), and 'none' where nothing is left; 'sandbox'; and the parts no page of this server goes without. What was
	// asked and is not on the list goes to `NotTaken`, as "script-src https://elsewhere.example".
	std::string PageRulesFrom(std::string_view Asked, std::vector<std::string>& NotTaken);

	// Puts the rules on a page an app answers: those it asked for as far as they are on the list, else the usual ones. It is
	// shown in no frame, or in this server's own pages when it asks for that, and tells other sites nothing of its address.
	void RulePage(FReply& Reply);
} // namespace Strata::Server

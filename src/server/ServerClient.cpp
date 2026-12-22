// Asking a server something over the network, for tests and small tools (Request, in Strata/Server.h).
#include "server/HttpLibrary.h"

#include "Strata/Server.h"

namespace Strata::Server
{

	FReply Request(const std::string& Address, int Port, const std::string& Method, const std::string& Path, const std::string& Body,
	               const FHeaders& Headers, const std::string& ContentType, const std::string& Trusted)
	{
		FReply Out;
		httplib::Client Client((Trusted.empty() ? "http://" : "https://") + (Address.find(':') == std::string::npos ? Address : "[" + Address + "]") + ":" + std::to_string(Port));
		// untested (always so): there is nothing to read in an empty text
		if (!Trusted.empty())
		{
			Client.load_ca_cert_store(Trusted.data(), Trusted.size());
		}
		if (Address.ends_with(".localhost")) // this computer by any such name (RFC 6761), which not every system looks up
		{
			Client.set_direct_hostname_addr_map({{Address, "127.0.0.1"}});
		}
		Client.set_connection_timeout(5, 0); // untested: only a server that does not answer at all waits this long, and the usual is longer
		Client.set_read_timeout(600, 0);     // untested: only a busy computer needs it: PostgreSQL may take minutes to write what a removed database waits for
		httplib::Headers Sent;
		for (const auto& [Key, Value] : Headers)
		{
			Sent.emplace(Key, Value);
		}
		const httplib::Result Result = Method == "GET"       ? Client.Get(Path, Sent)
		                               : Method == "HEAD"    ? Client.Head(Path, Sent)
		                               : Method == "OPTIONS" ? Client.Options(Path, Sent)
		                                                     : Client.Post(Path, Sent, Body, ContentType);
		if (!Result)
		{
			Out.Status = 0;
			Out.Body = httplib::to_string(Result.error());
			return Out;
		}
		Out.Status = Result->status;
		Out.Body = Result->body;
		for (const auto& [Key, Value] : Result->headers)
		{
			Out.Headers.emplace_back(Key, Value);
		}
		return Out;
	}

} // namespace Strata::Server

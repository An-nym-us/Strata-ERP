// Files as people send and open them, over the server's own address: adding one, whole or piece by piece, and what is answered.
#pragma once

#include "LoginWorld.h"

#include <string>

// What a request about a file is answered: its status, and for a file its bytes.
struct FGot
{
	int Status;
	std::string Body;
	Strata::Server::FReply Reply;
};

inline FGot Get(const Strata::Server::FHeaders& Who, st_id Id, const std::string& What = "content", const Strata::Server::FHeaders& More = {})
{
	Strata::Server::FHeaders Sent = Who;
	Sent.insert(Sent.end(), More.begin(), More.end());
	Strata::Server::FReply const Reply = Strata::Server::Handle("GET", "/api/files/" + std::to_string(Id) + "/" + What, "", Sent);
	const std::string Bytes = Reply.Read ? Reply.Read(0, Strata::NumberAs<size_t>(Reply.Size)) : Reply.Body;
	return {.Status = Reply.Status, .Body = Bytes, .Reply = Reply};
}

inline int Send(const Strata::Server::FHeaders& Who, st_id Id, const std::string& Place, const std::string& Bytes)
{
	return Strata::Server::Handle("POST", "/api/files/" + std::to_string(Id) + "/" + Place, Bytes, Who).Status;
}

inline FRemote Begin(const Strata::Server::FHeaders& Who, const std::string& Name, size_t Size)
{
	return AskAs(Who, "POST", "/api/files", {{"name", Name}, {"size", Size}});
}
// Adds a whole file and gives its id.
inline st_id Add(const Strata::Server::FHeaders& Who, const std::string& Bytes, const std::string& Name = "plan.txt")
{
	const st_id Id = Begin(Who, Name, Bytes.size()).Body.at("id");
	CHECK_EQ(Bytes.empty() ? 200 : Send(Who, Id, "0", Bytes), 200);
	return Id;
}

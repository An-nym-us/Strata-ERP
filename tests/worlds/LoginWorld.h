// The world the login, wire, settings and company tests start from: the sale app, users of each kind
// with a password, an order of two salespeople each, and a clock of the tests' own.
#pragma once

#include "Harness.h"
#include "basics/WithoutThrowing.h"
#include "login/ApiKeys.h"
#include "login/LoginSlowdown.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "records/Files.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

inline const char* const SalPw = "sal's own password";
inline const char* const NiaPw = "nia's own password";
inline const char* const EvaPw = "eva's own password";
inline const char* const AdminPw = "a good new password";

// Runs `Body` as the system, in an environment of its own.
inline void AsSystem(const std::function<void(Strata::FEnv&)>& Body)
{
	auto Handle = Strata::Host::NewEnv();
	Strata::FEnv Env(Handle.get());
	Body(Env);
}
// The notices for the operator of this kind, as "<times>: <notice>".
inline FStrings NoticesOf(const char* Kind)
{
	FStrings Out;
	AsSystem([&](Strata::FEnv& Env)
	{
		for (const Strata::FRecordset&& Notice : Strata::Base::Search(Env["ir.notice"], Strata::FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = Kind}}.OrderBy("id")))
		{
			Out.push_back(std::to_string(Notice.Get("times").AsInt()) + ": " + std::string(Notice.Get("name").AsStr()));
		}
	});
	return Out;
}

// Puts a value into a table past every check, as another program, or a database brought from
// elsewhere, could have.
inline void PutRaw(const char* Table, st_id Id, const char* Column, const Strata::FValue& Value)
{
	AsSystem([&](Strata::FEnv& Env)
	{
		Strata::Core::Owner(Env.Raw())->Store().Update(Table, {Id}, {{Column, Strata::Core::FVal::From(Value.Raw)}});
		Env.Commit();
	});
}
// Empties these columns of these rows and takes away what is noted of them: to an upgrade they are columns just made.
inline void AsJustMade(const char* Table, const std::vector<st_id>& Rows, const FStrings& Columns)
{
	AsSystem([&](Strata::FEnv& Env)
	{
		Strata::Core::IStore& Store = Strata::Core::Owner(Env.Raw())->Store();
		for (const std::string& Column : Columns)
		{
			Store.Update(Table, Rows, {{Column, Strata::Core::FVal()}});
		}
		std::vector<Strata::Core::FFieldNote> Notes = Store.LoadFieldNotes();
		std::erase_if(Notes, [&](const Strata::Core::FFieldNote& Note)
		{ return Note.Table == Table && std::ranges::find(Columns, Note.Column) != Columns.end(); });
		Store.KeepFieldNotes(Notes);
		Env.Commit();
	});
}
// The headers of a request that carries this session's token.
inline Strata::Server::FHeaders With(const std::string& Token)
{
	return Strata::Server::FHeaders{{"Cookie", "session_id=" + Token}};
}
// The token such headers carry.
inline std::string TokenOf(const Strata::Server::FHeaders& Who)
{
	return Who.empty() ? std::string() : Who.at(0).second.substr(Who.at(0).second.find('=') + 1);
}
// The answer to a login.
inline Strata::Server::FReply In(const std::string& Login, const std::string& Password, const Strata::Server::FHeaders& Headers = {})
{
	return AskToLogIn(Login, Password, Headers);
}
// Asks for an action on a model as someone.
inline FRemote On(const Strata::Server::FHeaders& Who, const std::string& Model, const std::string& Action, const FJsonDoc& Body = FJsonDoc::object())
{
	return AskAs(Who, "POST", "/api/models/" + Model + "/" + Action, Body);
}

// What was answered about one record, status and words, with its number, as "(7)", put as "(N)": what is told of a hidden record and of
// one that is not there is compared so.
inline std::string SaidOf(const FRemote& Answer, st_id Record)
{
	const std::string Number = "(" + std::to_string(Record) + ")";
	std::string Said = Answer.Body.dump();
	for (size_t At = 0; (At = Said.find(Number, At)) != std::string::npos;)
	{
		Said.replace(At, Number.size(), "(N)");
	}
	return std::to_string(Answer.Status) + " " + Said;
}

// Files are kept, in a folder of the test's own, for as long as this is there.
struct FKeptFiles
{
	const std::filesystem::path Folder = std::filesystem::temp_directory_path() / ("strata-files-" + Strata::Core::Crypto::Hex(Strata::Core::Crypto::RandomBytes(8)));
	FKeptFiles() noexcept(false)
	{
		Strata::Core::SetFileStore(Strata::Core::OpenFolderStore(Folder.string()));
	}
	~FKeptFiles()
	{
		Strata::Core::WithoutThrowing("ending the store of files", []
		{ Strata::Core::SetFileStore(nullptr); });
		Strata::Core::WithoutThrowing("deleting the folder of files", [this]
		{
			std::error_code Ignored;
			std::filesystem::remove_all(Folder, Ignored);
		});
	}
	// How many files the store holds.
	[[nodiscard]] int Count() const
	{
		int Out = 0;
		for (const auto& One : std::filesystem::recursive_directory_iterator(Folder))
		{
			Out += static_cast<int>(One.is_regular_file());
		}
		return Out;
	}
	FKeptFiles(const FKeptFiles&) = delete;
	FKeptFiles(FKeptFiles&&) = delete;
	FKeptFiles& operator=(const FKeptFiles&) = delete;
	FKeptFiles& operator=(FKeptFiles&&) = delete;
};

// Made new at the start of each test. The administrator has AdminPw, unless the test asks for the
// database as it is first made (admin/admin, to be changed).
struct FLoginWorld
{
	st_id Sal = 0, Sam = 0, Nia = 0, Eva = 0;             // a salesperson with a password, one without, no role, manages users
	st_id Own = 0, Other = 0, OwnLine = 0, OtherLine = 0; // sal's order and sam's, with a line each
	st_id Partner = 0, Company = 0;
	double Time = 1000;          // the slowdown's clock is the tests': a wait is noted and passes at once
	std::vector<double> Waits{}; // what it made callers wait
	std::mutex ClockMutex{};     // some tests log in on several threads

	explicit FLoginWorld(bool bAdminKnown = true, const FStrings& Apps = {"sale", "thide"}) noexcept(false)
	{
		Strata::Server::GRequestSeconds = 3600; // no request of a test is stopped because the computer is busy; one that is about that sets its own
		Strata::Core::EndServersIdleAfter(0);   // nor is a transaction that counts a wrong password
		Begin(Apps);
		OwnClock();
		AsSystem([&](Strata::FEnv& Env)
		{
			Company = Env.Ref("base.main_company").Id();
			const st_id Salesman = Env.Ref("sale.group_sale_salesman").Id();
			const auto User = [&](const char* Login, const std::vector<st_id>& Roles, const char* Password)
			{
				return Strata::Base::Create(Env["res.users"], Env.Vals({{"name", Login},
				                                                        {"login", Login},
				                                                        {"password", Password ? Strata::FValue(std::string_view(Password)) : Strata::FValue()},
				                                                        {"group_ids", Strata::FValue::Ids(Roles)},
				                                                        {"company_id", Strata::FValue::Ref(Company)},
				                                                        {"company_ids", Strata::FValue::Ids({Company})}}))
				    .Id();
			};
			Sal = User("sal", {Salesman}, SalPw);
			Sam = User("sam", {Salesman}, nullptr);
			Nia = User("nia", {}, NiaPw);
			Eva = User("eva", {Env.Ref("base.group_erp_manager").Id()}, EvaPw);
			Partner = Strata::Base::Create(Env["res.partner"], Env.Vals({{"name", "Customer"}})).Id();
			const auto Order = [&](const char* Name, st_id Whose, double Price, st_id& Line)
			{
				const st_id Id = Strata::Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", Strata::FValue::Ref(Partner)}, {"user_id", Strata::FValue::Ref(Whose)}, {"company_id", Strata::FValue::Ref(Company)}})).Id();
				Line = Strata::Base::Create(Env["sale.order.line"], Env.Vals({{"name", "line"}, {"order_id", Strata::FValue::Ref(Id)}, {"price", Price}})).Id();
				return Id;
			};
			Own = Order("O-own", Sal, 10.0, OwnLine);
			Other = Order("O-other", Sam, 777.25, OtherLine);
			if (bAdminKnown)
			{
				Strata::Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"password", AdminPw}, {"must_change_password", false}}));
			}
			Env.Commit();
		});
	}
	// Gives a user the role that imports records (base.group_allow_import), beside the roles they hold.
	static void GiveImportRole(st_id User)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			const st_id Role = Env.Ref("base.group_allow_import").Id();
			Strata::Base::Write(Env["res.users"].Browse({User}), Env.Vals({{"group_ids", Strata::FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
	}
	FLoginWorld(const FLoginWorld&) = delete;
	FLoginWorld(FLoginWorld&&) = delete;
	FLoginWorld& operator=(const FLoginWorld&) = delete;
	FLoginWorld& operator=(FLoginWorld&&) = delete;
	~FLoginWorld()
	{
		Strata::Core::WithoutThrowing("giving the slowdown its clock back", []
		{ Strata::Core::Auth::Slowdown().SetClock(nullptr, nullptr); });
	}
	// Forgets the waits so far and who made them.
	void OwnClock()
	{
		Waits.clear();
		Strata::Core::Auth::Slowdown().SetClock([this]
		{
			std::scoped_lock<std::mutex> const Lock(ClockMutex);
			return Time;
		}, [this](double Wait)
		{
			std::scoped_lock<std::mutex> const Lock(ClockMutex);
			Waits.push_back(Wait);
			Time += Wait;
		});
	}
};

// How many of these keys wrong passwords are kept for, as they are written before they are hashed: "login\n...", "network\n...".
inline size_t WrongKeptFor(const FStrings& Plain)
{
	std::vector<Strata::Core::FWrongKey> Keys;
	for (const std::string& One : Plain)
	{
		Keys.push_back({.Key = Strata::Core::Crypto::Sha256Hex(One)});
	}
	size_t Out = 0;
	AsSystem([&](Strata::FEnv& Env)
	{
		for (const Strata::Core::FWrongKept& One : Strata::Core::Owner(Env.Raw())->Store().LoadWrongPasswords(Keys))
		{
			Out += static_cast<size_t>(One.Wrong > 0);
		}
	});
	return Out;
}
// How many of these networks and sites wrong passwords are kept for. A request of the tests comes from "", unless it says an address.
inline size_t SlowedNetworks(const FStrings& Networks)
{
	FStrings Plain;
	for (const std::string& One : Networks)
	{
		Plain.push_back("network\n" + One);
	}
	return WrongKeptFor(Plain);
}
// How many logins, browsers and people wrong passwords are kept for: all that is kept but for these networks and sites.
inline size_t SlowedKeys(const FStrings& Networks = {""})
{
	int64_t All = 0;
	AsSystem([&](Strata::FEnv& Env)
	{ All = Strata::Core::Owner(Env.Raw())->Store().Count("strata_wrong_password", {}); });
	return Strata::NumberAs<size_t>(All) - SlowedNetworks(Networks);
}

// The user the administrator logs in as.
inline st_id Administrator()
{
	st_id Id = 0;
	AsSystem([&](Strata::FEnv& Env)
	{ Id = Env.Ref("base.user_admin").Id(); });
	return Id;
}

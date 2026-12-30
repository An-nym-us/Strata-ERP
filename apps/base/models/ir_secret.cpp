// What the model ir.secret does (ir_secret.h): seals and opens a secret with the key of src/basics/Secrets.cpp.
#include "Strata/Base.h"
#include "Strata/Model.h"

#include "basics/Secrets.h"
#include <base/models/ir_config_parameter.h>
#include <base/models/ir_notice.h>
#include <base/models/ir_secret.h>

#include <iostream>
#include <string>

namespace Strata
{

	namespace
	{
		// Under this key of ir.config_parameter the database keeps a name of its key, which tells nobody the key.
		constexpr const char* KeyCheck = "secrets.key_check";

		// Whether the database was sealed with this server's key. The first key seen is the one that counts from then on.
		// review: the first start with a new key, two servers with different ones, and whether to refuse, not only log, sealing with a wrong key
		bool IsKeyOfDatabase(const FEnv& Env)
		{
			const std::string Ours = Core::NameByKey("the key of a database", "strata");
			const auto Parameters = Cast<FIrConfigParameter>(Env.Sudo()["ir.config_parameter"]);
			std::string Kept = Parameters.GetParam(KeyCheck, "");
			if (Kept.empty())
			{ // two servers that come first at the same moment: the second waits here, and finds what the first left
				Env.LockKey(KeyCheck);
				Kept = Parameters.GetParam(KeyCheck, "");
			}
			if (Kept.empty())
			{
				Parameters.SetParam(KeyCheck, Ours);
			}
			return Kept.empty() || Kept == Ours;
		}

		void SayKeyDiffers()
		{
			std::cerr << "strata: this server's secrets.key is not the one this database was sealed with: what other servers of it sealed does not open here, nor there what this one seals. "
						 "Stop this server, copy secrets.key from the first server of the database into its folder of secrets (--secrets, secrets_dir), and start it again. "
						 "If that file is lost for good, type the passwords again and delete the system parameter "
					  << KeyCheck << "\n";
		}
	} // namespace

	std::string_view FIrSecret::Seal_Implementation(std::string_view Purpose, std::string_view Text)
	{
		const std::string Sealed = Core::SealSecret(Purpose, Text);
		if (!IsKeyOfDatabase(Env()))
		{
			SayKeyDiffers();
		}
		return Env().Hold(Sealed);
	}

	bool FIrSecret::CheckKey_Implementation()
	{
		const bool bKey = Core::HasSecretsKey();
		const bool bSealed = !Cast<FIrConfigParameter>(Env().Sudo()["ir.config_parameter"]).GetParam(KeyCheck, "").empty();
		if (bKey ? IsKeyOfDatabase(Env()) : !bSealed)
		{
			return true;
		}
		SayKeyDiffers();
		if (Base::Search(Env().Sudo()["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = KeyCheck}}.Limit(1)).IsEmpty())
		{
			Base::NoteForOperator(Env(), "server", KeyCheck, NSLOCTEXT("Base", "NoticeOtherSecretsKey", "A server of this database has another secrets.key than the one the database was sealed with, or none: the passwords of mailboxes, the codes of phones and the certificate one of them kept do not open on the other. Copy secrets.key from the first server into the folder of secrets of every other one, and start them again (README.md, \"Several servers\").").ToString());
		}
		return false;
	}

	std::string_view FIrSecret::Open_Implementation(std::string_view Purpose, std::string_view Sealed)
	{
		return Env().Hold(Core::OpenSecret(Purpose, Sealed));
	}

	bool FIrSecret::HasKey_Implementation()
	{
		return Core::HasSecretsKey();
	}

} // namespace Strata

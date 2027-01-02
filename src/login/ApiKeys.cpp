// Strata: API keys: making, listing and revoking them, and whose one is.
#include "login/ApiKeys.h"
#include "Strata/Base.h"
#include "login/Auth.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Strata/BaseModels.h>

namespace Strata::Core::Auth
{
	FWho ByKey(std::string_view Key)
	{
		FSystem const SystemLogin;
		const FRecordset Rows = Base::Search(SystemLogin.Env["res.users.apikeys"], FDomain{{.Field = "index", .OperatorCode = ST_EQ, .Value = Key.substr(0, 8)}});
		const std::string Hash = Crypto::Sha256Hex(Key);
		const int64_t At = FDatetimeValue::Now().Micros;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset One = Rows[Index];
			const std::string Kept(One.Get("key").AsStr());
			bool bReplace = false;
			// A key made here is long and random: its SHA-256 is kept. A key an Odoo database
			// brought is kept the way Odoo kept it.
			const bool bSame = Kept.starts_with("$sha256$") ? Crypto::SameSecret(std::string_view(Kept).substr(8), Hash) : Crypto::CheckPassword(Key, Kept, bReplace);
			if (!bSame)
			{
				continue;
			}
			const FValue Expires = One.Get("expiration_date");
			const FRecordset User = One.Related("user_id");
			// untested (<= as <): to the microsecond
			const bool bOver = !Expires.IsNull() && Expires.AsDatetime().Micros <= At;
			if (bOver || User.Id() == 1 || !User.Get("active").AsBool() || User.Get("must_change_password").AsBool())
			{
				return {};
			}
			return FWho{.Uid = User.Id(), .bMustChange = false, .bMustSetUp = false, .bKey = true, .bNoted = false, .bJustSaved = false, .Companies = {}};
		}
		return {};
	}

	FKey NewKey(const FAsker& By, std::string_view Password, std::string_view Name, int64_t Expires)
	{
		FKey Out;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& Env, const FRecordset&)
		{
			// 20 random bytes, as Odoo's keys: long enough that its plain SHA-256 cannot be guessed
			// back, so checking a key at every request stays cheap.
			Out.Key = Crypto::Hex(Crypto::RandomBytes(20));
			Out.Id = MakeKeyRow(Env, "res.users.apikeys", Env.Vals({{"name", Name}, {"user_id", FValue::Ref(By.Uid)}, {"index", std::string_view(Out.Key).substr(0, 8)}, {"key", "$sha256$" + Crypto::Sha256Hex(Out.Key)}, {"expiration_date", Expires ? FValue(FDatetimeValue{Expires}) : FValue()}}))
			             .Id();
			Note(Env, By.Uid, "key_made", By.Uid);
			Env.Commit();
		});
		return Out;
	}

	std::vector<FKey> Keys(st_id Uid)
	{
		FSystem const SystemLogin;
		const FRecordset Rows = Base::Search(SystemLogin.Env["res.users.apikeys"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.OrderBy("id"));
		std::vector<FKey> Out;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset One = Rows[Index];
			FKey Key;
			Key.Id = One.Id();
			Key.Name = std::string(One.Get("name").AsStr());
			Key.Created = One.Get("create_date").IsNull() ? 0 : One.Get("create_date").AsDatetime().Micros;
			Key.Expires = One.Get("expiration_date").IsNull() ? 0 : One.Get("expiration_date").AsDatetime().Micros;
			Out.push_back(std::move(Key));
		}
		return Out;
	}

	bool RevokeKey(st_id Uid, st_id KeyId, bool bAny)
	{
		FSystem const SystemLogin;
		const FRecordset Key = SystemLogin.Env["res.users.apikeys"].Browse({KeyId}).Exists();
		if (Key.IsEmpty() || !MayTakeFrom(SystemLogin.Env, Uid, Key.Related("user_id").Id(), bAny))
		{
			return false;
		}
		Note(SystemLogin.Env, Key.Related("user_id").Id(), "key_revoked", Uid);
		Base::Unlink(Key);
		SystemLogin.Env.Commit();
		return true;
	}
} // namespace Strata::Core::Auth

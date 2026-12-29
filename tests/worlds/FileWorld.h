// The files of the database a test has open, looked at from below: its settings that say where they are, the key of each
// one's bytes, and what servers do with them by the hour and by the day.
#pragma once

#include "LoginWorld.h"

#include <base/models/ir_attachment.h>
#include <base/models/ir_config_parameter.h>

#include "access/Access.h"
#include "records/FilePlace.h"

#include <chrono>
#include <functional>
#include <map>
#include <string>

inline std::string SettingOf(const char* Key)
{
	std::string Out;
	AsSystem([&](Strata::FEnv& Env)
	{ Out = Strata::Cast<Strata::FIrConfigParameter>(Env["ir.config_parameter"]).GetParam(Key, ""); });
	return Out;
}

// All the database says of where its files are. Given back later, it is the database as a copy of it has it.
using FPlaceRows = std::map<std::string, std::string>;
inline FPlaceRows PlaceRows()
{
	FPlaceRows Out;
	for (const char* Key : {"database.uuid", "database.files_before", "database.files_home", "database.files_place", "database.files_claim", "database.files_swept", "database.files_apart", "database.files_folder_claim", "database.files_folder_told"})
	{
		Out[Key] = SettingOf(Key);
	}
	return Out;
}
inline void GivePlaceRows(const FPlaceRows& Rows)
{
	AsSystem([&](Strata::FEnv& Env)
	{
		const Strata::Core::FKeepingHostSettings AsTheHost; // nobody else writes them
		for (const auto& [Key, Value] : Rows)
		{
			Strata::Cast<Strata::FIrConfigParameter>(Env["ir.config_parameter"]).SetParam(Key, Value);
		}
		Env.Commit();
	});
}

// The place a copy took for itself is its own for so long already: from two hours on it brings its files there.
inline void HasHadItsPlace(std::chrono::seconds Long)
{
	Strata::Core::FPlaceClaim Claim = Strata::Core::FPlaceClaim::Read(SettingOf("database.files_claim"));
	Claim.Taken = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch() - Long).count();
	GivePlaceRows({{"database.files_claim", Claim.Text()}});
}

inline std::string KeyOf(st_id File)
{
	std::string Out;
	AsSystem([&](Strata::FEnv& Env)
	{ Out = std::string(Env["ir.attachment"].Browse({File}).Get("store_key").AsStr()); });
	return Out;
}

// The daily clean-up, and what every server does by the hour.
inline void ClearDaily()
{
	AsSystem([](Strata::FEnv& Env)
	{
		Env["ir.attachment"].CallDynamic("_cron_clear");
		Env.Commit();
	});
}
inline void LookAfterFiles()
{
	Strata::Core::FFileRounds().LookAfterFiles([](const std::function<void()>& Work)
	{
		Work();
		return true;
	});
}

// What the operator was told about files, each notice with its text.
inline FStrings FileNotices()
{
	FStrings Out;
	AsSystem([&](Strata::FEnv& Env)
	{ Out = NamesOf(Strata::Base::Search(Env["ir.notice"], Strata::FDomain{{.Field = "key", .OperatorCode = ST_EQ_LIKE, .Value = "files %"}})); });
	return Out;
}

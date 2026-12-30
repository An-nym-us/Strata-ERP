// The windows of records an entry of a menu or a button opens: which there are, for whom, and copies of them with a condition of
// their own, which Studio makes and writes anew from the app's.
#pragma once

#include "Documents.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	inline constexpr std::string_view WindowModel = "ir.actions.act_window";

	// The text a field of a record holds.
	inline std::string TextIn(const Strata::FRecordset& Record, std::string_view Field)
	{
		return std::string(Record.Get(Field).AsStr());
	}

	// In all that follows, `System` and the windows are under Sudo.

	// Whether this can name a record for WindowCalled and the like: the name its app gave it ("sale.action_orders"), which it has
	// again when the app is back, or its number.
	bool IsReference(const FDocument& Name);
	// The record of this model such a name leads to, none where it is gone.
	Strata::FRecordset RecordCalled(const Strata::FEnv& System, std::string_view Model, const FDocument& Name);
	inline Strata::FRecordset WindowCalled(const Strata::FEnv& System, const FDocument& Name)
	{
		return RecordCalled(System, WindowModel, Name);
	}

	// The same list or dictionary with one thing more at its end, where it holds beside the others; empty where the text is
	// something else, which nothing can be put into. `Empty`: the two brackets, what a text of nothing stands for.
	std::string WithMore(std::string_view Written, std::string_view Empty, const std::string& More);

	// These records and all below them, by the field in which each names the one it is under, also those switched off.
	Strata::FRecordset WithAllBelow(const Strata::FRecordset& Records, std::string_view Above);

	// The number of what an entry of a menu opens, 0 where that is not of this model (WindowModel, or another kind of action).
	int64_t NumberOpened(const Strata::FRecordset& Menu, std::string_view Model);

	// Whether a window is about all records it can find, and not about one that is open when it is.
	bool IsOfNoRecord(const Strata::FRecordset& Window);

	// Whether whoever `Env` works for may read records of a model; one that went with its app is nobody's.
	bool MayRead(const Strata::FEnv& Env, const std::string& Model);

	// Whether a window is there for whoever `Env` works for: they may read what it opens, and its condition names nothing that is
	// kept from them. Asked wherever a window is named to somebody or taken from them. No for none. Under Sudo: whether what it
	// opens is there.
	bool IsWindowFor(const Strata::FEnv& Env, const Strata::FRecordset& Window);

	// A window of that name like this one, with this condition and these starting values.
	Strata::FVals WindowLike(const Strata::FRecordset& Window, const std::string& Name, const std::string& Domain, const std::string& Context);

	// Writes these values where one of the fields has another one.
	void WriteWhatDiffers(const Strata::FRecordset& Record, const Strata::FVals& Wanted, std::span<const std::string_view> Fields);

	// The same for a record of Studio's making, which is made where there is none (`Record` is empty then). Gives its number.
	st_id KeepRecord(const Strata::FRecordset& Record, const Strata::FVals& Wanted, std::span<const std::string_view> Fields);

	// The same for a menu or a screen, which is kept to these roles as well. `Roles`: in the order of their numbers.
	st_id KeepWithRoles(const Strata::FRecordset& Record, const Strata::FVals& Wanted, std::span<const std::string_view> Fields, const std::vector<st_id>& Roles);

	// Writes a copy where it is not as wanted, and makes it where it is not there. `Number`: what it had, 0 for a new one; it
	// keeps it as long as it is there. Gives its number.
	int64_t KeepWindow(const Strata::FEnv& System, int64_t Number, const Strata::FVals& Wanted);

	// The copies these rows (of studio.button or studio.entry) keep the numbers of, as far as they are there: they go with the app
	// of their model.
	Strata::FRecordset CopiesOf(const Strata::FRecordset& Rows);

	// A window somebody can choose, and the name its app gave it, empty where it has none.
	struct FOpenable
	{
		Strata::FRecordset Window;
		std::string Key;
	};
	// Those in the menus that are there for whoever `Env` works for. The copies Studio made for entries are not among them: they go
	// and come with their entry.
	std::vector<FOpenable> OpenableWindows(const Strata::FEnv& Env);

	// The models such windows open, of those `Env` may read: also where the window itself is not there for them, as a model is no
	// secret whose window has a condition that is one.
	std::set<std::string> ModelsInMenus(const Strata::FEnv& Env);

	// The names apps gave the records of a model, by their numbers; those of an odd spelling, which no reference takes, are left out.
	std::map<st_id, std::string> KeysOf(const Strata::FEnv& System, std::string_view Model);
} // namespace Studio

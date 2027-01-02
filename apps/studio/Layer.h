// The view of Studio's own that holds what was arranged on a screen: putting it on and taking it off, trying it without keeping
// anything, and which views the engine comes to only after it.
#pragma once

#include <Strata/Base.h>
#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// While something is only tried, a number is given as the next one would be, and is not taken: a sequence of the usual kind counts
// apart from the transaction, so that number would be missing among the orders afterwards.
struct FStudioSequence : Strata::TExtend<FStudioSequence, Strata::FIrSequence>
{
	STRATA_MODEL_CLASS(FStudioSequence)
	STRATA_METHOD("next_by_id", OnNextById)
	std::string OnNextById_Implementation(Strata::FSuper Super);
};

namespace Studio
{
	// What a layer is found by. Layers come after every app's changes, by their number: an app that changes what was arranged
	// writes a layer of its own with a higher one.
	inline constexpr std::string_view LayerKey = "studio.layer";
	inline constexpr int64_t LayerPriority = 1000000;

	// The engine refuses views that inherit from each other in a circle after as many steps; until it has looked, they are there.
	inline constexpr int MostInherited = 50;

	// In all that follows, `View` is a screen under Sudo.

	// Studio's layers on these views, one each at the most.
	Strata::FRecordset LayersOn(const Strata::FRecordset& Views);

	// Writes the layer with this XML on the view, or takes it off when it is empty.
	void WriteLayer(const Strata::FRecordset& View, const std::string& Arch);
	// The same, refusing the first change that has no place on the view.
	void PutLayer(const Strata::FRecordset& View, const std::string& Arch);

	// The views the engine comes to after Studio's layer on this screen, in its order: the last is what somebody changed in the XML
	// on the screen itself, whatever its number.
	Strata::FRecordset LaterViews(const Strata::FRecordset& View);
	// Switches views off, for as long as something is tried: Studio's changes never see what comes after them.
	void PutAside(const Strata::FRecordset& Views);

	// Does this and undoes all of it: what it noted outside the database is what stays.
	void OnlyTry(const Strata::FEnv& Env, const std::function<void()>& Body);
	// Whether something is only tried now. What was arranged elsewhere is not fitted to that: it would be a try within each try.
	bool IsOnlyTrying();

	// A screen's XML as whoever arranges it is shown it: in their language, with every part of it, whoever each is for. Throws
	// where the screen does not open.
	std::string WholeScreen(const Strata::FRecordset& View);

	// The same as it is written, with the roles its parts ask for.
	std::string WholeWithRoles(const Strata::FRecordset& View);

	// The versions of a screen that were published, the newest first, which is what is published now, as many as the history tells of.
	Strata::FRecordset PublishedOn(const Strata::FRecordset& View, uint32_t Most = 100);

	// How many views this one is made out of.
	int StepsBelow(Strata::FRecordset View);

	// The views of others that inherit from these, by name and number, "'mine' (12), 'yours' (15)"; empty for none.
	std::string BuiltOn(const Strata::FRecordset& Views);
	// Refuses to take views of Studio's away while others inherit from them, and names those.
	void RequireNoneBuiltOn(const Strata::FRecordset& Views);

	// The external name an app's file gave a record (ir.model.data), none where no file did.
	Strata::FRecordset NamedBy(const Strata::FRecordset& Record);

	// The app a view comes from, by its technical name: "studio" for a layer of Studio's, empty for a view somebody wrote in Settings.
	std::string AppOf(const Strata::FRecordset& View);
} // namespace Studio

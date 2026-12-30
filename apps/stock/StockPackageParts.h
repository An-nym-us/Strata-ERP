// What the files of packages share: StockPackage.cpp (where packages are, what they hold and weigh), StockPacking.cpp
// (moving, filling and emptying them), StockPackingPage.cpp (what a transfer shows of its packing) and StockPutInPack.cpp
// (the window its goods are packed in). StockDone.cpp and StockEngine.cpp call the steps named here from theirs.
#pragma once

#include "StockEngineParts.h"
#include "StockPackages.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace StockEngine
{
	// Which package one is in: the one it stands in now, or, before that, the one an open transfer puts it into.
	enum class ENesting : uint8_t
	{
		Now,
		Planned
	};
	// What one package is, as read: `Parent` is the one it is in.
	struct FPackageNode
	{
		st_id Parent = 0, Place = 0, Company = 0;
		bool bReusable = false;
		std::vector<st_id> Children{};
	};
	// Whole trees of packages in memory, so that a step asks the database once and not once for each package.
	struct FPackageTrees
	{
		std::map<st_id, FPackageNode> Nodes{};
		std::vector<st_id> Downwards{}; // every package after the one it is in
		FPackageTrees(const Strata::FRecordset& Packages, ENesting Nesting);
		// How many packages it stands in, itself counted.
		[[nodiscard]] size_t DepthOf(st_id Package) const;
		// The package and every one it is in.
		[[nodiscard]] std::vector<st_id> Upwards(st_id Package) const;
		// These packages and every one in them.
		[[nodiscard]] std::vector<st_id> Under(const std::vector<st_id>& Packages) const;
	};
	// What packages hold directly: a quantity, in the product's unit, for each package and product.
	using FGoodsOf = std::map<st_id, std::map<st_id, double>>;

	// Every package in the same trees as these, those they go into and what goes into them counted, as the system.
	Strata::FRecordset TreesOf(const Strata::FRecordset& Packages);
	// Keeps them all to this work, in id order, and gives them, read again as they are then. In the one order of locks they
	// come after moves (and lots) and before quants (the top of StockEngine.cpp).
	Strata::FRecordset LockPackageTrees(const Strata::FRecordset& Packages);
	// The packages the lines take from and put into, and those their transfers name as moved whole, as the system.
	Strata::FRecordset PackagesOf(const Strata::FRecordset& Lines);
	// After stock moved: each package these done lines filled, emptied or moved is where its contents are now, with those
	// inside it; refused when they would be in two places or it would be too heavy. The packages were kept before the
	// quants (LockPackageTrees). Nobody writes a package's place but this and FollowNesting.
	void FollowPackages(const Strata::FRecordset& DoneLines);
	// The same after packages were put into others or taken out of them, no stock moved: `Kept` are all of their trees.
	void FollowNesting(const Strata::FEnv& UserEnv, const Strata::FRecordset& Kept);
	// Says which package these go into once their transfer is done. Refused when it would be too deep or too heavy.
	void NestWhenDone(const Strata::FRecordset& Inner, const Strata::FRecordset& Outer);
	// After lines let go of these packages: those, and those around them, that no open line brings anywhere go into none.
	void ForgetPlannedNesting(const Strata::FRecordset& Packages);
	// Keeps the trees of the packages these lines go into, where one of them is to be put into another: for a step that keeps
	// quants before its lines go.
	void KeepPlannedNesting(const Strata::FRecordset& Lines);
	// What the packages hold: the stock in them, or what was sent away in them; and, `bPlanned`, what open lines put in.
	FGoodsOf GoodsIn(const Strata::FEnv& Env, const Strata::FRecordset& Packages, bool bPlanned);
	// Refuses when one of these packages, or one they are in, weighs more than its type may.
	void RequireLightEnough(const Strata::FRecordset& Packages, bool bPlanned);
	// Lines that take all a disposable package holds take the package along: they get it as the package they go into, as
	// Odoo's _check_entire_pack does after a reservation. The transfers are kept by the caller.
	void KeepWholePackages(const Strata::FRecordset& Transfers);
	// While packages are switched off, a line that moves its package along though something of it stays leaves the package:
	// nobody could say so by hand. For lines about to be done, their packages kept (LockPackageTrees).
	void OpenPackagesTakenInPart(const Strata::FRecordset& DoneLines);
	// Whether packages are switched on for people (the settings).
	bool UsesPackages(const Strata::FEnv& Env);

	// Those of the lines that say a quantity.
	Strata::FRecordset WithGoods(const Strata::FRecordset& Lines);
	// Whether the line's goods go into no package that anybody is shown. While packages are off, one that goes along is one
	// nobody is shown: its goods are packed, not the package.
	bool IsUnpacked(const Strata::FRecordset& Line, bool bPackages);
	// The open lines among these whose goods are still to be put into a package.
	Strata::FRecordset LeftToPack(const Strata::FRecordset& Lines);
	// The packages a transfer's goods go in: those its lines go into, those it moves whole, and those around them in which
	// nothing stays behind. As the system.
	Strata::FRecordset PackagesOn(const Strata::FRecordset& Transfer);
	// A new, numbered package of the company, of a type or of none (0).
	Strata::FRecordset NewPackage(const Strata::FEnv& Env, st_id Company, st_id Type = 0);
	// "Put in PACK0000001."
	std::string PutInto(const Strata::FRecordset& Package);
	// Refuses lines of several transfers, or that go to several places: one package goes to one.
	void RequireOneDestination(const Strata::FRecordset& Lines);
} // namespace StockEngine

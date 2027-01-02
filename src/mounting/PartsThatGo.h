// What goes from the database with an app that is uninstalled, told by who declared each part: its models, the fields it gave
// others, their files, their tables and columns. What somebody declared in this database's own records (bFromRecords) and only
// waits for something that goes stays with all it holds: whoever declared it is there still, and what it needs may come back.
#pragma once

#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// The app a field belongs to: the first that declared it. Base's are those that every model has, and belong to the model's.
	std::string OwnerOf(const FModelClass& Model, const FField& Field);

	class FWhatGoes
	{
	public:
		// `InWith` are the classes with the app, `InWithout` those that stay when it has gone; both outlive this.
		FWhatGoes(const FRegistry& InWith, const FRegistry& InWithout, std::string InApp) noexcept;

		// A declared model whose records live by those of a model that goes (it is reached through them alone, or each needs one
		// and is deleted with it) goes too, and is counted.
		[[nodiscard]] bool Goes(const FModelClass& Model) const;
		[[nodiscard]] bool Goes(const FModelClass& Model, const FField& Field) const;
		// The models that keep records and go, and their names.
		[[nodiscard]] std::vector<const FModelClass*> Models() const;
		[[nodiscard]] std::vector<std::string> ModelNames() const;
		// The fields for files the app gave to models that stay, with those models.
		[[nodiscard]] std::vector<std::pair<const FModelClass*, const FField*>> FileFields() const;
		// The tables, columns and counters that go.
		// review: parts are told apart by name: whether shared tables, link tables, optional parts and renamed columns ever count as one app's
		[[nodiscard]] FStoredParts Parts() const;

	private:
		// `Asked`: the models this was asked about on the way here, for two may live by each other.
		[[nodiscard]] bool Goes(const FModelClass& Model, std::set<const FModelClass*>& Asked) const;
		// Whether a field is in none of the classes that stay, and does not go either.
		[[nodiscard]] bool Waits(const FModelClass& Model, const FField& Field) const;
		using FColumnsByTable = std::map<std::string, std::set<std::string>>;
		// The tables a set of classes keeps records in, each with its columns; a relation's table has none listed. With
		// `bWaiting` only what waits.
		[[nodiscard]] FColumnsByTable ColumnsByTable(const FRegistry& Registry, bool bWaiting) const;

		std::reference_wrapper<const FRegistry> With;
		std::reference_wrapper<const FRegistry> Without;
		std::string App;
	};
} // namespace Strata::Core

// The stock company wall tried every way the registry gives. Every model of the Inventory app, as a clerk and a manager
// of one company and as a user of another. Each try is made on one record of each kind the world holds (seen,
// seen at one end, seen and pointed at by hidden rows, hidden; in each state; with lines and without): made, copied,
// written one field at a time (a value of their own, a hidden record's, none, every link and every command), deleted,
// and every step called. Each is taken back at once. After it, read from the store: no row out of the actor's sight was
// changed, made, deleted, linked or unlinked; no done or cancelled row changed at all; a refusal names a hidden record no
// more than one that does not exist; a fault is a finding, not a refusal; and the stock adds up (on hand is what the done
// lines brought and took, reserved is what the open lines hold and never above on hand, a move holds what its lines hold
// and its state follows). What is out of sight is worked out from the links of each model to companies, not taken from
// the rules under test. Read through the server too: a record seen at one end, a search and a count
// through a link to a hidden row, groups and a name search. What is meant to change hidden rows is a short list of exact
// entries, each with why, and each must still be used.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "server/ServerDescribe.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	constexpr st_id NoSuchId = 987654321;
	constexpr int Parts = 8; // the models of each actor, in this many tests run side by side
	constexpr double Tiny = 1e-6;
	constexpr std::array<const char*, 3> ActorNames{{"clerk", "manager", "outsider"}};
	constexpr std::array<const char*, 3> ActorsInWords{{"a clerk", "a manager", "another company's user"}};

	// What is meant to change rows out of the actor's sight, or to be read of them: who, on which model and kind of
	// record, by which try, changes or reads which model how (its relation to the record tried), and why. A text ending
	// in '*' fits every text it begins.
	struct FAllowed
	{
		const char* Actor;
		const char* Model;
		const char* Kind;
		const char* Try;
		const char* Changed;
		const char* How;
		const char* Why;
	};
	constexpr const char* MailGateway = "the engine's (mail): the gateway posts on a record, a hidden one or one not there, without asking; the mail fetcher calls it as the system, no request reaches it";
	constexpr const char* ChainLetGo = "Odoo's cancel and unlink: the moves after those cancelled, the other company's among them, wait for them no longer and take from stock (the owner decides whether a half-seen chain refuses the step)";
	constexpr const char* ChainGoesOn = "Odoo's _action_done: what a move brought is held at once for the moves after it, the other company's among them, at their place (what a transit is for)";
	constexpr auto Allowed = std::to_array<FAllowed>({
		{.Actor = "*", .Model = "stock.*", .Kind = "hidden", .Try = "calls _message_receive*", .Changed = "stock.*", .How = "*", .Why = MailGateway},
		{.Actor = "*", .Model = "product.product", .Kind = "hidden", .Try = "calls _message_receive*", .Changed = "product.product*", .How = "*", .Why = MailGateway},
		// The chain from Hub through the transit place to Far is half seen by the users of each company.
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "unlink", .Changed = "stock.*", .How = "two steps", .Why = ChainLetGo},
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "calls action_cancel", .Changed = "stock.*", .How = "two steps", .Why = ChainLetGo},
		{.Actor = "*", .Model = "stock.move", .Kind = "half seen", .Try = "calls _action_cancel", .Changed = "stock.move", .How = "its move_orig_ids", .Why = ChainLetGo},
		{.Actor = "*", .Model = "stock.move", .Kind = "half seen", .Try = "calls _action_cancel", .Changed = "stock.move", .How = "its move_dest_ids", .Why = ChainLetGo},
		{.Actor = "*", .Model = "stock.move", .Kind = "half seen", .Try = "calls _action_cancel", .Changed = "stock.picking", .How = "two steps", .Why = ChainLetGo},
		{.Actor = "*", .Model = "stock.move", .Kind = "half seen", .Try = "calls _action_done", .Changed = "stock.move", .How = "its move_dest_ids", .Why = ChainGoesOn},
		{.Actor = "*", .Model = "stock.move", .Kind = "half seen", .Try = "calls _action_done", .Changed = "stock.*", .How = "two steps", .Why = ChainGoesOn},
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "calls button_validate", .Changed = "stock.*", .How = "two steps", .Why = ChainGoesOn},
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "calls button_validate", .Changed = "stock.location", .How = "other", .Why = ChainGoesOn},
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "calls action_validate", .Changed = "stock.*", .How = "two steps", .Why = ChainGoesOn},
		{.Actor = "*", .Model = "stock.picking", .Kind = "seen", .Try = "calls action_validate", .Changed = "stock.location", .How = "other", .Why = ChainGoesOn},
		{.Actor = "outsider", .Model = "stock.picking.batch", .Kind = "seen", .Try = "write picking_ids command delete own", .Changed = "stock.move", .How = "other", .Why = ChainLetGo},
		{.Actor = "manager", .Model = "stock.move", .Kind = "seen", .Try = "unlink", .Changed = "stock.move", .How = "itself", .Why = "Odoo's unlink: a cancelled move goes (it moved nothing); a done one is refused, and stays"},
	});
	// The steps not tried, each with why.
	struct FNotTried
	{
		const char* Model;
		const char* Method;
		const char* Why;
	};
	constexpr auto NotTried = std::to_array<FNotTried>({
		{.Model = "*", .Method = "onchange", .Why = "a form's step: takes the form's values and the fields changed, and writes nothing"},
		{.Model = "*", .Method = "name_search", .Why = "a read: tried through the server, below"},
		{.Model = "*", .Method = "search", .Why = "a read: tried through the server, below"},
		{.Model = "*", .Method = "search_count", .Why = "a read: tried through the server, below"},
		{.Model = "*", .Method = "_message_automatic", .Why = "takes a mail's values: the mail engine's, tried by its own tests"},
		{.Model = "*", .Method = "_message_as_caller", .Why = "takes a mail's values: the mail engine's, tried by its own tests"},
		{.Model = "stock.move.line", .Method = "_batch_after_line", .Why = "the engine's own step after a write that asked: notes which batch to look at again; no request reaches it"},
		{.Model = "stock.move", .Method = "_part_values", .Why = "the engine's own step: takes the values of a part being split off, and writes nothing; no request reaches it"},
		{.Model = "stock.move", .Method = "_next_step_values", .Why = "the engine's own step: takes the values of the next step being made, and writes nothing; no request reaches it"},
		{.Model = "stock.move", .Method = "_cron_reserve_by_date", .Why = "the daily job: holds stock for the waiting moves of every company and keeps what it did; no request reaches it (StockDateTests.cpp)"},
		{.Model = "stock.warehouse.orderpoint", .Method = "_cron_replenish", .Why = "the daily job: orders what runs low for every company and keeps it rule by rule; no request reaches it (StockReplenishTests.cpp)"},
		{.Model = "product.product", .Method = "_asked_for_at", .Why = "takes a place, and writes nothing; no request reaches it"},
		{.Model = "product.product", .Method = "_days_to_warehouse", .Why = "takes a warehouse, and writes nothing; no request reaches it"},
		{.Model = "uom.uom", .Method = "_compute_quantity", .Why = "takes a unit to reckon in, and writes nothing"},
	});
	// Models every user sees all of, or of which the world has no row out of an actor's sight or none in it, each with
	// why. Every other model fails without a way to a warehouse or a company, or without a row seen and one hidden.
	struct FEveryones
	{
		const char* Actor;
		const char* Model;
		const char* Why;
	};
	constexpr auto NobodysTables = FixedSet<std::string_view>({"stock.contact.places", "stock.user.warehouse"});
	constexpr const char* NobodysToSee = "the app's own table: no row of it is in anybody's sight. The fields kept in it are tried by StockPerCompanyTests.cpp";
	constexpr auto Everyones = std::to_array<FEveryones>({
		{.Actor = "*", .Model = "product.category", .Why = "every company's: a category has no company (Odoo's)"},
		{.Actor = "*", .Model = "uom.uom", .Why = "every company's: units have no company (Odoo's)"},
		{.Actor = "*", .Model = "product.removal", .Why = "every company's: a removal strategy has no company (Odoo's)"},
		{.Actor = "*", .Model = "uom.category", .Why = "every company's: unit categories have no company (Odoo's)"},
		{.Actor = "*", .Model = "stock.scrap.reason.tag", .Why = "every company's: scrap reasons have no company (Odoo's)"},
		{.Actor = "*", .Model = "product.tag", .Why = "every company's: a product's tags have no company (Odoo's)"},
		{.Actor = "*", .Model = "product.product.message", .Why = "the mail engine's: a record's messages are seen with the record, tried by its own tests"},
		{.Actor = "*", .Model = "product.product.activity", .Why = "the mail engine's: a record's activities are seen with the record, tried by its own tests"},
		{.Actor = "*", .Model = "stock.*.message", .Why = "the mail engine's: a record's messages are seen with the record, tried by its own tests"},
		{.Actor = "*", .Model = "stock.*.activity", .Why = "the mail engine's: a record's activities are seen with the record, tried by its own tests"},
		{.Actor = "*", .Model = "stock.contact.places", .Why = NobodysToSee},
		{.Actor = "*", .Model = "stock.user.warehouse", .Why = NobodysToSee},
	});
	// What may change on a done or cancelled record, and what may link to it: what is said of it, not what it moved.
	struct FFreeOnceFinished
	{
		const char* Model;
		const char* Column; // its own, or "model.field" of a row linking to it
		const char* Why;
	};
	constexpr const char* SaidOfIt = "what is said of a done move, not what it moved: Odoo lets it be written";
	constexpr const char* SaidOfTransfer = "what is said of a done transfer, not what it moved, from where, to where or for whom";
	constexpr const char* Chained = "Odoo's returns and chains link a new move to a done one, which moved what it moved";
	constexpr auto FreeOnceFinished = std::to_array<FFreeOnceFinished>({
		{.Model = "*", .Column = "write_date", .Why = "kept by every write"},
		{.Model = "*", .Column = "write_uid", .Why = "kept by every write"},
		{.Model = "*", .Column = "message_follower_ids", .Why = "who follows a record is not what it moved"},
		{.Model = "*", .Column = "*.message.res_id", .Why = "a message on a record is not what it moved"},
		{.Model = "stock.move", .Column = "reference", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "description_picking", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "date_deadline", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "priority", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "propagate_cancel", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "procure_method", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "sequence", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "location_final_id", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "warehouse_id", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "route_ids", .Why = SaidOfIt},
		{.Model = "stock.move", .Column = "move_orig_ids", .Why = Chained},
		{.Model = "stock.move", .Column = "move_dest_ids", .Why = Chained},
		{.Model = "stock.move", .Column = "stock.move.move_orig_ids", .Why = Chained},
		{.Model = "stock.move", .Column = "stock.move.move_dest_ids", .Why = Chained},
		{.Model = "stock.move", .Column = "stock.move.origin_returned_move_id", .Why = Chained},
		{.Model = "stock.move.line", .Column = "reference", .Why = "a done line's reference is its transfer's name, said of it"},
		{.Model = "stock.picking", .Column = "note", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "origin", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "priority", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "user_id", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "date_deadline", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "scheduled_date", .Why = SaidOfTransfer},
		{.Model = "stock.picking", .Column = "stock.picking.backorder_id", .Why = "a transfer left over from a done one names it, as Odoo's backorders"},
		{.Model = "stock.picking", .Column = "stock.scrap.picking_id", .Why = "a scrap names the transfer its goods came or go with, a done one too, as Odoo's"},
		{.Model = "stock.picking", .Column = "stock.correction.picking_id", .Why = "a correction names the done transfer it puts right"},
		{.Model = "stock.move", .Column = "stock.correction.line.move_id", .Why = "a correction's line names the done move it puts right"},
		{.Model = "stock.picking", .Column = "stock.picking.return_id", .Why = "a transfer back names the done one it returns, as Odoo's"},
	});

	// Whether the text fits the pattern, where '*' stands for any text.
	bool Fits(std::string_view Pattern, std::string_view Text)
	{
		const size_t Star = Pattern.find('*');
		if (Star == std::string_view::npos)
		{
			return Pattern == Text;
		}
		if (!Text.starts_with(Pattern.substr(0, Star)))
		{
			return false;
		}
		const std::string_view Rest = Pattern.substr(Star + 1);
		for (size_t From = Star; From <= Text.size(); ++From)
		{
			if (Fits(Rest, Text.substr(From)))
			{
				return true;
			}
		}
		return false;
	}
	bool IsReadTry(std::string_view Try) noexcept
	{
		return Try.starts_with("read ") || Try.starts_with("groups by ") || Try.starts_with("search by ") || Try.starts_with("count by ") || Try == "name_search";
	}
	bool IsFreeOnceFinished(const std::string& Model, const std::string& Column)
	{
		return std::ranges::any_of(FreeOnceFinished, [&](const FFreeOnceFinished& One)
		{ return Fits(One.Model, Model) && Fits(One.Column, Column); });
	}

	using FModels = std::vector<const Core::FModelClass*>;
	// A row as the store keeps it: its columns as text, and the stock rows that link to it.
	struct FRow
	{
		std::map<std::string, std::string> Columns{};
		std::set<std::string> LinkedFrom{};
	};
	using FTables = std::map<std::string, std::map<st_id, FRow>>;
	using FSight = std::map<std::string, std::set<st_id>>;

	FModels StockModels(const FEnv& Env)
	{
		FModels Out;
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (Model->OriginApp == "stock" && !Model->bAbstract && !Model->bTransient)
			{
				Out.push_back(Model.get());
			}
		}
		std::ranges::stable_sort(Out, [](const auto* Left, const auto* Right) noexcept
		{ return Left->NameText < Right->NameText; });
		return Out;
	}
	bool IsColumn(const Core::FField& Field) noexcept
	{
		return !Field.Column.empty() && Field.Type != ST_F_ONE2MANY && Field.Type != ST_F_MANY2MANY && Field.Stored() && !Field.bInherited;
	}
	bool IsLinkTable(const Core::FField& Field) noexcept
	{
		return Field.Type == ST_F_MANY2MANY && !Field.Computed() && !Field.bInherited;
	}
	std::string Comodel(const Core::FField& Field)
	{
		return (Field.Comodel != 0U) ? Core::NameToText(Field.Comodel) : std::string();
	}
	std::string FieldNameText(const Core::FField& Field)
	{
		return Core::NameToText(Field.Name);
	}
	// The name a link is kept under in a row: its column, or the field of a link table.
	std::string KeptAs(const Core::FField& Field)
	{
		return Field.Type == ST_F_MANY2ONE ? Field.Column : FieldNameText(Field);
	}
	bool IsKeptLink(const Core::FField& Field) noexcept
	{
		return (Field.Type == ST_F_MANY2ONE && IsColumn(Field)) || IsLinkTable(Field);
	}
	std::string JoinIds(const std::set<st_id>& Ids)
	{
		std::string Out;
		for (const st_id Id : Ids)
		{
			Out += (Out.empty() ? "" : " ") + std::to_string(Id);
		}
		return Out;
	}
	std::vector<st_id> SplitIds(const std::string& Text)
	{
		std::vector<st_id> Out;
		std::istringstream Words(Text);
		for (st_id Id = 0; Words >> Id;)
		{
			Out.push_back(Id);
		}
		return Out;
	}
	std::string ColumnOf(const FRow& Row, const std::string& Column)
	{
		const auto Found = Row.Columns.find(Column);
		return Found == Row.Columns.end() ? "-" : Found->second;
	}
	std::vector<st_id> LinksOf(const FRow& Row, const Core::FField& Field)
	{
		const std::string Value = ColumnOf(Row, KeptAs(Field));
		return Value == "-" ? std::vector<st_id>() : SplitIds(Value);
	}

	// Who links to each row: a link to a hidden row from anywhere is a change of it.
	void NoteLinks(FTables& Tables, const FModels& Models)
	{
		for (const Core::FModelClass* Model : Models)
		{
			for (const Core::FField& Field : Model->Fields)
			{
				const auto Target = Tables.find(Comodel(Field));
				if (Target == Tables.end() || !IsKeptLink(Field))
				{
					continue;
				}
				for (const auto& [Id, Row] : Tables[Model->NameText])
				{
					for (const st_id To : LinksOf(Row, Field))
					{
						if (const auto Linked = Target->second.find(To); Linked != Target->second.end())
						{
							Linked->second.LinkedFrom.insert(Model->NameText + "(" + std::to_string(Id) + ")." + KeptAs(Field));
						}
					}
				}
			}
		}
	}
	void ReadModel(Core::FEnv& Host, const Core::FModelClass& Model, std::map<st_id, FRow>& Out)
	{
		std::vector<std::string> Columns;
		for (const Core::FField& Field : Model.Fields)
		{
			if (IsColumn(Field))
			{
				Columns.push_back(Field.Column);
			}
		}
		const std::vector<st_id> Ids = Host.Store().Search(Model.Table, {}, {});
		const std::vector<std::vector<Core::FVal>> Rows = Host.Store().Read(Model.Table, Ids, Columns);
		for (size_t Row = 0; Row < Ids.size(); ++Row)
		{
			for (size_t At = 0; At < Columns.size(); ++At)
			{
				Out[Ids.at(Row)].Columns[Columns.at(At)] = Rows.at(Row).at(At).IsNull() ? "-" : Rows.at(Row).at(At).Text();
			}
		}
		for (const Core::FField& Field : Model.Fields)
		{
			if (IsLinkTable(Field))
			{
				std::map<st_id, std::set<st_id>> Linked;
				for (const auto& [One, Other] : Host.Store().RelRead({.Table = Field.RelationTableName, .HolderColumn = Field.RelationColumn1, .LinkedColumn = Field.RelationColumn2}, Ids))
				{
					Linked[One].insert(Other);
				}
				for (const auto& [One, Others] : Linked)
				{
					Out[One].Columns[FieldNameText(Field)] = JoinIds(Others);
				}
			}
		}
	}
	// Every stock row as this transaction sees it, past rights and rules.
	FTables ReadAll(const FEnv& Env, const FModels& Models)
	{
		Core::FEnv* Host = Core::Owner(Env.Raw());
		Core::Flush(Host);
		FTables Out;
		for (const Core::FModelClass* Model : Models)
		{
			ReadModel(RequirePointed(Host), RequirePointed(Model), Out[Model->NameText]);
		}
		NoteLinks(Out, Models);
		return Out;
	}

	// ---- what is out of sight, from the links alone ----

	// The companies an actor works in: what is of none of them is out of their sight.
	struct FActor
	{
		std::set<st_id> Companies{};
	};
	using FPath = std::vector<const Core::FField*>;
	// Every way from a model to `Target` over kept links through stock models, two steps at most.
	void PathsTo(const Core::FModelClass& Model, const std::string& Target, const FTables& Tables, const std::map<std::string, const Core::FModelClass*>& ByName, const FPath& Path, std::vector<FPath>& Out)
	{
		for (const Core::FField& Field : Model.Fields)
		{
			const std::string Other = Comodel(Field);
			if (!IsKeptLink(Field) || Other.empty())
			{
				continue;
			}
			FPath Longer = Path;
			Longer.push_back(&Field);
			if (Other == Target)
			{
				Out.push_back(Longer);
			}
			else if (Longer.size() < 2 && Tables.contains(Other) && ByName.contains(Other))
			{
				PathsTo(*ByName.at(Other), Target, Tables, ByName, Longer, Out);
			}
		}
	}
	// The records the paths reach from one row.
	std::set<st_id> Reached(const FTables& Tables, const std::string& Model, st_id Id, const std::vector<FPath>& Paths)
	{
		std::set<st_id> Out;
		for (const FPath& Path : Paths)
		{
			std::set<st_id> At{Id};
			std::string In = Model;
			for (const Core::FField* const Link : Path)
			{
				const Core::FField& Step = RequirePointed(Link);
				std::set<st_id> Next;
				const auto& Rows = Tables.at(In);
				for (const st_id One : At)
				{
					if (const auto Row = Rows.find(One); Row != Rows.end())
					{
						for (const st_id To : LinksOf(Row->second, Step))
						{
							Next.insert(To);
						}
					}
				}
				At = Next;
				In = Comodel(Step);
				if (!Tables.contains(In) && Link != Path.back())
				{
					At.clear();
				}
			}
			Out.insert(At.begin(), At.end());
		}
		return Out;
	}
	bool Meets(const std::set<st_id>& Of, const std::set<st_id>& Theirs)
	{
		return std::ranges::any_of(Of, [&](st_id One)
		{ return Theirs.contains(One); });
	}
	// The barrier as the links say it: a row of companies (its own, else by any way) none of which is the actor's is out of
	// their sight. Of none: everyone's. Gives, by model, the rows out of sight, and the models with no way to a company or
	// a warehouse (whose company it would be of).
	std::pair<FSight, std::set<std::string>> HiddenByLinks(const FTables& Tables, const FModels& Models, const FActor& Actor)
	{
		std::map<std::string, const Core::FModelClass*> ByName;
		for (const Core::FModelClass* Model : Models)
		{
			ByName[Model->NameText] = Model;
		}
		FSight Hidden;
		std::set<std::string> NoWay;
		for (const Core::FModelClass* const Each : Models)
		{
			const Core::FModelClass& Model = RequirePointed(Each);
			std::vector<FPath> ToWarehouse;
			std::vector<FPath> ToCompany;
			PathsTo(Model, "stock.warehouse", Tables, ByName, {}, ToWarehouse);
			const Core::FField* Own = nullptr;
			for (const Core::FField& Field : Model.Fields)
			{
				Own = FieldNameText(Field) == "company_id" && IsKeptLink(Field) ? &Field : Own;
			}
			(Own != nullptr) ? ToCompany.push_back({Own}) : PathsTo(Model, "res.company", Tables, ByName, {}, ToCompany);
			if (ToWarehouse.empty() && ToCompany.empty() && Model.NameText != "stock.warehouse")
			{
				NoWay.insert(Model.NameText);
			}
			auto& Out = Hidden[Model.NameText];
			for (const auto& [Id, Row] : Tables.at(Model.NameText))
			{
				const std::set<st_id> Companies = Reached(Tables, Model.NameText, Id, ToCompany);
				if (!Companies.empty() && !Meets(Companies, Actor.Companies))
				{
					Out.insert(Id);
				}
			}
		}
		return {Hidden, NoWay};
	}
	FSight SeenByRules(const FEnv& UserEnv, const FTables& Tables)
	{
		FSight Out;
		for (const auto& [Model, Rows] : Tables)
		{
			std::vector<st_id> Ids;
			Out[Model]; // none seen is an answer too
			for (const auto& [Id, Row] : Rows)
			{
				Ids.push_back(Id);
			}
			for (const st_id Id : UserEnv[Model].Browse(Ids).Seen().Ids())
			{
				Out[Model].insert(Id);
			}
		}
		return Out;
	}

	// ---- the stock adding up ----

	double NumberOf(const FRow& Row, const char* Column)
	{
		const std::string Text = ColumnOf(Row, Column);
		return Text == "-" ? 0.0 : std::stod(Text);
	}
	std::string KeyOf(const FRow& Row, const char* Place, const char* Package)
	{
		return ColumnOf(Row, "product_id") + "/" + ColumnOf(Row, Place) + "/" + ColumnOf(Row, "lot_id") + "/" + ColumnOf(Row, Package) + "/" + ColumnOf(Row, "owner_id");
	}
	bool IsOpen(const std::string& State) noexcept
	{
		return State != "done" && State != "cancel";
	}
	bool KeepsStockIn(const FTables& Tables, const std::string& Place)
	{
		const auto& Places = Tables.at("stock.location");
		const auto Found = Places.find(Place == "-" ? 0 : std::stoll(Place));
		const std::string Usage = Found == Places.end() ? "" : ColumnOf(Found->second, "usage");
		return Usage != "supplier" && Usage != "customer" && Usage != "inventory" && Usage != "production";
	}
	// Quants have what the done lines brought less what they took; they hold back what the open lines at them hold, and
	// never more than they have.
	void QuantFaults(const FTables& Tables, std::set<std::string>& Faults)
	{
		std::map<std::string, double> Held;
		std::map<std::string, double> Brought;
		for (const auto& [Id, Line] : Tables.at("stock.move.line"))
		{
			const std::string State = ColumnOf(Line, "state");
			if (IsOpen(State) && KeepsStockIn(Tables, ColumnOf(Line, "location_id")))
			{
				Held[KeyOf(Line, "location_id", "package_id")] += NumberOf(Line, "quantity_held");
			}
			if (State == "done")
			{
				const double Moved = NumberOf(Line, "quantity_product_uom");
				Brought[KeyOf(Line, "location_id", "package_id")] -= KeepsStockIn(Tables, ColumnOf(Line, "location_id")) ? Moved : 0;
				Brought[KeyOf(Line, "location_dest_id", "result_package_id")] += KeepsStockIn(Tables, ColumnOf(Line, "location_dest_id")) ? Moved : 0;
			}
		}
		for (const auto& [Id, Quant] : Tables.at("stock.quant"))
		{
			const std::string Key = KeyOf(Quant, "location_id", "package_id");
			const std::string Name = "quant " + std::to_string(Id);
			const double Reserved = NumberOf(Quant, "reserved_quantity");
			const double OnHand = NumberOf(Quant, "quantity");
			if (std::abs(Reserved - Held[Key]) > Tiny)
			{
				Faults.insert(Name + " holds back " + std::to_string(Reserved) + ", its open lines " + std::to_string(Held[Key]));
			}
			if (Reserved > std::max(OnHand, 0.0) + Tiny)
			{
				Faults.insert(Name + " holds back more than it has");
			}
			if (std::abs(OnHand - Brought[Key]) > Tiny)
			{
				Faults.insert(Name + " has " + std::to_string(OnHand) + ", the done lines brought " + std::to_string(Brought[Key]));
			}
			Held.erase(Key);
			Brought.erase(Key);
		}
		for (const auto& [Key, Amount] : Held)
		{
			Faults.insert(std::abs(Amount) > Tiny ? "open lines hold " + std::to_string(Amount) + " of " + Key + " with no quant" : "");
		}
		for (const auto& [Key, Amount] : Brought)
		{
			Faults.insert(std::abs(Amount) > Tiny ? "done lines brought " + std::to_string(Amount) + " of " + Key + " with no quant" : "");
		}
		Faults.erase("");
	}
	// Odoo's _recompute_state: an open move holds what its lines hold, and is assigned with all of its demand, partly
	// available with some, confirmed or waiting with none.
	void MoveFaults(const FTables& Tables, std::set<std::string>& Faults)
	{
		std::map<std::string, double> OfMove;
		for (const auto& [Id, Line] : Tables.at("stock.move.line"))
		{
			OfMove[ColumnOf(Line, "move_id")] += NumberOf(Line, "quantity_product_uom");
		}
		for (const auto& [Id, Move] : Tables.at("stock.move"))
		{
			const std::string State = ColumnOf(Move, "state");
			if (!IsOpen(State) || State == "draft")
			{
				continue;
			}
			const double Demand = NumberOf(Move, "product_uom_qty");
			const double Held = NumberOf(Move, "quantity");
			const double Ratio = Demand > Tiny ? NumberOf(Move, "product_qty") / Demand : 1;
			const double InProductUnits = Held * Ratio;
			const std::string Name = "move " + std::to_string(Id);
			// What the move holds is kept to four decimals in its own unit: a dozen's twelfth is 0.0833 of it, not 1/12.
			if (std::abs(InProductUnits - OfMove[std::to_string(Id)]) > Tiny + (0.0001 * Ratio))
			{
				Faults.insert(Name + " holds " + std::to_string(InProductUnits) + " in the product's unit, its lines " + std::to_string(OfMove[std::to_string(Id)]));
			}
			const bool bAll = Held >= Demand - Tiny;
			const bool bNone = Held < Tiny;
			const bool bOthersRight = State == "partially_available" ? !bAll && !bNone : bNone;
			const bool bRight = State == "assigned" ? bAll : bOthersRight;
			if (Demand > Tiny && !bRight)
			{
				Faults.insert(std::format("{} is {} holding {} of {}", Name, State, std::to_string(Held), std::to_string(Demand)));
			}
		}
	}
	std::set<std::string> StockFaults(const FTables& Tables)
	{
		std::set<std::string> Faults;
		QuantFaults(Tables, Faults);
		MoveFaults(Tables, Faults);
		return Faults;
	}

	// ---- what changed ----

	struct FChange
	{
		std::string Model;
		st_id Id = 0;
		std::string What;
	};
	// "model(id).field" as "model.field".
	std::string LinkKind(const std::string& Link)
	{
		const size_t Open = Link.find('(');
		const size_t Close = Link.find(')');
		return Open == std::string::npos ? Link : Link.substr(0, Open) + Link.substr(Close + 1);
	}
	// What changed of a row: every column and link, or for a done or cancelled one seen, what is not free once finished.
	std::string RowChange(const std::string& Model, const FRow& Was, const FRow& Is, bool bFinishedSeen)
	{
		const auto Counts = [&](const std::string& Column)
		{ return !bFinishedSeen || !IsFreeOnceFinished(Model, Column); };
		std::string Out;
		for (const auto& [Column, Value] : Is.Columns)
		{
			const auto Before = Was.Columns.find(Column);
			const std::string Old = Before == Was.Columns.end() ? "-" : Before->second;
			if (Old != Value && Counts(Column))
			{
				Out += std::format(" {}: {} -> {};", Column, Old, Value);
			}
		}
		for (const std::string& Link : Is.LinkedFrom)
		{
			Out += Was.LinkedFrom.contains(Link) || !Counts(LinkKind(Link)) ? "" : " linked from " + Link + ";";
		}
		for (const std::string& Link : Was.LinkedFrom)
		{
			Out += Is.LinkedFrom.contains(Link) || !Counts(LinkKind(Link)) ? "" : " unlinked from " + Link + ";";
		}
		return Out;
	}
	// The rows out of sight that changed, were made or went; and every done or cancelled row that changed in more than
	// what is free once finished.
	std::vector<FChange> Changes(const FTables& Before, const FTables& After, const FSight& Hidden)
	{
		std::vector<FChange> Out;
		for (const auto& [Model, Rows] : Before)
		{
			const std::set<st_id>& Unseen = Hidden.at(Model);
			const auto& Now = After.at(Model);
			for (const auto& [Id, Row] : Rows)
			{
				const auto Is = Now.find(Id);
				const bool bFinished = Row.Columns.contains("state") && !IsOpen(ColumnOf(Row, "state"));
				const bool bHidden = Unseen.contains(Id);
				if (!bHidden && !bFinished)
				{
					continue;
				}
				const std::string Change = Is == Now.end() ? " deleted" : RowChange(Model, Row, Is->second, !bHidden);
				if (!Change.empty())
				{
					Out.push_back({.Model = Model, .Id = Id, .What = (bHidden ? "hidden" : "finished") + Change});
				}
			}
		}
		return Out;
	}
	// A record's id where a text names "model(id)".
	std::pair<std::string, st_id> NamedRow(const std::string& Link)
	{
		const size_t Open = Link.find('(');
		const size_t Close = Link.find(')');
		return {Link.substr(0, Open), std::stoll(Link.substr(Open + 1, Close - Open - 1))};
	}
	using FByName = std::map<std::string, const Core::FModelClass*>;
	// The rows a row links to, and those linking to it, with the field.
	std::vector<std::tuple<std::string, st_id, std::string>> Neighbours(const FTables& Tables, const FByName& ByName, const std::string& Model, st_id Id)
	{
		std::vector<std::tuple<std::string, st_id, std::string>> Out;
		const auto Rows = Tables.find(Model);
		const auto One = Rows == Tables.end() ? decltype(Rows->second.end()){} : Rows->second.find(Id);
		if (Rows == Tables.end() || One == Rows->second.end() || !ByName.contains(Model))
		{
			return Out;
		}
		for (const Core::FField& Field : ByName.at(Model)->Fields)
		{
			for (const st_id To : IsKeptLink(Field) ? LinksOf(One->second, Field) : std::vector<st_id>())
			{
				Out.emplace_back(Comodel(Field), To, "its " + FieldNameText(Field));
			}
		}
		for (const std::string& Link : One->second.LinkedFrom)
		{
			const auto [From, FromId] = NamedRow(Link);
			Out.emplace_back(From, FromId, Link.substr(Link.find(')') + 2) + " of it");
		}
		return Out;
	}
	// How a changed row is tied to the record tried: itself, one it links to ("its <field>"), one linking to it ("<field>
	// of it"), one tied so to one of those ("two steps"), or none of these ("other"); by the links before the try or after.
	std::string Relation(const FTables& Before, const FTables& After, const FByName& ByName, const std::string& Model, st_id Target, const std::string& Changed, st_id Id)
	{
		if (Model == Changed && Target == Id)
		{
			return "itself";
		}
		for (const FTables& Tables : {std::cref(Before), std::cref(After)})
		{
			for (const auto& [Next, NextId, How] : Neighbours(Tables, ByName, Model, Target))
			{
				if (Next == Changed && NextId == Id)
				{
					return How;
				}
			}
		}
		for (const FTables& Tables : {std::cref(Before), std::cref(After)})
		{
			for (const auto& [Next, NextId, How] : Neighbours(Tables, ByName, Model, Target))
			{
				for (const auto& [Far, FarId, Further] : Neighbours(Tables, ByName, Next, NextId))
				{
					if (Far == Changed && FarId == Id)
					{
						return "two steps";
					}
				}
			}
		}
		return "other";
	}

	// ---- the world ----

	// Hub (the engine world's warehouse), of one company; Far (named "Away") and "Further", of the other. Moves of each state at each:
	// drafts, cancelled, done, waiting, partly and wholly held back; Hub through a transit place of no company to Far and
	// back, chained; a line made by hand at Far, packed into a box of no place; packages, routes. A clerk and a manager of
	// the first company, and a clerk of the other.
	struct FSweepWorld : FEngineWorld
	{
		st_id FarStock = 0, Far = 0, Transit = 0, Manager = 0, Outsider = 0;

		FSweepWorld() noexcept(false) : FarStock(MakeOtherWarehouse(South))
		{
			Receive(20);
			ReceiveSouth(20, FarStock);
			AsSystem([&](FEnv& Env)
			{
				Far = Env["stock.location"].Browse({FarStock}).Related("warehouse_id").Id();
				Manager = MakeUser(Env, "mo", {"stock.group_stock_manager"}, Company);
				Outsider = MakeUser(Env, "sy", {"stock.group_stock_user"}, South);
				Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}, {"location_id", FValue::Ref(Env.Ref("stock.stock_location_locations_virtual").Id())}})).Id();
				MakeMoves(Env);
				MakeEachState(Env);
				MakeAway(Env);
				MakeThings(Env);
				Env.Commit();
			});
			CHECK_EQ(On(AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_picking_batch", true}, {"group_stock_multi_locations", true}}})}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				MakePapers(Env, Company, Warehouse, Shelf);
				MakePapers(Env, South, Far, FarStock);
				Env.Commit();
			});
		}
		FSweepWorld(const FSweepWorld&) = delete;
		FSweepWorld& operator=(const FSweepWorld&) = delete;
		FSweepWorld(FSweepWorld&&) = delete;
		FSweepWorld& operator=(FSweepWorld&&) = delete;
		~FSweepWorld() = default;
		static st_id MakeUser(const FEnv& Env, const char* Login, std::initializer_list<const char*> Roles, st_id Home)
		{
			std::vector<st_id> Ids{Env.Ref("base.group_user").Id()};
			for (const char* Role : Roles)
			{
				Ids.push_back(Env.Ref(Role).Id());
			}
			return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", SalPw}, {"group_ids", FValue::Ids(Ids)}, {"company_id", FValue::Ref(Home)}, {"company_ids", FValue::Ids({Home})}})).Id();
		}
		static st_id TypeOf(const FEnv& Env, st_id Of, const char* Field)
		{
			return Env["stock.warehouse"].Browse({Of}).Related(Field).Id();
		}
		// A move of Far's company by one of Far's operations.
		st_id FarMove(const FEnv& Env, st_id From, st_id To, const char* Type, double Quantity) const
		{
			return MakeMove(Env, From, To, TypeOf(Env, Far, Type), Quantity, 0, 0, South);
		}
		// Hub to Transit to Far and Far to Transit to Hub, each chained; Far's own delivery with a line made by hand; and a
		// delivery of Hub's, all confirmed and holding back what they can.
		void MakeMoves(const FEnv& Env) const
		{
			const st_id HubInternal = TypeOf(Env, Warehouse, "int_type_id");
			const FRecordset Moves = Env["stock.move"];
			const FRecordset Out = Moves.Browse({MakeMove(Env, Shelf, Transit, HubInternal, 2)});
			const FRecordset On = Moves.Browse({FarMove(Env, Transit, FarStock, "int_type_id", 2)});
			const FRecordset Back = Moves.Browse({FarMove(Env, FarStock, Transit, "int_type_id", 2)});
			const FRecordset Home = Moves.Browse({MakeMove(Env, Transit, Shelf, HubInternal, 2)});
			Base::Write(Out, Env.Vals({{"move_dest_ids", FValue::Ids({On.Id()})}}));
			Base::Write(Back, Env.Vals({{"move_dest_ids", FValue::Ids({Home.Id()})}}));
			const FRecordset FarDelivery = Moves.Browse({FarMove(Env, FarStock, Customers, "out_type_id", 1)});
			for (const FRecordset& Of : {Out | Home, On | Back | FarDelivery}) // each company's confirmed by itself
			{
				Of.Call(Stock::ConfirmMoves);
				Of.Call(Stock::ReserveMoves);
			}
			MakeLine(Env, FarDelivery, FarStock, 1); // by hand, beside what it holds
			for (const double Quantity : {2.0, 1.0}) // one of them goes into a batch (MakePapers)
			{
				Env["stock.picking"].Browse({MakeTransfer(Env, {{Product, Quantity}})}).CallDynamic("action_assign");
			}
		}
		// At each warehouse a draft and a cancelled delivery; a move from Far to the transit place done; a delivery of Hub's
		// partly held.
		void MakeEachState(const FEnv& Env) const
		{
			MakeMove(Env, Shelf, Customers, TypeOf(Env, Warehouse, "out_type_id"), 1);
			Env["stock.move"].Browse({MakeMove(Env, Shelf, Customers, TypeOf(Env, Warehouse, "out_type_id"), 1)}).Call(Stock::CancelMoves);
			FarMove(Env, FarStock, Customers, "out_type_id", 1);
			Env["stock.move"].Browse({FarMove(Env, FarStock, Customers, "out_type_id", 1)}).Call(Stock::CancelMoves);
			Env["stock.move"].Browse({FarMove(Env, FarStock, Transit, "int_type_id", 1)}).Call(Stock::FinishMoves, false);
			const FRecordset Short = Env["stock.move"].Browse({MakeMove(Env, Shelf, Customers, TypeOf(Env, Warehouse, "out_type_id"), 40)});
			Short.Call(Stock::ConfirmMoves);
			Short.Call(Stock::ReserveMoves);
		}
		// Another warehouse of the other company, with stock and a delivery holding some of it; a lot and a product of its own.
		void MakeAway(const FEnv& Env) const
		{
			const FRecordset Away = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Further"}, {"code", "FURTH"}, {"company_id", FValue::Ref(South)}}));
			const st_id AwayStock = Away.Related("lot_stock_id").Id();
			const auto AwayMove = [&](st_id From, st_id To, const char* Type, double Quantity)
			{ return Env["stock.move"].Browse({MakeMove(Env, From, To, Away.Related(Type).Id(), Quantity, 0, 0, South)}); };
			AwayMove(Vendors, AwayStock, "in_type_id", 30).Call(Stock::FinishMoves, false);
			Base::Create(Env["stock.lot"], Env.Vals({{"name", "Away lot"}, {"product_id", FValue::Ref(Product)}, {"company_id", FValue::Ref(South)}}));
			Base::Create(Env["product.product"], Env.Vals({{"name", "Away product"}, {"company_id", FValue::Ref(South)}}));
			for (const double Quantity : {4.0, 2.0})
			{
				const FRecordset Delivery = AwayMove(AwayStock, Customers, "out_type_id", Quantity);
				Delivery.Call(Stock::ConfirmMoves);
				Delivery.Call(Stock::ReserveMoves);
			}
		}
		// What one company keeps beside its moves: a rule of where goods go and one of when to order, a storage category with a limit, a kind of
		// package, a scrap, a count under way, a correction of what is done, and a batch under way.
		void MakePapers(const FEnv& Env, st_id Owner, st_id House, st_id Place) const
		{
			const FValue Its = FValue::Ref(Owner);
			const FValue Item = FValue::Ref(Product);
			const FValue Here = FValue::Ref(Place);
			Base::Create(Env["stock.putaway.rule"], Env.Vals({{"location_in_id", Here}, {"location_out_id", Here}, {"company_id", Its}}));
			Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"is_storable", true}}));
			Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", Item}, {"warehouse_id", FValue::Ref(House)}, {"product_max_qty", FValue(3.0)}, {"trigger", "manual"}}));
			const FRecordset Category = Base::Create(Env["stock.storage.category"], Env.Vals({{"name", "Shelf"}, {"company_id", Its}}));
			Base::Create(Env["stock.storage.category.capacity"], Env.Vals({{"storage_category_id", FValue::Ref(Category.Id())}, {"product_id", Item}, {"quantity", FValue(9.0)}}));
			Base::Create(Env["stock.package.type"], Env.Vals({{"name", "Crate"}, {"company_id", Its}}));
			Base::Create(Env["stock.contact.places"], Env.Vals({{"partner_id", FValue::Ref(Partner)}, {"company_id", Its}, {"vendor_place_id", Here}}));
			Base::Create(Env["stock.user.warehouse"], Env.Vals({{"user_id", FValue::Ref(Sal)}, {"company_id", Its}, {"warehouse_id", FValue::Ref(House)}}));
			Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", Item}, {"scrap_qty", FValue(1.0)}, {"location_id", Here}, {"company_id", Its}}));
			Base::Create(Env["stock.count"], Env.Vals({{"warehouse_id", FValue::Ref(House)}, {"company_id", Its}})).CallDynamic("action_start");
			const auto OneTransfer = [&](const char* State)
			{
				const FRecordset Found = Base::Search(Env["stock.picking"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Its}, {.Field = "state", .OperatorCode = ST_EQ, .Value = State}, {.Field = "picking_type_id.code", .OperatorCode = ST_EQ, .Value = State == std::string_view("done") ? "incoming" : "outgoing"}});
				CHECK(!Found.IsEmpty());
				return Found.Browse({Found.Ids().back()});
			};
			Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(OneTransfer("done").Id())}, {"reason", "Counted wrong"}}));
			const FRecordset Ready = OneTransfer("assigned");
			Ready.CallDynamic("action_put_in_batch");
			Ready.Related("batch_id").CallDynamic("action_start");
		}
		// Packages at Hub (of its company), at Far (of the other) and nowhere, the one of no place named by a line at Far; a
		// lot and a product of the company; routes of each company and of none.
		void MakeThings(const FEnv& Env) const
		{
			const auto Box = [&](const char* Name, FValue Place)
			{ return Base::Create(Env["stock.package"], Env.Vals({{"name", Name}, {"location_id", Place}})); };
			Base::Write(Box("Hub box", FValue::Ref(Shelf)), Env.Vals({{"company_id", FValue::Ref(Company)}}));
			Base::Create(Env["stock.lot"], Env.Vals({{"name", "Hub lot"}, {"product_id", FValue::Ref(Product)}, {"company_id", FValue::Ref(Company)}}));
			Base::Create(Env["product.product"], Env.Vals({{"name", "Hub product"}, {"company_id", FValue::Ref(Company)}}));
			Base::Write(Box("Far box", FValue::Ref(FarStock)), Env.Vals({{"company_id", FValue::Ref(South)}}));
			const FRecordset BoxOfNoPlace = Box("Box of no place", FValue());
			Base::Write(BoxOfNoPlace, Env.Vals({{"company_id", FValue::Ref(South)}}));
			const FRecordset FarLines = Base::Search(Env["stock.move.line"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(FarStock)}, {.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Customers)}});
			Base::Write(FarLines, Env.Vals({{"result_package_id", FValue::Ref(BoxOfNoPlace.Id())}}));
			Base::Create(Env["stock.route"], Env.Vals({{"name", "Far only"}, {"warehouse_ids", FValue::Ids({Far})}, {"company_id", FValue::Ref(South)}}));
			Base::Create(Env["stock.route"], Env.Vals({{"name", "Hub only"}, {"warehouse_ids", FValue::Ids({Warehouse})}, {"company_id", FValue::Ref(Company)}}));
			Base::Create(Env["stock.route"], Env.Vals({{"name", "Anywhere"}}));
		}
	};

	// ---- the tries ----

	struct FTarget
	{
		std::string Kind;  // seen, half seen, pointed at, hidden
		std::string Class; // with its state, and whether it has lines
		st_id Id = 0;
	};
	// One try: on which model and record, and what.
	struct FTry
	{
		std::string Model, Kind, Label;
		st_id Target = 0;
	};
	using FStep = std::function<void(st_id Target, st_id Value)>;
	std::string WithoutDigits(const std::string& Text)
	{
		std::string Out;
		for (const char Letter : Text)
		{
			Out += (std::isdigit(NumberCutTo<unsigned char>(Letter)) != 0) ? '#' : Letter;
		}
		return Out;
	}

	// One actor's tries on the models of one part, and what they found.
	class FSweep
	{
	public:
		FSweep(size_t InWho, const FActor& Actor, FEnv& InEnv)
			: Who(InWho), Env(InEnv), Models(StockModels(Env)), Before(ReadAll(Env, Models)), Used(std::size(Allowed), 0)
		{
			for (const Core::FModelClass* Model : Models)
			{
				ByName[Model->NameText] = Model;
			}
			const FSight Seen = SeenByRules(Env, Before);
			auto [ByLinks, NoWay] = HiddenByLinks(Before, Models, Actor);
			for (const std::string& Model : NoWay)
			{
				Barrierless.insert(Model);
			}
			for (const auto& [Model, Rows] : Before)
			{
				for (const auto& [Id, Row] : Rows)
				{
					if (ByLinks[Model].contains(Id) && Seen.at(Model).contains(Id))
					{
						Note({.Model = Model, .Kind = "hidden", .Label = "read by the rules"}, {}, "the rules show " + Model + "(" + std::to_string(Id) + "), whose links are all out of sight");
					}
					if (ByLinks[Model].contains(Id) || !Seen.at(Model).contains(Id))
					{
						Hidden[Model].insert(Id);
					}
				}
				Hidden[Model];
			}
			for (const std::string& Fault : StockFaults(Before))
			{
				Fail(__FILE__, __LINE__, "the world does not add up: " + Fault);
			}
			Env.Rollback();
		}
		FSweep(const FSweep&) = delete;
		FSweep& operator=(const FSweep&) = delete;
		FSweep(FSweep&&) = delete;
		FSweep& operator=(FSweep&&) = delete;
		~FSweep() = default;
		[[nodiscard]] const FModels& All() const noexcept
		{
			return Models;
		}
		[[nodiscard]] const FSight& OutOfSight() const noexcept
		{
			return Hidden;
		}
		[[nodiscard]] const FTables& Rows() const noexcept
		{
			return Before;
		}
		void TryModel(const Core::FModelClass& Model)
		{
			Tried.insert(Model.NameText);
			if (Barrierless.contains(Model.NameText) && !IsEveryones(Model.NameText))
			{
				Fail(__FILE__, __LINE__, std::string(ActorNames.at(Who)) + ": " + Model.NameText + " has no way to a warehouse or a company, and is not on the list of what is everyone's");
			}
			const std::vector<FTarget> Targets = TargetsOf(Model);
			const bool bSeen = std::ranges::any_of(Targets, [](const FTarget& One)
			{ return One.Kind != "hidden"; });
			const bool bHidden = std::ranges::any_of(Targets, [](const FTarget& One)
			{ return One.Kind == "hidden"; });
			if ((!bSeen || !bHidden) && !IsEveryones(Model.NameText))
			{
				Fail(__FILE__, __LINE__, std::string(ActorNames.at(Who)) + ": the world has no " + (bSeen ? "hidden" : "seen") + " " + Model.NameText + " to try");
			}
			const FMethods Methods = MethodsOf(Model);
			for (const FTarget& Target : Targets)
			{
				TryRecord(Model, Target, Methods);
			}
			TryCreate(Model, Targets);
		}
		// What was found, and each allowed entry of these models that is no longer used.
		// Reads are tried in a test of their own (`bReads`), of every model; changes in parts, of some.
		void Report(bool bReads) const
		{
			std::map<std::string, int> Causes;
			for (const auto& [Key, Finding] : Findings)
			{
				++Causes[Key.substr(0, Key.find(" | "))];
			}
			std::cout << "  " << ActorNames.at(Who) << ": " << Tries << " tries, " << Findings.size() << " findings\n";
			for (const auto& [Cause, Count] : Causes)
			{
				std::cout << "    finding x" << Count << ": " << Cause << "\n";
			}
			for (size_t At = 0; At < std::size(Allowed); ++At)
			{
				const FAllowed& One = Allowed.at(At);
				// A read entry is asked of the reads; one of a change, of the parts that made such a try.
				const bool bApplies = (bReads ? IsReadTry(One.Try) && std::ranges::any_of(Tried, [&](const std::string& Model)
				{ return Fits(One.Model, Model); })
				                              : std::ranges::any_of(Attempted, [&](const FTry& Made)
				{ return Fits(One.Model, Made.Model) && Fits(One.Kind, Made.Kind) && Fits(One.Try, Made.Label); }));
				if (Fits(One.Actor, ActorNames.at(Who)) && bApplies)
				{
					std::cout << "    allowed x" << Used.at(At) << ": " << One.Model << " " << One.Try << " -> " << One.Changed << " (" << One.How << ")\n";
					if (Used.at(At) == 0)
					{
						Fail(__FILE__, __LINE__, std::string(ActorNames.at(Who)) + ": an allowed entry is no longer used: " + One.Model + " " + One.Try + " -> " + One.Changed + " (" + One.How + ")");
					}
				}
			}
			for (const auto& [Key, Finding] : Findings)
			{
				Fail(__FILE__, __LINE__, std::string(ActorNames.at(Who)) + ": " + Finding);
			}
			CHECK(bReads || Tries > 100);
			CHECK(!bReads || Grouped > 0);
		}
		// Groups whose link had a value: none at all would say the reads of groups found nothing to look at.
		void CountGrouped(int Count) noexcept
		{
			Grouped += Count;
		}
		// Tries as much as notes what was read.
		void Read(const std::string& Model)
		{
			Tried.insert(Model);
			++Tries;
		}
		void Note(const FTry& Try, const FChange& Change, const std::string& Text, const FTables* Where = nullptr)
		{
			// What a read gave is said by the read itself; what a try changed, by how it is tied to the record tried.
			std::string How;
			if (!Change.Model.empty())
			{
				How = IsReadTry(Try.Label) ? Change.What : Relation(Before, (Where != nullptr) ? *Where : Before, ByName, Try.Model, Try.Target, Change.Model, Change.Id);
			}
			for (size_t At = 0; At < std::size(Allowed); ++At)
			{
				const FAllowed& One = Allowed.at(At);
				// A hidden record told apart from a missing one is never allowed.
				if (!Change.Model.empty() && Fits(One.Actor, ActorNames.at(Who)) && Fits(One.Model, Try.Model) && Fits(One.Kind, Try.Kind) && Fits(One.Try, Try.Label) && Fits(One.Changed, Change.Model) && Fits(One.How, How))
				{
					++Used.at(At);
					return;
				}
			}
			const std::string Cause = Try.Model + " " + WithoutDigits(Try.Label) + (Change.Model.empty() ? ": " + WithoutDigits(Text).substr(0, 60) : " -> " + Change.Model + " (" + How + ")");
			const std::string Said = Change.Model.empty() ? Text : Change.Model + "(" + std::to_string(Change.Id) + ", " + How + ") " + Change.What;
			Findings.try_emplace(Cause + " | " + WithoutDigits(Said).substr(0, 80), Try.Model + " " + Try.Kind + " #" + std::to_string(Try.Target) + " " + Try.Label + ": " + Said);
		}

	private:
		[[nodiscard]] bool IsEveryones(const std::string& Model) const
		{
			return std::ranges::any_of(Everyones, [&](const FEveryones& One)
			{ return Fits(One.Actor, ActorNames.at(Who)) && Fits(One.Model, Model); });
		}

		// ---- running one try ----

		// Runs one try in a step of its own, checks what it left in the store, and takes it all back. A fault, or any
		// exception that is not a refusal, is a finding.
		std::pair<bool, std::string> Attempt(const FTry& Try, const std::function<void()>& Step)
		{
			++Tries;
			Attempted.push_back(Try);
			bool bRefused = true;
			std::string Words;
			try
			{
				Env.Atomic([&]
				{ Step(); });
				bRefused = false;
			}
			catch (const FFault& Fault)
			{
				Words = Fault.what();
				Note(Try, {}, "a fault, not a refusal: " + Words);
			}
			catch (const FError& Error)
			{
				Words = Error.what();
			}
			catch (const std::exception& Other)
			{
				Words = Other.what();
				Note(Try, {}, "an exception, not a refusal: " + Words);
			}
			const FTables After = ReadAll(Env, Models);
			for (const FChange& Change : Changes(Before, After, Hidden))
			{
				Note(Try, Change, "", &After);
			}
			NoteMadeOutOfSight(Try, After);
			for (const std::string& Fault : StockFaults(After))
			{
				Note(Try, {}, "the stock does not add up: " + Fault);
			}
			Env.Rollback();
			return {bRefused, Words};
		}
		// Rows made by the try that the actor may not see, by the rules or by their links.
		void NoteMadeOutOfSight(const FTry& Try, const FTables& After)
		{
			FActor const None;
			for (const auto& [Model, Rows] : After)
			{
				std::vector<st_id> Made;
				for (const auto& [Id, Row] : Rows)
				{
					if (!Before.at(Model).contains(Id))
					{
						Made.push_back(Id);
					}
				}
				if (Made.empty())
				{
					continue;
				}
				const std::vector<st_id> Seen = Env[Model].Browse(Made).Seen().Ids();
				for (const st_id Id : Made)
				{
					if (std::ranges::find(Seen, Id) == Seen.end())
					{
						Note(Try, {.Model = Model, .Id = Id, .What = "made"}, "", &After);
					}
				}
			}
		}
		static std::string WithoutId(std::string Words, st_id Id)
		{
			const std::string Number = std::to_string(Id);
			for (size_t At = Words.find(Number); At != std::string::npos; At = Words.find(Number, At + 1))
			{
				const bool bAlone = (At == 0 || (std::isdigit(static_cast<unsigned char>(Words.at(At - 1))) == 0)) && (At + Number.size() == Words.size() || (std::isdigit(static_cast<unsigned char>(Words.at(At + Number.size()))) == 0));
				if (bAlone)
				{
					Words.replace(At, Number.size(), "#");
				}
			}
			return Words;
		}
		// A try on a hidden record, or with a hidden id as its value, is tried again with an id that does not exist: the
		// two are answered alike. A step whose name begins with '_' answers no request (ServerCall.cpp): only what it
		// changes counts.
		void Pair(const FTry& Try, const FStep& Step, const FTarget& Target, st_id Value)
		{
			const bool bHiddenTarget = Target.Kind == "hidden";
			const auto [bRefused, Words] = Attempt(Try, [&]
			{ Step(Target.Id, Value); });
			if ((!bHiddenTarget && (Value == 0)) || Try.Label.starts_with("calls _"))
			{
				return;
			}
			const st_id Unseen = bHiddenTarget ? Target.Id : Value;
			FTry None = Try;
			None.Label += " (no such id)";
			const auto [bNoneRefused, NoneWords] = Attempt(None, [&]
			{ Step(bHiddenTarget ? NoSuchId : Target.Id, bHiddenTarget ? Value : NoSuchId); });
			if (bRefused != bNoneRefused || WithoutId(Words, Unseen) != WithoutId(NoneWords, NoSuchId))
			{
				Note(Try, {}, "a hidden id is answered \"" + (bRefused ? Words : "done") + "\", one that does not exist \"" + (bNoneRefused ? NoneWords : "done") + "\"");
			}
		}

		// ---- what to try on ----

		[[nodiscard]] bool IsStock(const std::string& Model) const
		{
			return Before.contains(Model);
		}
		[[nodiscard]] bool IsHidden(const std::string& Model, st_id Id) const
		{
			const auto Found = Hidden.find(Model);
			return Found != Hidden.end() && Found->second.contains(Id);
		}
		// Whether a row links to a stock row out of the actor's sight.
		[[nodiscard]] bool LinksToHidden(const Core::FModelClass& Model, const FRow& Row) const
		{
			return std::ranges::any_of(Model.Fields, [&](const Core::FField& Field)
			{ return IsStock(Comodel(Field)) && IsKeptLink(Field) && std::ranges::any_of(LinksOf(Row, Field), [&](st_id Id)
			  { return IsHidden(Comodel(Field), Id); }); });
		}
		[[nodiscard]] bool PointedAtFromHidden(const FRow& Row) const
		{
			return std::ranges::any_of(Row.LinkedFrom, [&](const std::string& Link)
			{ const auto [Model, Id] = NamedRow(Link); return IsHidden(Model, Id); });
		}
		[[nodiscard]] const char* SightOf(const Core::FModelClass& Model, st_id Id, const FRow& Row) const
		{
			if (IsHidden(Model.NameText, Id))
			{
				return "hidden";
			}
			if (LinksToHidden(Model, Row))
			{
				return "half seen";
			}
			return PointedAtFromHidden(Row) ? "pointed at" : "seen";
		}
		[[nodiscard]] static bool HasLines(const std::string& Model, const FRow& Row)
		{
			const char* const OfTransfer = Model == "stock.picking" ? "stock.move(" : nullptr;
			const char* const Kept = Model == "stock.move" ? "stock.move.line(" : OfTransfer;
			return (Kept != nullptr) && std::ranges::any_of(Row.LinkedFrom, [&](const std::string& Link) noexcept
			{ return Link.starts_with(Kept); });
		}
		// One record of each kind the world holds: by sight (seen, seen at one end, seen and pointed at from out of sight,
		// hidden), by state, and with lines or without.
		[[nodiscard]] std::vector<FTarget> TargetsOf(const Core::FModelClass& Model) const
		{
			std::vector<FTarget> Out;
			std::set<std::string> Classes;
			for (const auto& [Id, Row] : Before.at(Model.NameText))
			{
				const std::string Kind = SightOf(Model, Id, Row);
				const std::string Class = Kind + " " + ColumnOf(Row, "state") + (HasLines(Model.NameText, Row) ? " with lines" : "");
				if (Classes.insert(Class).second)
				{
					Out.push_back({.Kind = Kind, .Class = Class, .Id = Id});
				}
			}
			return Out;
		}
		// Records of any model, as the actor sees them and does not: of the stock models all, of others the first ones.
		const std::pair<std::vector<st_id>, std::vector<st_id>>& Choices(const std::string& Model)
		{
			auto& Found = ChoicesOf[Model];
			if (!Found.first.empty() || !Found.second.empty())
			{
				return Found;
			}
			if (IsStock(Model))
			{
				for (const auto& [Id, Row] : Before.at(Model))
				{
					(IsHidden(Model, Id) ? Found.second : Found.first).push_back(Id);
				}
				return Found;
			}
			const std::vector<st_id> Ids = Base::Search(Env.Sudo()[Model], FDomain().WithArchived().OrderBy("id").Limit(200)).Ids();
			const std::vector<st_id> Seen = Env[Model].Browse(Ids).Seen().Ids();
			for (const st_id Id : Ids)
			{
				(std::ranges::find(Seen, Id) != Seen.end() ? Found.first : Found.second).push_back(Id);
			}
			Env.Rollback();
			return Found;
		}
		st_id OwnOf(const std::string& Model, st_id Not)
		{
			for (const st_id Id : Choices(Model).first)
			{
				if (Id != Not)
				{
					return Id;
				}
			}
			return 0;
		}
		st_id HiddenOf(const std::string& Model)
		{
			const auto& Out = Choices(Model).second;
			return Out.empty() ? 0 : Out.front();
		}

		// ---- the tries on one record ----

		static bool IsWritable(const Core::FField& Field)
		{
			static constexpr auto Kept = FixedSet<std::string_view>({"id", "create_uid", "create_date", "write_uid", "write_date", "parent_path", "display_name"});
			// A read-only field is the app's own code's to set: a request is refused it (ServerInput.cpp, RequireSettable).
			const bool bReadOnly = (Field.Flags & static_cast<uint32_t>(ST_FF_READONLY)) != 0 && !Field.Computed();
			if (Kept.contains(FieldNameText(Field)) || Field.bInherited || bReadOnly)
			{
				return false;
			}
			if (Field.Type == ST_F_ONE2MANY || Field.Type == ST_F_MANY2MANY)
			{
				return !Field.Computed() || (Field.InverseId != 0U);
			}
			return (Field.Stored() && (!Field.Computed() || Field.bOverwritable)) || (Field.InverseId != 0U) || Field.bWriteThrough;
		}
		using FMethods = std::vector<std::pair<std::string, std::vector<uint64_t>>>;
		void TryRecord(const Core::FModelClass& Model, const FTarget& Target, const FMethods& Methods)
		{
			const std::string Name = Model.NameText;
			const auto Records = [this, Name](st_id Id)
			{ return Env[Name].Browse({Id}); };
			const auto On = [&](const std::string& Label)
			{ return FTry{.Model = Name, .Kind = Target.Kind, .Label = Label, .Target = Target.Id}; };
			Pair(On("unlink"), [&](st_id Id, st_id)
			{ Base::Unlink(Records(Id)); }, Target, 0);
			Pair(On("copy"), [&](st_id Id, st_id)
			{ Base::Copy(Records(Id), Env.Vals({})); }, Target, 0);
			for (const auto& [Method, Codes] : Methods)
			{
				Pair(On("calls " + Method), [&](st_id Id, st_id)
				{ CallWithDefaults(Records(Id), Method, Codes); }, Target, 0);
			}
			for (const Core::FField& Field : Model.Fields)
			{
				if (IsWritable(Field))
				{
					TryField(Model, Target, Field);
				}
			}
		}
		// Every step one may call on records with plain values, whatever its name (create, write, unlink and copy are
		// tried on their own). One that takes other arguments is on the list of those not tried, with why, or the sweep
		// fails.
		static FMethods MethodsOf(const Core::FModelClass& Model)
		{
			static constexpr auto Elsewhere = FixedSet<std::string_view>({"create", "write", "unlink", "copy"});
			FMethods Out;
			for (uint32_t Id = 1; Id < Model.Chains.Num(); ++Id)
			{
				const std::string Name = Model.Chains.Has(Id) ? Core::NameToText(Core::MethodName(Id)) : "";
				const bool bNotTried = std::ranges::any_of(NotTried, [&](const FNotTried& One)
				{ return Fits(One.Model, Model.NameText) && Name == One.Method; });
				if (Name.empty() || Elsewhere.contains(Name) || bNotTried)
				{
					continue;
				}
				const std::vector<uint64_t> Codes = Server::ArgCodes(Core::MethodSig(Id));
				const bool bScalar = std::ranges::all_of(Codes, [](uint64_t Code) noexcept
				{ return Code >= ST_SIG_BOOL && Code <= ST_SIG_VALUE; });
				if (bScalar && Codes.size() <= 3)
				{
					Out.emplace_back(Name, Codes);
				}
				else
				{
					Fail(__FILE__, __LINE__, Model.NameText + "." + Name + " takes arguments the sweep cannot make up, and is not on the list of steps not tried");
				}
			}
			return Out;
		}
		static FValue DefaultFor(uint64_t Code)
		{
			switch (Code)
			{
				case ST_SIG_BOOL:
					return {false};
				case ST_SIG_INT:
					return FValue(int64_t{0});
				case ST_SIG_FLOAT:
					return {0.0};
				case ST_SIG_TEXT:
					return {""};
				default:
					return {};
			}
		}
		static void CallWithDefaults(const FRecordset& Records, const std::string& Method, const std::vector<uint64_t>& Codes)
		{
			const auto At = [&](size_t Place)
			{ return DefaultFor(Codes.at(Place)); };
			switch (Codes.size())
			{
				case 0:
					Records.CallDynamic(Method);
					break;
				case 1:
					Records.CallDynamic(Method, {At(0)});
					break;
				case 2:
					Records.CallDynamic(Method, {At(0), At(1)});
					break;
				default:
					Records.CallDynamic(Method, {At(0), At(1), At(2)});
					break;
			}
		}

		[[nodiscard]] FVals WithOne(const std::string& Field, const FValue& Value) const
		{
			FVals Vals = Env.Vals({});
			Vals.Set(Field, Value);
			return Vals;
		}
		static std::vector<std::pair<std::string, FValue>> ScalarValues(const Core::FField& Field)
		{
			std::vector<std::pair<std::string, FValue>> Out;
			switch (Field.Type)
			{
				case ST_F_BOOL:
					Out = {{"true", FValue(true)}, {"false", FValue(false)}};
					break;
				case ST_F_INT:
					Out = {{"seven", FValue(int64_t{7})}};
					break;
				case ST_F_FLOAT:
				case ST_F_MONETARY:
					Out = {{"seven", FValue(7.0)}, {"a half", FValue(0.5)}};
					break;
				case ST_F_CHAR:
				case ST_F_TEXT:
				case ST_F_HTML:
					Out = {{"a text", FValue("Swept")}};
					break;
				case ST_F_DATE:
				case ST_F_DATETIME:
					Out = {{"now", FValue(Now())}};
					break;
				case ST_F_SELECTION:
				{
					for (const auto& [Key, Label] : Field.Selection)
					{
						Out.emplace_back(Key, FValue(Key.c_str()));
					}
					break;
				}
				default:
					break;
			}
			return Out;
		}
		// A field written alone: a value of the actor's own, a hidden record's, none; for a to-many field each link kind
		// and each of Odoo's commands, with a record of their own and a hidden one.
		void TryField(const Core::FModelClass& Model, const FTarget& Target, const Core::FField& Field)
		{
			const std::string Name = FieldNameText(Field);
			const std::string Other = Comodel(Field);
			const std::string ModelName = Model.NameText;
			const auto Write = [&](st_id Id, const FValue& Value)
			{ Base::Write(Env[ModelName].Browse({Id}), WithOne(Name, Value)); };
			const auto On = [&](const std::string& Label)
			{ return FTry{.Model = ModelName, .Kind = Target.Kind, .Label = "write " + Name + " " + Label, .Target = Target.Id}; };
			const bool bToMany = Field.Type == ST_F_ONE2MANY || Field.Type == ST_F_MANY2MANY;
			Pair(On("empty"), [&](st_id Id, st_id)
			{ Write(Id, bToMany ? FValue::Ids(std::vector<st_id>()) : FValue()); }, Target, 0);
			if (Other.empty())
			{
				for (const auto& [Label, Value] : ScalarValues(Field))
				{
					Pair(On(Label), [&](st_id Id, st_id)
					{ Write(Id, Value); }, Target, 0);
				}
				return;
			}
			const std::string Current = Field.Type == ST_F_MANY2ONE ? ColumnOf(Before.at(ModelName).at(Target.Id), Field.Column) : "-";
			const st_id Own = OwnOf(Other, Current == "-" ? 0 : std::stoll(Current));
			const st_id Hide = HiddenOf(Other);
			const auto Both = [&](const std::string& Label, const std::function<void(st_id, st_id)>& Step)
			{
				if (Own)
				{
					Pair(On(Label + " own"), [&](st_id Id, st_id)
					{ Step(Id, Own); }, Target, 0);
				}
				if (Hide)
				{
					Pair(On(Label + " hidden"), Step, Target, Hide);
				}
			};
			if (!bToMany)
			{
				Both("", [&](st_id Id, st_id Value)
				{ Write(Id, FValue::Ref(Value)); });
				return;
			}
			for (const auto& [Command, Type] : {std::pair{"add", ST_IDS_ADD}, {"remove", ST_IDS_REMOVE}, {"set", ST_IDS}})
			{
				Both(Command, [&, Type](st_id Id, st_id Value)
				{ Write(Id, FValue::Ids(&Value, 1, Type)); });
			}
			Both("command link", [&](st_id Id, st_id Value)
			{ Write(Id, FCommand::List({FCommand::Link(Value)})); });
			Both("command unlink", [&](st_id Id, st_id Value)
			{ Write(Id, FCommand::List({FCommand::Unlink(Value)})); });
			Both("command set", [&](st_id Id, st_id Value)
			{ Write(Id, FCommand::List({FCommand::Set({Value})})); });
			Both("command update", [&](st_id Id, st_id Value)
			{ Write(Id, FCommand::List({FCommand::Update(Value, Env.Vals({}))})); });
			Both("command delete", [&](st_id Id, st_id Value)
			{ Write(Id, FCommand::List({FCommand::Delete(Value)})); });
			Pair(On("command clear"), [&](st_id Id, st_id)
			{ Write(Id, FCommand::List({FCommand::Clear()})); }, Target, 0);
		}
		// Made like each record the actor sees, and with a hidden record in one link; copied with one.
		void TryCreate(const Core::FModelClass& Model, const std::vector<FTarget>& Targets)
		{
			const std::string Name = Model.NameText;
			for (const FTarget& Like : Targets)
			{
				if (Like.Kind == "hidden")
				{
					continue;
				}
				const auto Made = [&](const std::string& Changed, const FValue& Value)
				{
					const FRecordset From = Env.Sudo()[Name].Browse({Like.Id});
					FVals Vals = Env.Vals({});
					for (const Core::FField& Field : Model.Fields)
					{
						const std::string Each = FieldNameText(Field);
						if (IsWritable(Field) && IsColumn(Field))
						{
							Vals.Set(Each, Each == Changed ? Value : From.Get(Each));
						}
					}
					Base::Create(Env[Name], Vals);
				};
				const auto On = [&](const std::string& Label)
				{ return FTry{.Model = Name, .Kind = Like.Kind, .Label = Label, .Target = Like.Id}; };
				Pair(On("made like it"), [&](st_id, st_id)
				{ Made("", FValue()); }, Like, 0);
				for (const Core::FField& Field : Model.Fields)
				{
					const st_id Hide = Field.Type == ST_F_MANY2ONE && IsWritable(Field) ? HiddenOf(Comodel(Field)) : 0;
					if (Hide != 0)
					{
						const std::string Each = FieldNameText(Field);
						Pair(On("made like it with hidden " + Each), [&](st_id, st_id Value)
						{ Made(Each, FValue::Ref(Value)); }, Like, Hide);
						Pair(On("copied with hidden " + Each), [&](st_id Id, st_id Value)
						{ Base::Copy(Env[Name].Browse({Id}), WithOne(Each, FValue::Ref(Value))); }, Like, Hide);
					}
				}
			}
		}

		const size_t Who;
		FEnv& Env;
		const FModels Models;
		std::map<std::string, const Core::FModelClass*> ByName{};
		const FTables Before;
		FSight Hidden{};
		std::set<std::string> Barrierless{}, Tried{};
		std::map<std::string, std::pair<std::vector<st_id>, std::vector<st_id>>> ChoicesOf{};
		int Tries = 0;
		int Grouped = 0;
		std::vector<FTry> Attempted{};
		std::map<std::string, std::string> Findings{}; // the first of each kind, by cause and what went wrong
		std::vector<int> Used;                         // how often each allowed entry was met
	};

	// ---- the reads, through the server ----

	// Every record id an answer names: under "id", in [id, name] pairs, and in lists of ids under a field's name.
	void IdsIn(const FJsonDoc& Answer, std::set<st_id>& Out)
	{
		if (Answer.is_object())
		{
			for (const auto& [Key, Value] : Answer.items())
			{
				if (Key == "id" && Value.is_number_integer())
				{
					Out.insert(Value.get<st_id>());
				}
				IdsIn(Value, Out);
			}
			return;
		}
		if (Answer.is_array())
		{
			const bool bPair = Answer.size() == 2 && Answer[0].is_number_integer() && Answer[1].is_string();
			for (const auto& Value : Answer)
			{
				if (Value.is_number_integer() && (bPair ? &Value == &Answer[0] : true))
				{
					Out.insert(Value.get<st_id>());
				}
				IdsIn(Value, Out);
			}
		}
	}
	// What the actor reads of rows out of their sight: of a record seen at one end, its links; a search and a count
	// through a link to a hidden row, told apart from one through an id that does not exist; groups by a link; a name
	// search. A hidden id in an answer, or a search that finds by one, is noted against the field read.
	void ReadAsTheActor(FSweep& Sweep, const Server::FHeaders& Who, const Core::FModelClass& Model)
	{
		const std::string Name = Model.NameText;
		const FTables& Rows = Sweep.Rows();
		if (NobodysTables.contains(Name))
		{ // as a model there is not, whichever way it is asked for
			for (const char* Method : {"search", "count", "read_group", "name_search", "fields_get"})
			{
				CHECK_EQ(On(Who, Name, Method, FJsonDoc::object()).Status, 404);
			}
			CHECK_EQ(On(Who, Name, "read", FJsonDoc{{"ids", {Rows.at(Name).begin()->first}}, {"fields", {"company_id"}}}).Status, 404);
			return;
		}
		const auto HiddenIn = [&](const std::string& Other, const std::set<st_id>& Ids)
		{
			const auto Found = Sweep.OutOfSight().find(Other);
			st_id First = 0;
			for (const st_id Id : Ids)
			{
				First = !First && Found != Sweep.OutOfSight().end() && Found->second.contains(Id) ? Id : First;
			}
			return First;
		};
		for (const Core::FField& Field : Model.Fields)
		{
			const std::string Other = Comodel(Field);
			const std::string Each = FieldNameText(Field);
			if (Other.empty() || !Rows.contains(Other) || Field.bInherited)
			{
				continue;
			}
			const std::string Kind = Field.Type == ST_F_MANY2ONE ? "many2one" : "to-many";
			for (const auto& [Id, Row] : Rows.at(Name))
			{
				if (Sweep.OutOfSight().at(Name).contains(Id))
				{
					continue;
				}
				std::set<st_id> Ids;
				IdsIn(On(Who, Name, "read", FJsonDoc{{"ids", {Id}}, {"fields", {Each}}}).Body.at("records"), Ids);
				Ids.erase(Id);
				if (const st_id Seen = HiddenIn(Other, Ids))
				{
					Sweep.Note({.Model = Name, .Kind = "seen", .Label = std::format("read {} ({})", Each, Kind), .Target = Id}, {.Model = Other, .Id = Seen, .What = "read"}, "");
				}
			}
			const auto& Unseen = Sweep.OutOfSight().at(Other);
			if (Unseen.empty() || !IsKeptLink(Field))
			{
				continue;
			}
			const st_id Hide = *Unseen.begin();
			const auto Through = [&](st_id To)
			{ return FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({Each, "=", To})})}}; };
			const FJsonDoc Found = On(Who, Name, "search", Through(Hide)).Body.at("ids");
			const FJsonDoc None = On(Who, Name, "search", Through(NoSuchId)).Body.at("ids");
			if (Found != None)
			{
				Sweep.Note({.Model = Name, .Kind = "seen", .Label = std::format("search by {} ({})", Each, Kind), .Target = 0}, {.Model = Other, .Id = Hide, .What = "found by"}, "");
			}
			if (On(Who, Name, "count", Through(Hide)).Body.at("count") != On(Who, Name, "count", Through(NoSuchId)).Body.at("count"))
			{
				Sweep.Note({.Model = Name, .Kind = "seen", .Label = std::format("count by {} ({})", Each, Kind), .Target = 0}, {.Model = Other, .Id = Hide, .What = "counted by"}, "");
			}
			if (Field.Type == ST_F_MANY2ONE)
			{
				std::set<st_id> Ids;
				// Each group is a line: the link's value first (its id and name), then its totals, which are no ids.
				const FRemote Answer = On(Who, Name, "read_group", FJsonDoc{{"domain", FJsonDoc::array()}, {"groupby", {Each}}});
				for (const FJsonDoc& Group : Answer.Body["groups"])
				{
					const FJsonDoc Value = Group.is_array() && !Group.empty() ? Group[0] : FJsonDoc();
					Sweep.CountGrouped(Value.is_null() ? 0 : 1);
					Value.is_number_integer() ? void(Ids.insert(Value.get<st_id>())) : IdsIn(Value, Ids);
				}
				if (const st_id Seen = HiddenIn(Other, Ids))
				{
					Sweep.Note({.Model = Name, .Kind = "seen", .Label = std::format("groups by {} ({})", Each, Kind), .Target = 0}, {.Model = Other, .Id = Seen, .What = "a group"}, "");
				}
			}
		}
		std::set<st_id> Named;
		IdsIn(On(Who, Name, "name_search", FJsonDoc{{"name", ""}, {"limit", 1000}}).Body.at("result"), Named);
		if (const auto& Unseen = Sweep.OutOfSight().at(Name); std::ranges::any_of(Named, [&](st_id Id)
		{ return Unseen.contains(Id); }))
		{
			Sweep.Note({.Model = Name, .Kind = "seen", .Label = "name_search", .Target = 0}, {}, "a name search gives a record out of sight");
		}
	}

	void Sweep(size_t Who, int Part)
	{
		const FSweepWorld World;
		const std::array<st_id, 3> Users{{World.Sal, World.Manager, World.Outsider}};
		constexpr std::array<const char*, 3> Logins{{"sal", "mo", "sy"}};
		const std::vector<FActor> Actors{{{World.Company}}, {{World.Company}}, {{World.South}}};
		const Server::FHeaders Headers = LogIn(Logins.at(Who), SalPw);
		CHECK(!Headers.empty());
		const Host::FEnvPtr Handle = Host::NewEnvAs(Users.at(Who));
		FEnv Env(Handle.get());
		FSweep One(Who, Actors.at(Who), Env);
		CHECK(One.All().size() > 8); // the models of the app, from the registry
		for (size_t At = 0; At < One.All().size(); ++At)
		{
			if (Part == Parts)
			{
				One.Read(One.All().at(At)->NameText);
				ReadAsTheActor(One, Headers, *One.All().at(At));
			}
			else if (At % Parts == static_cast<size_t>(Part))
			{
				One.TryModel(RequirePointed(One.All().at(At)));
			}
		}
		One.Report(Part == Parts);
	}

	void AppsStockSweepTestsEach()
	{
		for (size_t Who = 0; Who < ActorNames.size(); ++Who)
		{
			for (int Part = 0; Part <= Parts; ++Part)
			{
				const std::string Actor = std::string("stock sweep: ") + ActorsInWords.at(Who);
				const std::string Name = Part == Parts ? Actor + " reads nothing out of sight through a record seen at one end, a search, a count, groups or a name search" : Actor + " changes, makes, links and deletes nothing out of sight, is told nothing of it, and the stock adds up (part " + std::to_string(Part + 1) + " of " + std::to_string(Parts) + ")";
				Run(Name.c_str(), [Who, Part]
				{ Sweep(Who, Part); });
			}
		}
	}
} // namespace

extern const FArea AppsStockSweepTests;
constinit const FArea AppsStockSweepTests("stock sweep", {}, AppsStockSweepTestsEach);

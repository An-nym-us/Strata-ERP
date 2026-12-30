// What one role may do, put together for the Settings screen to show.
#include "access/RoleRights.h"
#include "access/Access.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <json.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		using FJson = nlohmann::ordered_json;

		// What a role allows and forbids, first by the ids of models and rules, then in the words the screen shows.
		class FRoleSummary
		{
		public:
			FRoleSummary(const Strata::FEnv& InSystemEnv, st_id InRole)
				: SystemEnv(InSystemEnv), Role(InRole)
			{
				FRoleReader Reader(SystemEnv);
				const std::shared_ptr<const FRoleRights> Rights = Reader.RightsOf(Role);
				Sort(Rights->Allow, false);
				Sort(Rights->Forbid, true);
			}
			FRoleSummary(const FRoleSummary&) = delete;
			FRoleSummary& operator=(const FRoleSummary&) = delete;
			FRoleSummary(FRoleSummary&&) = delete;
			FRoleSummary& operator=(FRoleSummary&&) = delete;
			~FRoleSummary() = default;

			[[nodiscard]] std::string Text() const
			{
				FJson ModelsShown = Models();
				FJson RulesShown = Rules();
				const bool bRest = IsAdministrators();
				return FJson{{"models", std::move(ModelsShown)}, {"rules", std::move(RulesShown)}, {"rest", bRest}}.dump();
			}

		private:
			// The operations on one model, as st_perm bits.
			struct FOperations
			{
				uint8_t Allow = 0, Forbid = 0;
			};

			// Puts each thing allowed or forbidden with its model, or with the rules.
			void Sort(const std::set<FItem>& Items, bool bForbid)
			{
				for (const FItem& Item : Items)
				{
					if (Item.Operation == 0U)
					{
						AddRule(Item.Target, bForbid);
						continue;
					}
					FOperations& OnModel = ByModel[Item.Target];
					(bForbid ? OnModel.Forbid : OnModel.Allow) |= Item.Operation;
				}
			}

			void AddRule(st_id RuleRow, bool bForbid)
			{
				const FRecordset Rule = SystemEnv["ir.rule"].Browse({RuleRow}).Exists();
				if (!Rule.IsEmpty())
				{
					RuleLines.insert({std::string(Rule.Related("model_id").Get("name").AsStr()), bForbid, RuleSentence(Owner(SystemEnv.Raw()), RuleRow)});
				}
			}

			// A line for each model something is said of, in the order of the models' names.
			[[nodiscard]] FJson Models() const
			{
				std::map<std::pair<std::string, std::string>, FJson> ByName;
				for (const auto& [ModelRow, OnModel] : ByModel)
				{
					const FRecordset Model = SystemEnv["ir.model"].Browse({ModelRow}).Exists();
					if (Model.IsEmpty())
					{
						continue;
					}
					const std::string Technical(Model.Get("model").AsStr());
					const std::string Label(Model.Get("name").AsStr());
					ByName[{Label, Technical}] = ModelLine(Technical, Label, OnModel);
				}
				FJson Lines = FJson::array();
				for (auto& [Key, Line] : ByName)
				{
					Lines.push_back(std::move(Line));
				}
				return Lines;
			}

			static FJson ModelLine(const std::string& Technical, const std::string& Label, const FOperations& OnModel)
			{
				FJson Line = {{"model", Technical}, {"name", Label}};
				FJson Never = FJson::array();
				for (uint32_t Which = 0; Which < 4; ++Which)
				{
					const auto Bit = NumberAs<uint8_t>(1U << Which);
					Line[Operations.at(Which).second] = (OnModel.Allow & Bit) != 0 && (OnModel.Forbid & Bit) == 0;
					if ((OnModel.Forbid & Bit) != 0)
					{
						Never.push_back(Operations.at(Which).second);
					}
				}
				Line["never"] = std::move(Never);
				return Line;
			}

			[[nodiscard]] FJson Rules() const
			{
				FJson Lines = FJson::array();
				for (const auto& [Model, bForbid, Sentence] : RuleLines)
				{
					Lines.push_back({{"model", Model}, {"text", Sentence}, {"forbid", bForbid}});
				}
				return Lines;
			}

			// An administrator also has every model no role is given anything on.
			[[nodiscard]] bool IsAdministrators() const
			{
				const FRecordset Settings = SystemEnv.Ref("base.group_system", false);
				std::vector<st_id> Held = BasesOf(SystemEnv, Role);
				Held.push_back(Role);
				return !Settings.IsEmpty() && std::ranges::find(Held, Settings.Id()) != Held.end();
			}

			const Strata::FEnv SystemEnv;
			const st_id Role;
			std::map<st_id, FOperations> ByModel{};                           // by the ir.model row
			std::set<std::tuple<std::string, bool, std::string>> RuleLines{}; // by model, the allowing ones first, then by sentence
		};
	} // namespace

	std::string RoleSummary(const Strata::FEnv& SystemEnv, st_id Role)
	{
		return FRoleSummary(SystemEnv, Role).Text();
	}
} // namespace Strata::Core

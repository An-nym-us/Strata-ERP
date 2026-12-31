// How long messages from the website are kept. An editor says so for the whole website; what is done and older is then deleted by
// itself, with the conversation below it. Who sent a message is forgotten after two days, however long the message is kept.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <initializer_list>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "Website"

namespace Website
{
	// How long, in months, as the website keeps it (FWebsite) and the window offers it.
	inline constexpr std::initializer_list<std::pair<std::string_view, std::string_view>> KeepingTimes{{"never", "Until somebody deletes them"}, {"6", "6 months"}, {"12", "12 months"}, {"24", "24 months"}};
} // namespace Website

// The window that asks for it, opened from the menu.
struct FWebsiteMessageKeeping : Strata::TModel<FWebsiteMessageKeeping>
{
	STRATA_MODEL_CLASS(FWebsiteMessageKeeping)
	static constexpr auto _name = "website.message.keeping";
	static constexpr auto _description = "How long messages are kept";
	static constexpr bool _transient = true;

	Strata::FSelection KeepMessages = Selection("keep_messages", Website::KeepingTimes).String("Messages that are done are kept").Required().DefaultFrom("_default_keep_messages");

	Strata::FRecordRule OwnRule = Rule("website_message_keeping_own_rule", LOCTEXT("RuleOwnKeeping", "What the user is choosing"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	// As it is chosen now.
	STRATA_METHOD("_default_keep_messages", DefaultKeepMessages)
	std::string_view DefaultKeepMessages_Implementation();
	// Keeps the choice, as the user.
	STRATA_METHOD("keep_so_long", KeepSoLong)
	bool KeepSoLong_Implementation();
};

#undef LOCTEXT_NAMESPACE

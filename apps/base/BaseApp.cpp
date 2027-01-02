// The built-in "base" app put together: its models and the methods the host adds to them. Its version and summary come from
// app.json, and the build packs the files it lists, as for any app. What users do is in models/res_users.cpp, contacts in
// models/res_partner.cpp, what every model can do in src/records/CommonMethods.cpp, settings in src/settings, roles in src/access.
#include "access/Access.h"
#include "base/BaseParts.h"
#include "basics/AppHandles.h"
#include "records/CommonMethods.h"
#include "settings/Settings.h"
#include "views/Views.h"
#include <base/models/ir_acme.h>
#include <base/models/ir_apart.h>
#include <base/models/ir_attachment.h>
#include <base/models/ir_certificate.h>
#include <base/models/ir_deletion.h>
#include <base/models/ir_follow.h>
#include <base/models/ir_open_page.h>
#include <base/models/ir_outgoing.h>
#include <base/models/ir_secret.h>
#include <base/models/ir_wording.h>

#include "Strata/BaseModels.h"
#include "base/models/ir_actions.h"
#include "base/models/ir_client_screen.h"
#include "base/models/ir_config_parameter.h"
#include "base/models/ir_cron.h"
#include "base/models/ir_filters.h"
#include "base/models/ir_job.h"
#include "base/models/ir_model.h"
#include "base/models/ir_module.h"
#include "base/models/ir_notice.h"
#include "base/models/ir_printer.h"
#include "base/models/ir_rule.h"
#include "base/models/ir_sequence.h"
#include "base/models/ir_setting.h"
#include "base/models/ir_ui_menu.h"
#include "base/models/ir_ui_view.h"
#include "base/models/res_company.h"
#include "base/models/res_company_background.h"
#include "base/models/res_config.h"
#include "base/models/res_country.h"
#include "base/models/res_currency.h"
#include "base/models/res_groups.h"
#include "base/models/res_groups_privilege.h"
#include "base/models/res_partner.h"
#include "base/models/res_users.h"
#include "base/models/res_users_agent.h"
#include "base/models/res_users_passkey.h"
#include "base/models/res_users_password_link.h"
#include "base/models/res_users_session.h"
#include "base/models/res_users_settings.h"
#include "base/models/res_users_twofactor.h"
#include "basics/Values.h"
#include "records/Environment.h"

namespace Strata::Core
{
	void DefineBaseApp(FAppDef& App)
	{
		App.Name = "base";
		App.Version = STRATA_BASE_VERSION; // untested: shown, and compared with nothing
		App.Summary = STRATA_BASE_SUMMARY;
		App.Models.emplace_back();
		FModelDef& ModelDef = App.Models.back();
		ModelDef.App = &App;
		ModelDef.Name = MakePermanentName("base");
		FVal Yes;
		Yes.Type = ST_BOOL;
		Yes.IntValue = 1;
		ModelDef.Attributes.emplace_back(MakePermanentName("abstract"), Yes);
		AddRecordMethods(ModelDef);
	}

	void DefineBaseModels(FAppDef& App)
	{
		DefineCommonMethods(App);
		Strata::FApp AppEnv(AppSide<st_appdef>(&App));
		AppEnv.Register<FResCurrency, FResCurrencyRate, FResCountry, FResCountryState, FResPartner, FResCompany, FResUsers, FResGroupsPrivilege, FResGroups, FResGroupsLimit, FIrModelAccess, FIrRule, FResUsersApikeys, FResUsersSession, FResUsersTwofactor, FResUsersPasskey, FResUsersPasskeyAnswered, FResCompanyBackground, FResUsersPasswordLink, FResUsersAgent, FResUsersAgentApp, FResUsersAgentDeed, FResUsersHistory, FIrModel,
		                FIrModelData, FIrModuleModule, FIrSequence, FIrConfigParameter, FIrSetting, FResConfigSettings, FResUsersSettings, FIrCron, FIrCronTrigger, FIrJob, FIrDeletion, FIrDeletionRecord, FIrFollow, FIrFollower, FIrFilters, FIrAttachment, FIrAttachmentGoing, FIrSecret, FIrOutgoing, FIrApart, FIrCertificate, FIrAcmeAccount, FIrAcmeChallenge, FIrWording, FIrOpenPage, FIrOpenLink, FIrUiView, FIrUiViewChange, FIrActionsActWindow, FIrActionsServer, FIrActionsActUrl, FIrActionsClient, FIrClientScreen, FIrPrinter, FIrPrinterJob, FIrNotice, FIrUiMenu>();
		DefineUserMethods(App);
		DefinePartnerMethods(App);
		DefineLoginAddress(App);
		DefineViewMethods(App);
		DefineAccessMethods(App);
		DefineSettingMethods(App);
	}
} // namespace Strata::Core

// The built-in "base" app put together: its models and the methods the host adds to them. Its version and summary come from
// app.json, and the build packs the files it lists, as for any app. What users do is in models/res_users.cpp, contacts in
// models/res_partner.cpp, what every model can do in src/records/CommonMethods.cpp, settings in src/settings, roles in src/access.
#include <base/models/ir_attachment.h>
#include <base/models/ir_open_page.h>
#include <base/models/ir_acme.h>
#include <base/models/ir_certificate.h>
#include <base/models/ir_deletion.h>
#include <base/models/ir_secret.h>
#include <base/models/ir_wording.h>
#include "access/Access.h"
#include "base/BaseParts.h"
#include "records/CommonMethods.h"
#include "settings/Settings.h"
#include "views/Views.h"

#include "Strata/BaseModels.h"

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
		Strata::FApp AppEnv(reinterpret_cast<st_appdef*>(&App));
		AppEnv.Register<FResCurrency, FResCurrencyRate, FResCountry, FResCountryState, FResPartner, FResCompany, FResUsers, FResGroupsPrivilege, FResGroups, FResGroupsLimit, FIrModelAccess, FIrRule, FResUsersApikeys, FResUsersSession, FResUsersTwofactor, FResUsersPasskey, FResUsersPasskeyAnswered, FResCompanyBackground, FResUsersPasswordLink, FResUsersAgent, FResUsersAgentApp, FResUsersAgentDeed, FResUsersHistory, FIrModel,
		                FIrModelData, FIrModuleModule, FIrSequence, FIrConfigParameter, FIrSetting, FResConfigSettings, FResUsersSettings, FIrCron, FIrCronTrigger, FIrJob, FIrDeletion, FIrDeletionRecord, FIrFilters, FIrAttachment, FIrAttachmentGoing, FIrSecret, FIrCertificate, FIrAcmeAccount, FIrAcmeChallenge, FIrWording, FIrOpenPage, FIrOpenLink, FIrUiView, FIrActionsActWindow, FIrActionsServer, FIrActionsActUrl, FIrActionsClient, FIrPrinter, FIrPrinterJob, FIrNotice, FIrUiMenu>();
		DefineUserMethods(App);
		DefinePartnerMethods(App);
		DefineViewMethods(App);
		DefineAccessMethods(App);
		DefineSettingMethods(App);
	}
} // namespace Strata::Core

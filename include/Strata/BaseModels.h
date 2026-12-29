// Strata/BaseModels.h
//
// The models every database has besides its apps' own: contacts, currencies,
// their rates and companies; users, roles (res.groups), what roles may do
// (ir.model.access, ir.rule), API keys and sessions; the models themselves (ir.model), the ids data
// files give records (ir.model.data), the apps the database knows
// (ir.module.module), sequences, system parameters, scheduled jobs, and what a
// client draws: views, window actions and menus. They carry Odoo's names and
// fields. Include this to use their classes:
//
//   TMany2one<FResCurrency> CurrencyId = Many2one("currency_id", "res.currency");
//   ...
//   Order.Total = Order.CurrencyId->Round(Sum);
//
// They are in apps/base/models, a file for each model under Odoo's name (<base/models/res_partner.h>), as Odoo
// keeps them in odoo/addons/base/models; this one brings in those most apps use.
#pragma once

#include "Model.h"                               // IWYU pragma: export
#include <base/models/ir_actions.h>              // IWYU pragma: export
#include <base/models/ir_client_screen.h>        // IWYU pragma: export
#include <base/models/ir_config_parameter.h>     // IWYU pragma: export
#include <base/models/ir_cron.h>                 // IWYU pragma: export
#include <base/models/ir_filters.h>              // IWYU pragma: export
#include <base/models/ir_job.h>                  // IWYU pragma: export
#include <base/models/ir_model.h>                // IWYU pragma: export
#include <base/models/ir_module.h>               // IWYU pragma: export
#include <base/models/ir_notice.h>               // IWYU pragma: export
#include <base/models/ir_printer.h>              // IWYU pragma: export
#include <base/models/ir_rule.h>                 // IWYU pragma: export
#include <base/models/ir_sequence.h>             // IWYU pragma: export
#include <base/models/ir_setting.h>              // IWYU pragma: export
#include <base/models/ir_ui_menu.h>              // IWYU pragma: export
#include <base/models/ir_ui_view.h>              // IWYU pragma: export
#include <base/models/res_company.h>             // IWYU pragma: export
#include <base/models/res_company_background.h>  // IWYU pragma: export
#include <base/models/res_config.h>              // IWYU pragma: export
#include <base/models/res_country.h>             // IWYU pragma: export
#include <base/models/res_currency.h>            // IWYU pragma: export
#include <base/models/res_groups.h>              // IWYU pragma: export
#include <base/models/res_groups_privilege.h>    // IWYU pragma: export
#include <base/models/res_partner.h>             // IWYU pragma: export
#include <base/models/res_users.h>               // IWYU pragma: export
#include <base/models/res_users_agent.h>         // IWYU pragma: export
#include <base/models/res_users_passkey.h>       // IWYU pragma: export
#include <base/models/res_users_password_link.h> // IWYU pragma: export
#include <base/models/res_users_session.h>       // IWYU pragma: export
#include <base/models/res_users_settings.h>      // IWYU pragma: export
#include <base/models/res_users_twofactor.h>     // IWYU pragma: export

// Changing a screen's XML from debug mode (ServerViewEditor.h). What is wrong with it, and what of it is kept from whom, is
// decided in src/views/OwnChanges.cpp.
#include "server/ServerViewEditor.h"
#include "Strata/Base.h"
#include "models/ModelClass.h"
#include "server/ServerActions.h"
#include "server/ServerDebug.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "views/OwnChanges.h"
#include "views/OwnText.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{
	namespace
	{
		constexpr uint32_t MostHistory = 20; // the latest changes shown of one screen

		class FViewEditor
		{
		public:
			// access: whoever may change views (RequireMayChangeViews in AnswerViewEditor) reads them all
			FViewEditor(FRequest& InRequest, const FJson& In)
				: ClientRequest(InRequest), Model(FindModel(InRequest, TextNeeded(In, "model"))), System(Strata::FEnv(InRequest.Env()->Raw()).Sudo())
			{
				const st_id ViewId = IdUnder(In, "view_id", false);
				Screen = {.ViewId = ViewId, .Type = TextNeeded(In, "view_type")};
				if (ViewId != 0 && TextIn(System["ir.ui.view"].Browse({ViewId}).Exists(), "model") != Model->NameText)
				{ // one that is not there, and one of another model, alike
					RefuseRequest(400, "view " + std::to_string(ViewId) + " is not a view of '" + Model->NameText + "'");
				}
			}
			FViewEditor(const FViewEditor&) = delete;
			FViewEditor& operator=(const FViewEditor&) = delete;
			FViewEditor(FViewEditor&&) = delete;
			FViewEditor& operator=(FViewEditor&&) = delete;
			~FViewEditor() = default;

			[[nodiscard]] FJson Show() const
			{
				const FRecordset Records = ClientRequest.All(Model);
				const Core::FScreenXml Now = Core::ScreenXmlFor(Records, Screen);
				const Core::FScreenXml Shipped = Core::ScreenXmlFor(Records, Screen, {.bOwn = false, .Text = nullptr});
				const FRecordset Changes = ChangesOf(Now);
				FJson Out = {{"id", (Now.Id != 0) ? FJson(Now.Id) : FJson(nullptr)}, {"name", TextIn(Root(Now), "name")}, {"type", Now.Type}};
				Out["arch"] = Changes.IsEmpty() ? std::string() : TextIn(Changes[0], "arch");
				Out["version"] = Changes.IsEmpty() ? st_id{0} : Changes[0].Id();
				Out["whole"] = Now.Whole;
				Out["shipped"] = Shipped.Whole;
				Out["faults"] = FaultsJson(Now.Faults);
				FJson Views = FJson::object();
				for (const st_id Id : Now.Views)
				{
					Views.emplace(std::to_string(Id), FJson{{"name", TextIn(System["ir.ui.view"].Browse({Id}), "name")}, {"app", AppOf(System, Id)}});
				}
				Out["views"] = std::move(Views);
				Out["history"] = History(Changes);
				return Out;
			}

			[[nodiscard]] FJson Try(const std::string& Text) const
			{
				const Core::FScreenXml Tried = Core::ScreenXmlFor(ClientRequest.All(Model), Screen, {.bOwn = true, .Text = &Text});
				FJson Out = {{"faults", FaultsJson(Tried.Faults)}};
				if (Tried.Faults.empty())
				{
					Out["arch"] = Tried.Arch;
					Out["whole"] = Tried.Whole;
				}
				return Out;
			}

			void Save(const std::string& Text, int64_t Version) const
			{
				System.LockKey("changes of a screen: " + Model->NameText); // one after another: each is tried on what the one before it left
				const Core::FScreenXml Tried = Core::ScreenXmlFor(ClientRequest.All(Model), Screen, {.bOwn = true, .Text = &Text});
				if (!Tried.Faults.empty())
				{
					throw FProblem(422, NSLOCTEXT("Server", "ViewHasFaults", "Nothing was saved: something in these changes is wrong.").ToString(), "ValidationError", {{"faults", FaultsJson(Tried.Faults)}});
				}
				const FRecordset Changes = ChangesOf(Tried);
				if ((Changes.IsEmpty() ? 0 : Changes[0].Id()) != Version)
				{
					RefuseChangedMeanwhile(Changes);
				}
				Core::KeepOwnChanges(ClientRequest.All(FindModel(ClientRequest, "ir.ui.view")), {.Model = Model->NameText, .Type = Tried.Type}, Tried, Text);
				ClientRequest.KeepChanges();
			}

		private:
			FRequest& ClientRequest;
			FModelClass* Model;
			Strata::FEnv System; // access: Settings alone get here (AnswerViewEditor), who read and change every view anyway
			Core::FAskedScreen Screen{};

			static std::string TextNeeded(const FJson& In, const char* Key)
			{
				const std::string* const Text = TextUnder(In, Key);
				if (Text == nullptr)
				{
					RefuseRequest(400, R"("model" and "view_type" are texts, like "res.partner" and "form")");
				}
				return *Text;
			}

			[[nodiscard]] FRecordset Root(const Core::FScreenXml& Of) const
			{
				return Of.Id != 0 ? System["ir.ui.view"].Browse({Of.Id}) : System["ir.ui.view"];
			}

			// What was changed of this screen, the latest first.
			[[nodiscard]] FRecordset ChangesOf(const Core::FScreenXml& Of) const
			{
				return Base::Search(System["ir.ui.view.change"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model->NameText}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Of.Type}, {.Field = "view_id", .OperatorCode = ST_EQ, .Value = Of.Id != 0 ? FValue::Ref(Of.Id) : FValue()}}.OrderBy("id desc").Limit(MostHistory));
			}

			static FJson FaultsJson(const std::vector<Core::FViewFault>& Faults)
			{
				FJson Out = FJson::array();
				for (const Core::FViewFault& One : Faults)
				{
					Out.push_back({{"line", One.Line}, {"column", One.Column}, {"change", One.Change}, {"why", One.Why}});
				}
				return Out;
			}

			// Read as the person: who and when as any record says it.
			[[nodiscard]] FJson History(const FRecordset& Changes) const
			{
				if (Changes.IsEmpty())
				{
					return FJson::array();
				}
				return DoRead(ClientRequest, FindModel(ClientRequest, "ir.ui.view.change"), {{"ids", Changes.Ids()}, {"fields", {"create_uid", "create_date", "arch"}}})["records"];
			}

			[[noreturn]] void RefuseChangedMeanwhile(const FRecordset& Changes) const
			{
				FJson Details = FJson::object();
				if (!Changes.IsEmpty())
				{
					const FJson Last = History(Changes)[0];
					Details = {{"who", Last["create_uid"]}, {"when", Last["create_date"]}};
				}
				throw FProblem(409, NSLOCTEXT("Server", "ViewChangedMeanwhile", "Somebody else changed this screen since you opened it.").ToString(), "ChangedMeanwhile", std::move(Details));
			}
		};

		void RequireMayChangeViews(const FRequest& ClientRequest)
		{
			if (!IsAdministrator())
			{
				RefuseRequest(403, "a screen's XML is changed by Settings alone");
			}
			ClientRequest.All(FindModel(ClientRequest, "ir.ui.view")).CheckAccess(EPerm::Write);
		}
	} // namespace

	FJson AnswerViewEditor(FRequest& ClientRequest, const std::string& Asked, const FJson& In)
	{
		RequireMayChangeViews(ClientRequest);
		const bool bSave = Asked == "save";
		const bool bText = bSave || Asked == "try";
		if (bSave)
		{
			RefuseUnknownKeys(In, {"model", "view_type", "view_id", "context", "arch", "version"}, "debug/view/save");
		}
		else if (bText)
		{
			RefuseUnknownKeys(In, {"model", "view_type", "view_id", "context", "arch"}, "debug/view/try");
		}
		else
		{
			RefuseUnknownKeys(In, {"model", "view_type", "view_id", "context"}, "debug/view");
		}
		const FViewEditor Editor(ClientRequest, In);
		if (!bText)
		{
			return Editor.Show();
		}
		const std::string* const Text = TextUnder(In, "arch");
		if (Text == nullptr)
		{
			RefuseRequest(400, R"("arch" is the text of the changes; an empty one takes them back)");
		}
		if (bSave)
		{
			if (!In.contains("version") || !In["version"].is_number_integer())
			{
				RefuseRequest(400, "\"version\" is the one the screen was shown with");
			}
			Editor.Save(*Text, In["version"].get<int64_t>());
			return Editor.Show();
		}
		return Editor.Try(*Text);
	}

} // namespace Strata::Server

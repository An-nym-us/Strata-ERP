// What the tests of Studio share: changes as its editor writes them, a screen asked where its elements are, and a company whose
// contact form is arranged; two who work at the same moment; and a role that goes.
#pragma once

#include "Harness.h"
#include "worlds/LoginWorld.h"

#include <pugixml.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace StudioTests
{
	// ---- changes, as the editor writes them ----

	inline FJsonDoc ElementAt(const char* Tag, const std::string& Name = "", int Nth = 1)
	{
		FJsonDoc Place{{"tag", Tag}, {"nth", Nth}};
		if (!Name.empty())
		{
			Place["name"] = Name;
		}
		return Place;
	}
	inline FJsonDoc FieldAt(const std::string& Name)
	{
		return ElementAt("field", Name);
	}
	// The list of the lines a field of a form holds, and a column of it.
	inline FJsonDoc ListAt(const std::string& Lines)
	{
		return FJsonDoc{{"tag", "list"}, {"lines", Lines}, {"nth", 1}};
	}
	inline FJsonDoc ColumnAt(const std::string& Lines, const std::string& Name)
	{
		return FJsonDoc{{"tag", "field"}, {"name", Name}, {"lines", Lines}, {"nth", 1}};
	}
	inline FJsonDoc MoveTo(const FJsonDoc& What, const char* Where, const FJsonDoc& Target)
	{
		return FJsonDoc{{"do", "move"}, {"what", What}, {"where", Where}, {"at", Target}};
	}
	inline FJsonDoc AddTo(const std::string& Tag, const std::string& Name, const char* Where, const FJsonDoc& Target)
	{
		return FJsonDoc{{"do", "add"}, {"new", {{"tag", Tag}, {"name", Name}}}, {"where", Where}, {"at", Target}};
	}
	inline FJsonDoc Without(const std::string& Field)
	{
		return FJsonDoc{{"do", "remove"}, {"what", FieldAt(Field)}};
	}
	// A new filter of a search, with rules or by what it groups.
	inline FJsonDoc NewFilter(const std::string& Name, const FJsonDoc& Rules)
	{
		FJsonDoc Out = AddTo("filter", Name, "inside", ElementAt("search"));
		Out["new"][Rules.is_string() ? "group_by" : "conditions"] = Rules;
		return Out;
	}
	inline FJsonDoc SetAttribute(const FJsonDoc& What, const char* Attribute, const std::string& Value)
	{
		return FJsonDoc{{"do", "set"}, {"what", What}, {"attribute", Attribute}, {"value", Value}};
	}
	inline FJsonDoc KeepTo(const FJsonDoc& What, const FStrings& Roles)
	{
		return FJsonDoc{{"do", "roles"}, {"what", What}, {"roles", Roles}};
	}
	// "invisible": shown only when these rules hold; "required", "readonly": so when they do. `Rules`: as JSON.
	inline FJsonDoc OnlyWhen(const FJsonDoc& What, const char* Attribute, const std::string& Rules)
	{
		return FJsonDoc{{"do", "when"}, {"what", What}, {"attribute", Attribute}, {"rules", FJsonDoc::parse(Rules)}};
	}
	inline FJsonDoc PhoneFirst()
	{
		return FJsonDoc::array({MoveTo(FieldAt("phone"), "before", FieldAt("email"))});
	}
	inline FJsonDoc EmailCalled(const std::string& Label)
	{
		return FJsonDoc::array({SetAttribute(FieldAt("email"), "string", Label)});
	}

	// The XML of a view that calls what stands at this place of another view otherwise.
	inline std::string CallingIt(const std::string& Place, const std::string& Label)
	{
		return "<xpath expr=\"" + Place + R"(" position="attributes"><attribute name="string">)" + Label + "</attribute></xpath>";
	}

	// ---- screens, as a client gets them ----

	// A screen's XML, asked where its elements are. A list inside a field is another model's, and is not looked into.
	class FReadScreen
	{
	public:
		explicit FReadScreen(const std::string& Arch)
		{
			CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		}
		FReadScreen(const FReadScreen&) = delete;
		FReadScreen& operator=(const FReadScreen&) = delete;
		FReadScreen(FReadScreen&&) = delete;
		FReadScreen& operator=(FReadScreen&&) = delete;
		~FReadScreen() = default;
		[[nodiscard]] pugi::xml_node Element(const std::string& Name, const std::string& Tag = "field") const
		{
			return Document.select_node(("//" + Tag + "[@name='" + Name + "' and not(ancestor::field)]").c_str()).node();
		}
		[[nodiscard]] bool Shows(const std::string& Name) const
		{
			return !Element(Name).empty();
		}
		// What holds an element and what stands before it there: "contact/email", "contact/-" for the first in its group.
		[[nodiscard]] std::string PlaceOf(const std::string& Name, const std::string& Tag = "field") const
		{
			const pugi::xml_node Node = Element(Name, Tag);
			return (Node != nullptr) ? CalledIn(Node.parent()) + "/" + CalledIn(Node.previous_sibling()) : std::string("nowhere");
		}
		std::string AttributeOf(const std::string& Name, const char* Attribute, const std::string& Tag = "field") const
		{
			return Element(Name, Tag).attribute(Attribute).value();
		}
		// An attribute of the screen's outermost element.
		std::string Drawn(const char* Attribute) const
		{
			return Document.document_element().attribute(Attribute).value();
		}
		[[nodiscard]] size_t FieldCount() const
		{
			return Document.select_nodes("//field[not(ancestor::field)]").size();
		}
		size_t CountOf(const char* Tag) const
		{
			return Document.select_nodes((std::string("//") + Tag).c_str()).size();
		}

	private:
		pugi::xml_document Document{};

		// An element by its name, or by its kind when it has none.
		static std::string CalledIn(const pugi::xml_node& Node)
		{
			const std::string Name = Node.attribute("name").value();
			if (!Node)
			{
				return "-";
			}
			return Name.empty() ? Node.name() : Name;
		}
	};

	// ---- two at the same moment ----

	// Runs what is due, as the server does once the change of an app is saved: only then Studio tells of the screens.
	inline void RunWhatIsDue()
	{
		std::string Problems;
		Strata::Host::RunDueJobs(Problems);
		CHECK_EQ(Problems, std::string());
	}

	// What Studio told whoever looks after the settings, one after the other; empty for nothing.
	inline std::string Notices()
	{
		RunWhatIsDue();
		std::string Out;
		AsSystem([&](Strata::FEnv& Env)
		{
			for (const Strata::FRecordset&& Notice : Strata::Base::Search(Env["ir.notice"], {{.Field = "kind", .OperatorCode = ST_EQ, .Value = "studio"}}))
			{
				Out += std::string(Notice.Get("name").AsStr()) + "\n";
			}
		});
		return Out;
	}
	// What such words say has no place on a screen any more: "Post code, a button".
	inline std::string LostIn(const std::string& Told)
	{
		const std::string Before = "has no place on it any more: ";
		const size_t From = Told.find(Before);
		return From == std::string::npos ? Told : Told.substr(From + Before.size(), Told.find(". If that was", From) - From - Before.size());
	}

	// What `Second` is told, or why it was refused, who asks while the work `First` does is not committed yet, and has to wait
	// until it is. `One`, `Other`: the users they work as.
	inline std::string AnswerBehind(st_id One, st_id Other, const std::function<void(const Strata::FEnv&)>& First, const std::function<std::string(const Strata::FEnv&)>& Second)
	{
		const Strata::Host::FEnvPtr MineHandle = Strata::Host::NewEnvAs(One);
		const Strata::Host::FEnvPtr TheirsHandle = Strata::Host::NewEnvAs(Other);
		const Strata::FEnv Mine(MineHandle.get());
		const Strata::FEnv Theirs(TheirsHandle.get());
		First(Mine);
		std::string Told;
		std::atomic<bool> bAnswered = false;
		std::thread Asking([&]
		{
			try
			{
				Told = Second(Theirs);
				Theirs.Commit();
			}
			catch (const Strata::FError& Problem)
			{
				Told = Problem.what();
			}
			bAnswered = true;
		});
		std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
		const bool bWaited = !bAnswered;
		Mine.Commit();
		Asking.join();
		CHECK(bWaited);
		return Told;
	}
	inline st_id UserCalled(const char* Login)
	{
		st_id Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{ Out = Strata::Base::Search(Env["res.users"], Strata::FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}).Id(); });
		return Out;
	}

	// ---- a role that goes ----

	// A role an app exports as "own.night".
	inline FStrings NightRole()
	{
		return {"own.night"};
	}
	inline st_id MakeNight()
	{
		st_id Out = 0;
		AsSystem([&](Strata::FEnv& Env)
		{
			Out = Strata::Base::Create(Env["res.groups"], Env.Vals({{"name", "Night shift"}})).Id();
			Strata::Base::Create(Env["ir.model.data"], Env.Vals({{"module", "own"}, {"name", "night"}, {"model", "res.groups"}, {"res_id", Out}}));
			Env.Commit();
		});
		return Out;
	}

	// ---- rights that are taken away, or count somewhere only ----

	inline void GiveRole(const Strata::FEnv& Env, const char* Login, st_id Role)
	{
		Strata::Base::Write(Strata::Base::Search(Env["res.users"], Strata::FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}), Env.Vals({{"group_ids", Strata::FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
	}
	// Gives somebody a role that forbids them to change views, whatever their others allow.
	inline void ForbidViews(const char* Login)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			const st_id Careful = Strata::Base::Create(Env["res.groups"], Env.Vals({{"name", "No views"}})).Id();
			Strata::Base::Create(Env["ir.model.access"], Env.Vals({{"name", "No views"}, {"model_id", Strata::FValue::Ref(Env.Ref("base.model_ir_ui_view").Id())}, {"group_id", Strata::FValue::Ref(Careful)}, {"mode", "forbid"}, {"perm_write", true}}));
			GiveRole(Env, Login, Careful);
			Env.Commit();
		});
	}
	// The window of contacts, and a condition that names what only sellers are told of a contact.
	inline constexpr const char* Partners = "contacts.action_partners";
	inline constexpr const char* OfBuyers = "[('sale_order_count', '>=', 0)]";
	// From now on that window is not there for Ada, who may read contacts and does not sell.
	inline void KeepPartnersToSellers()
	{
		AsSystem([](Strata::FEnv& Env)
		{
			Strata::Base::Write(Env.Ref(Partners), Env.Vals({{"domain", OfBuyers}}));
			Env.Commit();
		});
	}
	// Makes a second company, in which somebody works as well, and gives them a role that counts there alone. Gives its number.
	inline st_id MakeWest(const char* Login, st_id Role)
	{
		MultiCompany(true);
		st_id West = 0;
		AsSystem([&](Strata::FEnv& Env)
		{
			West = Strata::Base::Create(Env["res.company"], Env.Vals({{"name", "West"}, {"currency_id", Strata::FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
			const Strata::FRecordset User = Strata::Base::Search(Env["res.users"], Strata::FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}});
			Strata::Base::Write(User, Env.Vals({{"company_ids", Strata::FValue::Ids(&West, 1, ST_IDS_ADD)}}));
			GiveRole(Env, Login, Role);
			Strata::Base::Create(Env["res.groups.limit"], Env.Vals({{"user_id", Strata::FValue::Ref(User.Id())}, {"group_id", Strata::FValue::Ref(Role)}, {"company_ids", Strata::FValue::Ids({West})}}));
			Env.Commit();
		});
		return West;
	}
	// Works in these companies from now on, the first of them the current one.
	inline void WorkIn(const Strata::Server::FHeaders& Who, std::initializer_list<st_id> Companies)
	{
		CHECK_EQ(AskAs(Who, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList(Companies)}}).Status, 200);
	}

	// ---- the world ----

	// A company that sells, whose contact form is arranged: `Admin` and `Ada` look after the settings, `Seller` (sal) sells.
	struct FStudioWorld : FLoginWorld
	{
		st_id Form = 0, OrderForm = 0, FormOfSale = 0; // a contact's form, an order's, and the view with which sale changes the first
		std::string AdminName{};
		Strata::Server::FHeaders Admin{}, Ada{}, Seller{};

		explicit FStudioWorld(const FStrings& Apps = {"sale", "studio"}) noexcept(false)
			: FLoginWorld(true, Apps)
		{
			AsSystem([&](Strata::FEnv& Env)
			{
				Form = Env.Ref("contacts.view_partner_form").Id();
				OrderForm = Env.Ref("sale.view_order_form").Id();
				FormOfSale = Env.Ref("sale.view_partner_form_sale").Id();
				AdminName = std::string(Env.Ref("base.user_admin").Get("name").AsStr());
				Strata::Base::Create(Env["res.users"], Env.Vals({{"name", "Ada"},
				                                                 {"login", "ada"},
				                                                 {"password", "ada's own password"},
				                                                 {"group_ids", Strata::FValue::Ids({Env.Ref("base.group_system").Id()})},
				                                                 {"company_id", Strata::FValue::Ref(Company)},
				                                                 {"company_ids", Strata::FValue::Ids({Company})}}));
				Env.Commit();
			});
			Admin = LogIn("admin", AdminPw);
			Ada = LogIn("ada", "ada's own password");
			Seller = LogIn("sal", SalPw);
			CHECK(!Admin.empty() && !Ada.empty() && !Seller.empty());
		}
		FStudioWorld(const FStudioWorld&) = delete;
		FStudioWorld& operator=(const FStudioWorld&) = delete;
		FStudioWorld(FStudioWorld&&) = delete;
		FStudioWorld& operator=(FStudioWorld&&) = delete;
		~FStudioWorld() = default;

		// Somebody who works here, may read contacts and does not sell: made, and logged in.
		[[nodiscard]] Strata::Server::FHeaders Colleague() const
		{
			AsSystem([&](Strata::FEnv& Env)
			{
				Strata::Base::Create(Env["res.users"], Env.Vals({{"name", "Cas"}, {"login", "cas"}, {"password", "cas's own password"}, {"group_ids", Strata::FValue::Ids({Env.Ref("base.group_user").Id()})}, {"company_id", Strata::FValue::Ref(Company)}, {"company_ids", Strata::FValue::Ids({Company})}}));
				Env.Commit();
			});
			return LogIn("cas", "cas's own password");
		}

		static FRemote Ask(const Strata::Server::FHeaders& Who, const std::string& Method, const FJsonDoc& Arguments)
		{
			return On(Who, "studio.screen", "call/" + Method, FJsonDoc{{"args", Arguments}});
		}
		// `View` 0: the contact form, here and below.
		// The mark of the draft this person has; the state of the screen, which a first draft is begun with, for none.
		[[nodiscard]] FJsonDoc MarkOf(const Strata::Server::FHeaders& Who, st_id View = 0) const
		{
			const FRemote Work = Ask(Who, "work_on", FJsonDoc::array({(View != 0) ? View : Form}));
			const FJsonDoc Read = Work.Status == 200 ? FJsonDoc::parse(Work.Body["result"].get<std::string>()) : FJsonDoc{{"draft", nullptr}, {"state", ""}};
			return Read.at("draft").is_null() ? Read.at("state") : Read.at("draft").at("mark");
		}
		// Whether the draft they have now is thrown away.
		FJsonDoc Drop(const Strata::Server::FHeaders& Who) const
		{
			return Ask(Who, "drop_draft", FJsonDoc::array({Form, MarkOf(Who)})).Body.at("result");
		}
		FRemote Keep(const Strata::Server::FHeaders& Who, const std::string& Content, int64_t Based = 0, st_id View = 0) const
		{
			return Ask(Who, "keep_draft", FJsonDoc::array({(View != 0) ? View : Form, Content, Based, MarkOf(Who, View)}));
		}

		[[nodiscard]] FRemote PublishDraft(const Strata::Server::FHeaders& Who, int64_t Based, const std::string& Note = "", st_id View = 0) const
		{
			return Ask(Who, "publish", FJsonDoc::array({(View != 0) ? View : Form, Note, Based}));
		}
		// Keeps a draft of these changes and publishes it, which must go well: the number it got.
		[[nodiscard]] int64_t Publish(const Strata::Server::FHeaders& Who, const FJsonDoc& Changes, int64_t Based, const std::string& Note = "", st_id View = 0) const
		{
			CHECK_EQ(Keep(Who, Changes.dump(), Based, View).Error(), std::string());
			const FRemote Made = PublishDraft(Who, Based, Note, View);
			CHECK_EQ(Made.Error(), std::string());
			return Made.Status == 200 ? Made.Body["result"].get<int64_t>() : 0;
		}
		// What there is to work on, for this person.
		[[nodiscard]] FJsonDoc WorkOf(const Strata::Server::FHeaders& Who, st_id View = 0) const
		{
			const FRemote Got = Ask(Who, "work_on", FJsonDoc::array({(View != 0) ? View : Form}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc::object();
		}
		// The number of a view by the name its app gave it.
		static st_id ViewCalled(const char* Name)
		{
			st_id Out = 0;
			AsSystem([&](Strata::FEnv& Env)
			{ Out = Env.Ref(Name).Id(); });
			return Out;
		}
		// Makes a view of an app's: one that changes the screen `From`, is made out of it ("primary"), or stands by itself (0).
		static st_id MakeView(const Strata::FEnv& Env, st_id From, const std::string& Arch, const char* Type = "form", int64_t Priority = 99, const char* Mode = "extension", const char* Model = "res.partner")
		{
			return Strata::Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "an app's"}, {"model", Model}, {"type", Type}, {"mode", (From != 0) ? Mode : "primary"}, {"priority", Priority}, {"inherit_id", (From != 0) ? Strata::FValue::Ref(From) : Strata::FValue()}, {"arch_db", Arch}})).Id();
		}
		// The same of a contact, saved: the first of its kind that people get, or a change of `From`.
		static st_id AddOf(const char* Type, st_id From, const std::string& Arch)
		{
			st_id Made = 0;
			AsSystem([&](Strata::FEnv& Env)
			{
				Made = MakeView(Env, From, Arch, Type, 1);
				Env.Commit();
			});
			return Made;
		}
		// Adds a form of an app's to the views: one that changes the form `From`, or, "primary", is made out of it.
		static st_id AddView(st_id From, const std::string& Arch, const char* Mode = "extension", const char* Model = "res.partner", int64_t Priority = 99)
		{
			st_id Made = 0;
			AsSystem([&](Strata::FEnv& Env)
			{
				Made = MakeView(Env, From, Arch, "form", Priority, Mode, Model);
				Env.Commit();
			});
			return Made;
		}
		// Adds a layer of an app's to a view: what comes after Studio's changes, as its number is higher.
		static st_id AddLayer(st_id To, const std::string& Arch, const std::string& Name = "afterwards", const char* Model = "res.partner", int64_t Priority = 1000001)
		{
			st_id Made = 0;
			AsSystem([&](Strata::FEnv& Env)
			{
				Made = Strata::Base::Create(Env["ir.ui.view"], Env.Vals({{"name", Name}, {"model", Model}, {"type", "form"}, {"mode", "extension"}, {"layer", true}, {"priority", Priority}, {"inherit_id", Strata::FValue::Ref(To)}, {"arch_db", Arch}})).Id();
				Env.Commit();
			});
			return Made;
		}
		// What one of the methods that answer in JSON says of these changes, which must go well.
		[[nodiscard]] FJsonDoc Told(const char* Method, const FJsonDoc& Changes, st_id View = 0) const
		{
			const FRemote Got = Ask(Admin, Method, FJsonDoc::array({(View != 0) ? View : Form, Changes.dump()}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc();
		}
		static void TakeAway(const char* Model, st_id Id)
		{
			AsSystem([&](Strata::FEnv& Env)
			{
				Strata::Base::Unlink(Env[Model].Browse({Id}));
				Env.Commit();
			});
		}
		[[nodiscard]] FRemote LookAt(const std::string& Content) const
		{
			return Ask(Admin, "look", FJsonDoc::array({Form, Content}));
		}
		// Those of these changes `Who` goes on with, which must go well.
		[[nodiscard]] FJsonDoc FittingOf(const Strata::Server::FHeaders& Who, const FJsonDoc& Changes) const
		{
			const FRemote Got = Ask(Who, "fitting", FJsonDoc::array({Form, Changes.dump()}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc();
		}
		// Those of a few fields of the contact form this person does not see.
		static std::string HiddenFrom(const Strata::Server::FHeaders& Who)
		{
			const FReadScreen Screen(ScreenOf(Who));
			std::string Out;
			for (const char* Field : {"kind", "email", "phone", "vat", "lang", "tag_ids"})
			{
				Out += Screen.Shows(Field) ? std::string() : std::string(Field) + " ";
			}
			return Out;
		}
		// The contact form as it would be with these changes, which must go well.
		std::string Look(const FJsonDoc& Changes) const
		{
			const FRemote Got = LookAt(Changes.dump());
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<std::string>() : std::string("<form/>");
		}
		// The screen this person gets when they open a record of the model.
		static std::string ScreenOf(const Strata::Server::FHeaders& Who, const char* Model = "res.partner", const char* Type = "form")
		{
			const FRemote Got = On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Type})})}});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["views"][Type]["arch"].get<std::string>() : std::string("<form/>");
		}
		// Every method the editor calls about a thing, with arguments it takes.
		static std::vector<std::pair<std::string, FJsonDoc>> CallsAbout(st_id View)
		{
			return {{"work_on", FJsonDoc::array({View})},
			        {"look", FJsonDoc::array({View, "[]"})},
			        {"fitting", FJsonDoc::array({View, "[]"})},
			        {"screens_to_open", FJsonDoc::array({View})},
			        {"filters_at_start", FJsonDoc::array({View})},
			        {"button_choices", FJsonDoc::array({View})},
			        {"needed_by", FJsonDoc::array({View, "[]"})},
			        {"who_may", FJsonDoc::array({View})},
			        {"after", FJsonDoc::array({View, "[]"})},
			        {"written", FJsonDoc::array({View, "[]"})},
			        {"keep_draft", FJsonDoc::array({View, "[]", 0, ""})},
			        {"publish", FJsonDoc::array({View, "", 0})},
			        {"drop_draft", FJsonDoc::array({View, ""})},
			        {"content_of", FJsonDoc::array({View, 1})}};
		}
		// How many views of Studio's own there are, and how many drafts and versions.
		static int64_t LayerCount()
		{
			int64_t Out = 0;
			AsSystem([&](Strata::FEnv& Env)
			{ Out = Strata::Base::SearchCount(Env["ir.ui.view"], Strata::FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.layer"}}.WithArchived()); });
			return Out;
		}
		// The one view of Studio's own there is: its number, its XML and when it was last written.
		struct FLayer
		{
			st_id Id = 0;
			std::string Arch{};
			int64_t Written = 0;
		};
		static FLayer OnlyLayer()
		{
			FLayer Out;
			AsSystem([&](Strata::FEnv& Env)
			{
				const Strata::FRecordset Layer = Strata::Base::Search(Env["ir.ui.view"], Strata::FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.layer"}});
				Out = {.Id = Layer.Id(), .Arch = std::string(Layer.Get("arch_db").AsStr()), .Written = Layer.Get("write_date").AsDatetime().Micros};
			});
			return Out;
		}
		static int64_t VersionCount()
		{
			int64_t Out = 0;
			AsSystem([&](Strata::FEnv& Env)
			{ Out = Strata::Base::SearchCount(Env["studio.screen"], Strata::FDomain()); });
			return Out;
		}
		// The views as the apps ship them, all that is kept of them.
		static std::map<std::string, std::string> ShippedViews()
		{
			std::map<std::string, std::string> Out;
			AsSystem([&](Strata::FEnv& Env)
			{
				for (const Strata::FRecordset&& View : Strata::Base::Search(Env["ir.ui.view"], Strata::FDomain().WithArchived()))
				{
					if (View.Get("key").IsNull() || View.Get("key").AsStr() != "studio.layer")
					{
						Out[std::to_string(View.Id())] = std::string(View.Get("arch_db").AsStr()) + " " + std::to_string(View.Get("priority").AsInt()) + " " +
						                                 std::to_string(View.Get("write_date").AsDatetime().Micros);
					}
				}
			});
			return Out;
		}
	};
} // namespace StudioTests

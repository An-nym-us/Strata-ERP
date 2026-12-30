// A field that links to one record of any of several models (Reference): what it holds, what becomes
// of it when that record goes, and that it is no way to a record the user may not see.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "models/Field.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

struct FTPin : TModel<FTPin>
{
	STRATA_MODEL_CLASS(FTPin)
	static constexpr auto _name = "t.pin";
	static constexpr auto _description = "Pin";

	FChar Name = Char("name");
	FReference AboutId = Reference("about_id", {{"res.partner", "Contact"}, {"t.pinned", "Pinned"}, {"ir.config_parameter", "Setting"}}).String("About");
	FChar Note = Char("note");
	FJson Facts = Json("facts");

	STRATA_ONCHANGE("_onchange_note", OnchangeNote, "note")
	void OnchangeNote_Implementation()
	{
		AboutId = Base::Search(Env()["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Customer"}});
	}
};

struct FTPinned : TModel<FTPinned>
{
	STRATA_MODEL_CLASS(FTPinned)
	static constexpr auto _name = "t.pinned";
	static constexpr auto _description = "Pinned";

	FChar Name = Char("name");
};

static constexpr TMethod<void()> MakeNoPin{"_t_make_no_pin"};
STRATA_STATIC_APP(AppTpin, "tpin", "1.0", "sale")
{
	App.Register<FTPin, FTPinned>();
	App.Model("t.pin_mixin").Abstract().Field("any_id", Reference({{"res.partner", "Contact"}})); // kept nowhere, like a reference that is worked out
	App.Extend("t.pinned").Field("made_id", Reference({{"res.partner", "Contact"}}).Compute(MakeNoPin)).Field("odd_id", Reference({{"no.such", "Nothing"}})).Method(MakeNoPin, [](TCall<void()>&) {});
	App.Data("data/pins.xml", R"(<odoo>
		<record id="thing" model="t.pinned"><field name="name">Thing</field></record>
		<record id="pin" model="t.pin"><field name="name">By file</field><field name="about_id" ref="thing"/></record>
	</odoo>)");
	App.Data("data/t.pin.csv", "id,name,about_id:id\npin_csv,By sheet,base.main_partner\n");
}
// Another app lets a pin name orders as well.
STRATA_STATIC_APP(AppTpinmore, "tpinmore", "1.0", "tpin")
{
	App.Extend("t.pin").Field("about_id", FFieldSpec(ST_F_REFERENCE).SelectionAdd({{"sale.order", "Order"}}));
	App.Extend("t.pin").Field("talk_id", Reference({}).ModelsWith("mail.thread")).Field("talk_kind", Selection({}).ModelsWith("mail.thread"));
}
// One with a model of its own, whose name another one ends with.
STRATA_STATIC_APP(AppTpinown, "tpinown", "1.0", "tpin")
{
	App.Model("pinned").Field("name", Char());
	App.Extend("t.pin").Field("about_id", FFieldSpec(ST_F_REFERENCE).SelectionAdd({{"pinned", "Own"}}));
}
STRATA_STATIC_APP(AppTpinbad, "tpinbad", "1.0", "")
{
	App.Model("t.pinbad").Field("about_id", Reference({}));
}

namespace
{
	// The login world, where every user may do anything with pins.
	struct FPinWorld : FLoginWorld
	{
		st_id Pin = 0;
		const Server::FHeaders Root = LogIn("admin", AdminPw), AsSal = LogIn("sal", SalPw);

		FPinWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tpin", "tpinmore"})
		{
			GiveImportRole(Sal);
			AsSystem([&](FEnv& Env)
			{
				for (const char* Model : {"t_pin", "t_pinned"})
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref("tpin.model_" + std::string(Model)).Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
				}
				Pin = Base::Create(Env["t.pin"], Env.Vals({{"name", "Pin"}})).Id();
				Env.Commit();
			});
		}
		FPinWorld(const FPinWorld&) = delete;
		FPinWorld& operator=(const FPinWorld&) = delete;
		FPinWorld(FPinWorld&&) = delete;
		FPinWorld& operator=(FPinWorld&&) = delete;
		~FPinWorld() = default;
		FRemote Write(const Server::FHeaders& Who, const FJsonDoc& About) const
		{
			return On(Who, "t.pin", "write", {{"ids", {Pin}}, {"values", {{"about_id", About}}}});
		}
		[[nodiscard]] FJsonDoc Read(const Server::FHeaders& Who) const
		{
			return On(Who, "t.pin", "read", {{"ids", {Pin}}, {"fields", {"about_id"}}}).Body.at("records").at(0).at("about_id");
		}
	};

	void ModelsReferenceTestsEach()
	{
		Run("reference: it holds a record of any model it names, and reads as empty once that record is gone", []
		{
			Begin({"tpin"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Azure"}}));
			const FRecordset Thing = Base::Create(Env["t.pinned"], Env.Vals({{"name", "Box"}}));
			auto Pin = Cast<FTPin>(Base::Create(Env["t.pin"], Env.Vals({{"name", "One"}})));
			CHECK(!Pin.AboutId && Pin.AboutId.Get().IsEmpty() && Pin.Get("about_id").IsNull());
			Pin.AboutId = Contact;
			CHECK(Pin.AboutId && Pin.AboutId.Get().Model() == "res.partner" && Pin.AboutId.Get().Id() == Contact.Id() && Pin.Related("about_id").Get("name").AsStr() == "Azure");
			CHECK_EQ(std::string(Pin.Get("about_id").AsStr()), "res.partner," + std::to_string(Contact.Id()));
			CHECK_EQ(Base::SearchCount(Env["t.pin"], FDomain{{"about_id", ST_EQ, "res.partner," + std::to_string(Contact.Id())}}), 1);
			auto Second = Cast<FTPin>(Base::Create(Env["t.pin"], Env.Vals({{"name", "Two"}})));
			Second.AboutId = Pin.AboutId;
			const FRecordset Both = Env["t.pin"].Browse({Pin.Id(), Second.Id()});
			CHECK_EQ(Both.Mapped("about_id").Num(), 1U);
			Second.AboutId = Thing;
			CHECK_ERROR("records of 'res.partner' and of 't.pinned' cannot be mapped together: a recordset holds one model, so follow each record on its own with Related()", Both.Mapped("about_id"));
			CHECK_EQ(Both[0].Related("about_id").Ids(), std::vector<st_id>{Contact.Id()});
			CHECK_EQ(Both[1].Related("about_id").Ids(), std::vector<st_id>{Thing.Id()});
			Second.AboutId = FRecordset();
			CHECK_EQ(Both.Mapped("about_id").Ids(), std::vector<st_id>{Contact.Id()}); // one that names nothing is of no model
			// None, of no model, as Odoo's False: what is done to it is done to nothing, and its model is an error, never a crash (410).
			const FRecordset Nothing = Second.Related("about_id");
			const FRecordset NoPins = Env["t.pin"].Browse(nullptr, 0);
			CHECK(Nothing.IsEmpty() && Nothing.RawEnv() == Env.Raw());
			CHECK_ERROR("records of no model", Nothing.Model());
			CHECK(NoPins.Related("about_id").IsEmpty() && NoPins.Related("about_id").RawEnv() == Env.Raw());
			CHECK(Cast<FTPin>(NoPins).AboutId.Get().IsEmpty());
			for (const FRecordset& Beyond : {Second.Mapped("about_id.name"), Env["t.pin"].Browse({Second.Id(), Second.Id()}).Mapped("about_id.name"), NoPins.Mapped("about_id.name")})
			{
				CHECK(Beyond.IsEmpty() && Beyond.RawEnv() == Env.Raw());
			}
			Second.AboutId = Thing;
			for (const std::string& Wrong : {std::string("res.partner"), std::string("5"), std::string("res.partner,99999999999999999999"), std::string("res.partner,"), std::string("res.partner,x"), std::string("res.partner,5x"), std::string("res.partner,0"), std::string("res.partner,-1"), std::string(",5"), std::string()})
			{
				CHECK_ERROR("expects a model and a record id", Pin.Set("about_id", FValue(std::string_view(Wrong))));
			}
			CHECK_ERROR("expects a model and a record id", Pin.Set("about_id", 5));
			CHECK_ERROR("does not link to 'res.users'", Pin.Set("about_id", "res.users,1"));
			CHECK_ERROR("does not link to 'sale.order'", Pin.Set("about_id", "sale.order,1")); // only the other app would let it
			CHECK_EQ(Pin.AboutId.Get().Id(), Contact.Id());
			Base::Unlink(Contact);
			CHECK(!Pin.AboutId && Pin.Related("about_id").IsEmpty());
			Second.AboutId = FRecordset();
			CHECK(Second.Get("about_id").IsNull());
			Env.Commit();
			PutRaw("t_pin", Second.Id(), "about_id", "no.such,1"); // of a model that is there no more
			AsSystem([&](FEnv& Fresh)
			{ CHECK(Fresh["t.pin"].Browse({Second.Id()}).Get("about_id").IsNull()); });
			Thing.Set("odd_id", "no.such,1"); // one it may name, of an app that is not there
			CHECK(Thing.Get("odd_id").AsStr() == "no.such,1" && Thing.Related("odd_id").IsEmpty());
			Core::FReferred Read{.Model = "res.partner", .Id = 7}; // one read into the place of another leaves nothing of it
			CHECK(!Core::FReferred::Parse("res.partner,", Read) && Read.Id == 0);
			CHECK(Env.Ref("tpin.pin").Related("about_id").Get("name").AsStr() == "Thing" && Env.Ref("tpin.pin_csv").Related("about_id").Id() == Env.Ref("base.main_partner").Id());
		});

		Run("reference: one to a model that goes with its app is emptied, and none of the app installed again later is found in its place", []
		{
			Begin({"tpin", "tpinown"});
			st_id Own = 0;
			st_id Kept = 0;
			st_id Empty = 0;
			const auto Make = [](const FEnv& Env)
			{ return Base::Create(Env["pinned"], Env.Vals({{"name", "One"}})); };
			AsSystem([&](FEnv& Env)
			{
				const auto Pin = [&](const FRecordset& About)
				{
					const auto Made = Cast<FTPin>(Base::Create(Env["t.pin"], Env.Vals({{"name", "Pin"}})));
					Made.AboutId = About;
					return Made.Id();
				};
				Own = Pin(Make(Env));
				Kept = Pin(Base::Create(Env["t.pinned"], Env.Vals({{"name", "Box"}})));
				Empty = Pin(FRecordset());
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Uninstall("tpinown", Why) && Install({"tpin", "tpinown"}));
			AsSystem([&](FEnv& Env)
			{
				Make(Env);
				const FRecordset Pins = Env["t.pin"];
				CHECK(Pins.Browse({Own}).Get("about_id").IsNull() && Pins.Browse({Own}).Related("about_id").IsEmpty() && Pins.Browse({Empty}).Get("about_id").IsNull());
				CHECK(Pins.Browse({Kept}).Related("about_id").Get("name").AsStr() == "Box");
			});
		});

		Run("reference: none made with no environment, FRecordset(), holds nothing, and whatever is asked through it is an error, never a crash (435)", []
		{
			Begin({"tpin"});
			const FRecordset None;
			CHECK(None.IsEmpty() && None.Ids().empty() && None.Mapped("about_id").IsEmpty() && None.Related("about_id").IsEmpty());
			CHECK(None.Exists().IsEmpty() && None.Seen().IsEmpty() && (None | None).IsEmpty());
			const std::vector<std::function<void()>> Asked = {
				[&]
			{ std::ignore = None.Browse({1}); },
				[&]
			{ std::ignore = None.Sudo(); },
				[&]
			{ std::ignore = None.IsSudo(); },
				[&]
			{ std::ignore = None.Env(); },
				[&]
			{ None.CheckAccess(EPerm::Read); },
				[&]
			{ None.LockForChange(); },
				[&]
			{ None.TakeFree(FDomain()); },
				[&]
			{ None.CallDynamic("name_get"); },
				[&]
			{ std::ignore = None.FieldsWith("tracking"); },
				[&]
			{ std::ignore = None.AllowedFor(1); },
				[&]
			{ std::ignore = None.ReadGroup(FDomain(), {}, {"__count"}); },
				[&]
			{ None.CreateMany({}); },
				[&]
			{ None.ForEachBatch(FDomain(), 10, [](const FRecordset&) {}); },
				[&]
			{ None.Increment("number"); },
				[&]
			{ None.TakeNumberBeside("number"); },
				[&]
			{ None.IncrementDownTo("number", -1, 0); },
				[&]
			{ None.AddTo("amount", {1.0}); },
				[&]
			{ None.AddByKey({"number"}, {"amount"}, {}); },
			};
			for (const std::function<void()>& Ask : Asked)
			{
				CHECK_ERROR("records of no environment", Ask());
			}
		});
		Run("reference: one that names no models is refused", []
		{
			Begin({});
			std::string Why;
			CHECK(!Install({"tpinbad"}, &Why) && Has(Why, "names no models it may link to"));
		});

		Run("reference: a client reads the model, the number and the name, and may write it either way", []
		{
			const FPinWorld World;
			for (const Server::FHeaders* Who : {&World.Root, &World.AsSal}) // a model of an app that is not there is not offered
			{
				const FJsonDoc Fields = AskAs(*Who, "GET", "/api/models/t.pinned").Body.at("fields");
				const auto Odd = std::ranges::find_if(Fields, [](const FJsonDoc& Field)
				{ return Field["name"] == "odd_id"; });
				CHECK(Odd != Fields.end() && (*Odd)["selection"] == FJsonDoc::array());
			}
			const std::string Text = "res.partner," + std::to_string(World.Partner);
			CHECK(World.Read(World.AsSal).is_null());
			CHECK_EQ(World.Write(World.AsSal, Text).Status, 200);
			const FJsonDoc Held{{"model", "res.partner"}, {"id", World.Partner}, {"name", "Customer"}};
			CHECK_EQ(World.Read(World.AsSal), Held);
			CHECK_EQ(World.Write(World.AsSal, nullptr).Status, 200);
			CHECK(World.Read(World.AsSal).is_null());
			CHECK_EQ(World.Write(World.AsSal, Held).Status, 200);
			CHECK_EQ(World.Read(World.AsSal), Held);
			for (const FJsonDoc& Wrong : {FJsonDoc(5), FJsonDoc("res.partner"), FJsonDoc{{"model", "res.partner"}}, FJsonDoc{{"id", 5}}, FJsonDoc{{"model", 5}, {"id", 5}}, FJsonDoc{{"model", "res.partner"}, {"id", "5"}}, FJsonDoc{{"model", "res.partner"}, {"id", std::numeric_limits<uint64_t>::max()}}, FJsonDoc::array({"res.partner", 5})})
			{
				const FRemote Answer = World.Write(World.AsSal, Wrong);
				CHECK(Answer.Status == 400 && Has(Answer.Body.dump(), "expects a model and a record id"));
			}
			CHECK_EQ(World.Write(World.AsSal, "t.pinned,999999").Status, 422);
			// What a form is told while one types, and what a file holds and gives.
			const FRemote Typed = On(World.AsSal, "t.pin", "onchange", {{"id", World.Pin}, {"values", {{"note", "x"}, {"about_id", nullptr}}}, {"field", "note"}});
			CHECK_EQ(Typed.Body["value"]["about_id"], Held);
			CHECK_EQ(On(World.AsSal, "t.pin", "import", {{"fields", {"name", "about_id"}}, {"rows", FJsonDoc::array({FJsonDoc::array({"From a file", Text})})}, {"mode", "save"}}).Body.at("saved"), true);
			const FRemote File = On(World.Root, "t.pin", "export", {{"fields", {"name", "about_id"}}, {"domain", FJsonDoc::array({FJsonDoc::array({"name", "=", "From a file"})})}, {"format", "csv"}});
			std::string Bytes;
			CHECK(File.Status == 200 && Core::Crypto::FromBase64(File.Body["data"].get<std::string>(), Core::Crypto::EBase64::Standard, Bytes) && Has(Bytes, "Customer"));
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["sale.order"], FDomain()));
				Base::Unlink(Env["res.partner"].Browse({World.Partner}));
				Env.Commit();
			});
			CHECK(World.Read(World.AsSal).is_null());
		});

		Run("reference: one to whatever takes a mixin offers those models by what they are called, and no others", []
		{
			const FPinWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Employee = Env.Ref("base.group_user").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Employee, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const auto Choices = [&](const Server::FHeaders& Who, const char* Name)
			{
				const FRemote Described = On(Who, "t.pin", "fields_get");
				const auto Found = std::find_if(Described.Body["fields"].begin(), Described.Body["fields"].end(), [&](const FJsonDoc& Field)
				{ return Field["name"] == Name; });
				return (*Found)["selection"];
			};
			const FJsonDoc Contact = {{"value", "res.partner"}, {"label", "Contact"}};
			const FJsonDoc Product = {{"value", "product.product"}, {"label", "Product"}};
			const FJsonDoc Order = {{"value", "sale.order"}, {"label", "Sales order"}};
			for (const char* Name : {"talk_id", "talk_kind"})
			{
				CHECK_EQ(Choices(World.AsSal, Name), FJsonDoc::array({Contact, Product, Order}));
				CHECK_EQ(Choices(LogIn("nia", NiaPw), Name), FJsonDoc::array({Contact})); // she may read no order
			}
			const auto Write = [&](const char* Name, const FJsonDoc& Value)
			{
				return On(World.AsSal, "t.pin", "write", {{"ids", {World.Pin}}, {"values", {{Name, Value}}}}).Status;
			};
			CHECK(Write("talk_id", "sale.order," + std::to_string(World.Own)) == 200 && Write("talk_kind", "sale.order") == 200);
			CHECK(Write("talk_id", "ir.config_parameter,1") == 422 && Write("talk_kind", "ir.config_parameter") == 422);
		});

		Run("reference: a record or a model the user may not see can neither be named nor found out", []
		{
			const FPinWorld World;
			const auto Choices = [&](const Server::FHeaders& Who)
			{
				std::string Names;
				const FRemote Described = On(Who, "t.pin", "fields_get");
				for (const FJsonDoc& Field : Described.Body["fields"])
				{
					if (Field["name"] != "about_id")
					{
						continue;
					}
					for (const FJsonDoc& Choice : Field["selection"])
					{
						Names += Choice["value"].get<std::string>() + " ";
					}
				}
				return Names;
			};
			CHECK_EQ(Choices(World.Root), std::string("res.partner t.pinned ir.config_parameter sale.order "));
			CHECK_EQ(Choices(World.AsSal), std::string("res.partner t.pinned sale.order "));
			const std::string Other = "sale.order," + std::to_string(World.Other);
			const std::string Own = "sale.order," + std::to_string(World.Own);
			CHECK_EQ(World.Write(World.AsSal, Own).Status, 200);
			const std::vector<std::pair<std::string, int>> Refused = {{Other, 403}, {"sale.order,999999", 403}, {"ir.config_parameter,1", 422}, {"res.users,1", 422}, {"no.such,1", 422}};
			for (const auto& [Text, Status] : Refused)
			{
				CHECK_EQ(World.Write(World.AsSal, Text).Status, Status);
				const FRemote Made = On(World.AsSal, "t.pin", "create", {{"values", {{"name", "x"}}}, {"context", {{"default_about_id", Text}}}});
				CHECK(Made.Status == Status && !Has(Made.Body.dump(), "O-other"));
			}
			// A text that only looks like one is a text.
			CHECK_EQ(On(World.AsSal, "t.pin", "create", {{"values", {{"note", "x"}}}, {"context", {{"default_name", "res.users,1"}}}}).Status, 200);
			// The words are the same for a model that is hidden and one that is not there, and for an order that is.
			CHECK_EQ(World.Write(World.AsSal, "ir.config_parameter,1").Body, World.Write(World.AsSal, "no.such,1").Body);
			const auto Plain = [&](const std::string& Text)
			{
				std::string Said = World.Write(World.AsSal, Text).Body.dump();
				const std::string Number = Text.substr(Text.find(',') + 1);
				for (size_t At = Said.find(Number); At != std::string::npos; At = Said.find(Number))
				{
					Said.replace(At, Number.size(), "#");
				}
				return Said;
			};
			CHECK_EQ(Plain(Other), Plain("sale.order,999999"));
			CHECK_EQ(World.Read(World.AsSal)["id"].get<st_id>(), World.Own);
			st_id Job = 0;
			AsSystem([&](FEnv& Env)
			{
				Job = Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "t.any"}, {"value", "1"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Write(World.Root, "ir.config_parameter," + std::to_string(Job)).Status, 200);
			CHECK_EQ(World.Write(World.AsSal, "ir.config_parameter," + std::to_string(Job)).Status, 422);
		});

		Run("reference: a save from a screen finds it changed meanwhile when somebody chose a record of another model with the same id", []
		{
			const FPinWorld World;
			st_id Same = 0; // a contact and a pinned thing of one id
			AsSystem([&](FEnv& Env)
			{
				st_id Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Same"}})).Id();
				st_id Thing = Base::Create(Env["t.pinned"], Env.Vals({{"name", "Same"}})).Id();
				for (int Made = 0; Contact != Thing && Made < 1000; ++Made)
				{
					(Contact < Thing ? Contact : Thing) = Base::Create(Env[Contact < Thing ? "res.partner" : "t.pinned"], Env.Vals({{"name", "Same"}})).Id();
				}
				CHECK_EQ(Contact, Thing);
				Same = Contact;
				Env.Commit();
			});
			CHECK_EQ(World.Write(World.AsSal, "res.partner," + std::to_string(Same)).Status, 200);
			const FJsonDoc Shown = World.Read(World.AsSal);
			CHECK_EQ(World.Write(World.Root, "t.pinned," + std::to_string(Same)).Status, 200); // somebody else, meanwhile
			const auto Save = [&](const FJsonDoc& Was)
			{ return On(World.AsSal, "t.pin", "write", {{"ids", {World.Pin}}, {"values", {{"about_id", "res.partner," + std::to_string(World.Partner)}}}, {"was", {{"about_id", Was}}}}); };
			const FRemote Stale = Save(Shown);
			CHECK(Stale.Status == 409 && Stale.Body["error"]["name"] == "ChangedMeanwhile");
			CHECK_EQ(Stale.Body["error"]["details"]["theirs"]["about_id"]["model"], "t.pinned");
			CHECK_EQ(World.Read(World.AsSal)["model"], "t.pinned"); // theirs stays
			FJsonDoc Seen = World.Read(World.AsSal);
			Seen["name"] = "as it was called";              // what it is called is not what it is
			CHECK_EQ(Save(FJsonDoc::object()).Status, 409); // nothing one can read a record from
			CHECK_EQ(Save(Seen).Status, 200);
			// Data that happens to hold an "id" is no link: it is compared as a whole.
			const auto SaveFacts = [&](const FJsonDoc& Facts, const FJsonDoc& Was)
			{ return On(World.AsSal, "t.pin", "write", {{"ids", {World.Pin}}, {"values", {{"facts", Facts}}}, {"was", {{"facts", Was}}}}).Status; };
			const FJsonDoc First{{"id", 1}, {"said", "first"}};
			const FJsonDoc Second{{"id", 1}, {"said", "second"}};
			CHECK_EQ(SaveFacts(First, nullptr), 200);
			CHECK_EQ(SaveFacts(Second, Second), 409);
			CHECK_EQ(SaveFacts(Second, First), 200);
		});
	}
} // namespace

extern const FArea ModelsReferenceTests;
constinit const FArea ModelsReferenceTests("references", {&AppTpin, &AppTpinmore, &AppTpinown, &AppTpinbad}, ModelsReferenceTestsEach);

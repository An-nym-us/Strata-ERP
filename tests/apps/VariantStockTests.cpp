// Products with choices among the rest of Inventory: goods are of a combination and never of the product itself, who may do
// what, the pictures, the window that asks for a combination, the screens, and what is left when the app is uninstalled.
#include "VariantWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace VariantWorld;

// With this app a file that is copied says so: whoever is refused before one was touched does not get to read it.
struct FToldFileCopy : TModel<FToldFileCopy>
{
	STRATA_MODEL_CLASS(FToldFileCopy)
	static constexpr auto _inherit = "ir.attachment";

	STRATA_METHOD("copy", CopyAndTell)
	FRecordset CopyAndTell_Implementation(FSuper Super, FVals Vals)
	{
		const FRecordset Made = Super(Vals);
		if (!Made.IsEmpty())
		{
			throw FValidationError("a file was copied");
		}
		return Made;
	}
};
STRATA_STATIC_APP(AppTfilecopy, "tfilecopy", "1.0", "base")
{
	App.Register<FToldFileCopy>();
}

namespace
{
	constexpr TMethod<FVals()> NextButton{"action_next"};

	FRemote Press(const Server::FHeaders& Who, const char* Model, const char* Button, st_id Id)
	{
		return On(Who, Model, std::string("call/") + Button, {{"ids", {Id}}});
	}
	bool Says(const std::string& Screen, std::string_view Words)
	{
		return HasPart(Screen, Words);
	}
	st_id MakeCombinationOf(const FChoiceWorld& World, const std::vector<st_id>& Values)
	{
		st_id Made = 0;
		AsSystem([&](FEnv& Env)
		{
			Made = Combine(World.BikeOf(Env), Values).Id();
			Env.Commit();
		});
		return Made;
	}

	void GuardTests()
	{
		Run("variants: a move, a line and stock of a product with choices are refused, those of a combination are taken", []
		{
			const FChoiceWorld World;
			const st_id Made = MakeCombinationOf(World, {World.Red, World.Small});
			World.Receive(3, Made);
			FChoiceWorld::Try([&](FEnv& Env)
			{
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, Made) == std::make_pair(3.0, 0.0));
				CheckRefused(RefusalOf([&]
				{ World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Bike); }),
				             "comes in several choices");
				CheckRefused(RefusalOf([&]
				{ Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(World.Bike)}, {"location_id", FValue::Ref(World.Shelf)}, {"company_id", FValue::Ref(World.Company)}, {"quantity", 1.0}})); }),
				             "comes in several choices");
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, 0, Made)});
				CheckRefused(RefusalOf([&]
				{ Base::Write(Move, Env.Vals({{"product_id", FValue::Ref(World.Bike)}})); }),
				             "comes in several choices");
				const FVals Line = Env.Vals({{"move_id", FValue::Ref(Move.Id())}, {"company_id", FValue::Ref(World.Company)}, {"product_id", FValue::Ref(World.Bike)}, {"uom_id", FValue::Ref(World.Units)}, {"quantity", 1.0}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}});
				CheckRefused(RefusalOf([&]
				{ Base::Create(Env["stock.move.line"], Line); }),
				             "comes in several choices");
			});
		});

		Run("variants: a product that was moved, is in stock or is a combination cannot get choices", []
		{
			const FChoiceWorld World;
			const st_id Made = MakeCombinationOf(World, {World.Red, World.Small});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Desk);
				CheckRefused(RefusalOf([&]
				{ FChoiceWorld::Offer(Env, World.Desk, World.Red); }),
				             "Make a new product for the choices.");
				CheckRefused(RefusalOf([&]
				{ FChoiceWorld::Offer(Env, Made, World.Red); }),
				             "is one combination of a product already");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(World.Desk)}, {"location_id", FValue::Ref(World.Shelf)}, {"company_id", FValue::Ref(World.Company)}, {"quantity", 1.0}}));
				CheckRefused(RefusalOf([&]
				{ FChoiceWorld::Offer(Env, World.Desk, World.Red); }),
				             "Make a new product for the choices.");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK(FChoiceWorld::Offer(Env, World.Desk, World.Red).Related("family_id").Get("is_family").AsBool()); });
		});
	}

	void PlaceTests()
	{
		Run("variants: a lot, a putaway rule, a capacity and a reordering rule are of a combination, not of a product with choices", []
		{
			const FChoiceWorld World;
			const st_id Made = MakeCombinationOf(World, {World.Red, World.Small});
			for (const char* Model : {"stock.lot", "stock.putaway.rule", "stock.storage.category.capacity", "stock.warehouse.orderpoint"})
			{
				FChoiceWorld::Try([&](FEnv& Env)
				{
					const st_id Category = Base::Create(Env["stock.storage.category"], Env.Vals({{"name", "Rack"}})).Id();
					const auto NameIt = [&](st_id Item)
					{
						FVals Vals = Env.Vals({{"product_id", FValue::Ref(Item)}});
						if (Model == std::string_view("stock.lot"))
						{
							Vals.Set("name", "L-1");
						}
						else if (Model == std::string_view("stock.putaway.rule"))
						{
							Vals.Set("location_in_id", FValue::Ref(World.Shelf));
							Vals.Set("location_out_id", FValue::Ref(World.Shelf));
						}
						else if (Model == std::string_view("stock.warehouse.orderpoint"))
						{
							Vals.Set("product_min_qty", 5.0);
							Vals.Set("product_max_qty", 10.0);
						}
						else
						{
							Vals.Set("storage_category_id", FValue::Ref(Category));
							Vals.Set("quantity", 5.0);
						}
						return Base::Create(Env[Model], Vals);
					};
					CheckRefused(RefusalOf([&]
					{ NameIt(World.Bike); }),
					             "comes in several choices");
					CHECK_EQ(NameIt(Made).Num(), size_t(1));
					// The other way round: what is said of a product already keeps it from getting choices.
					NameIt(World.Desk);
					CheckRefused(RefusalOf([&]
					{ FChoiceWorld::Offer(Env, World.Desk, World.Red); }),
					             Model == std::string_view("stock.lot") ? "Make a new product for the choices." : "Take it out there first");
				});
			}
		});

		Run("variants: who cannot make the product of a combination is not told to press a button they do not have", []
		{
			const FChoiceWorld World;
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{ Admin = Env.Ref("base.user_admin").Id(); });
			for (const auto& [User, Words] : std::vector<std::pair<st_id, std::string>>{{World.Sal, "ask an Inventory administrator"}, {Admin, "press \"Choose a Combination\""}})
			{
				AsUser(User, [&](FEnv& Env)
				{ CheckRefused(RefusalOf([&]
				  { World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Bike); }),
					           Words); });
			}
		});
	}

	void RightTests()
	{
		Run("variants: an administrator sets up choices, an Inventory user reads them, and others see none", []
		{
			const FChoiceWorld World;
			const FJsonDoc Lines = FJsonDoc::array({{0, 0, {{"value_id", World.Red}, {"price_extra", 2.0}}}});
			const FJsonDoc Values = {{"name", "Scooter"}, {"family_value_ids", Lines}};
			const FRemote Made = On(World.AsAdmin, "product.product", "create", {{"values", Values}});
			CHECK_EQ(Made.Status, 200);
			CHECK(On(World.AsClerk, "product.product", "create", {{"values", Values}}).Status != 200);
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{ Line = FChoiceWorld::LineOf(Env, Made.Body["id"].get<st_id>(), World.Red).Id(); });
			for (const auto& [Model, Id] : std::vector<std::pair<const char*, st_id>>{{"product.attribute", World.Color}, {"product.attribute.value", World.Red}, {"product.family.value", Line}})
			{
				CHECK_EQ(On(World.AsClerk, Model, "read", {{"ids", {Id}}, {"fields", {"name"}}}).Status, 200);
				CHECK(Write(World.AsClerk, Model, Id, {{"sequence", 3}}).Status != 200);
				CHECK(On(World.AsClerk, Model, "unlink", {{"ids", {Id}}}).Status != 200);
				CHECK(On(World.AsNobody, Model, "read", {{"ids", {Id}}, {"fields", {"name"}}}).Status != 200);
				CHECK_EQ(Write(World.AsAdmin, Model, Id, {{"sequence", 3}}).Status, 200);
			}
		});

		Run("variants: nobody writes from outside what makes a product a family or a combination, nor calls what only code calls", []
		{
			const FChoiceWorld World;
			const st_id Made = MakeCombinationOf(World, {World.Red, World.Small});
			for (const FJsonDoc& Values : std::vector<FJsonDoc>{{{"is_family", true}}, {{"family_id", World.Bike}}, {{"combination_key", "1"}}, {{"combination_value_ids", {{6, 0, {World.Red}}}}}, {{"combination_ids", {{4, Made, 0}}}}})
			{
				CHECK(Write(World.AsAdmin, "product.product", World.Desk, Values).Status != 200);
			}
			CHECK(On(World.AsAdmin, "product.product", "create", {{"values", {{"name", "Sly"}}}, {"context", {{"default_family_id", World.Bike}}}}).Status != 200);
			CHECK(Press(World.AsAdmin, "product.product", "_combination_of", World.Bike).Status != 200);
			CHECK(Press(World.AsAdmin, "product.product", "_choices_for", World.Bike).Status != 200);
			FChoiceWorld::Try([&](FEnv& Env)
			{ CheckRefused(RefusalOf([&]
			  { Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"family_id", FValue::Ref(World.Bike)}})); }),
				           "made by choosing one"); });
		});

		Run("variants: the values and pictures of another company's product are out of sight and reach", []
		{
			const FChoiceWorld World;
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Far = Base::Create(Env["product.product"], Env.Vals({{"name", "Far"}, {"company_id", FValue::Ref(World.South)}}));
				Line = FChoiceWorld::Offer(Env, Far.Id(), World.Red).Id();
				Env.Commit();
			});
			CHECK(On(World.AsClerk, "product.family.value", "search", {{"domain", {{"id", "=", Line}}}}).Body["ids"].empty());
			CHECK(On(World.AsClerk, "product.family.value", "read", {{"ids", {Line}}, {"fields", {"name"}}}).Status != 200);
			CHECK_EQ(On(World.AsClerk, "product.family.value", "search", {{"domain", {{"family_id", "=", World.Bike}}}}).Body["ids"].size(), size_t(7));
		});
	}

	void PictureTests()
	{
		Run("variants: a picture belongs to a value of the product or to all, and is a picture of a size browsers show", []
		{
			const FKeptFiles Files{};
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const auto Add = [&](std::string_view Name, std::string_view Bytes, st_id Value)
				{
					const st_id Picture = Base::AddFile(Env, Name, Bytes).Id();
					return Base::Create(Env["product.picture"], Env.Vals({{"product_id", FValue::Ref(World.Bike)}, {"picture", FValue::Ref(Picture)}, {"value_id", (Value != 0) ? FValue::Ref(Value) : FValue()}}));
				};
				CHECK_EQ(Add("red.png", TinyPicture, World.Red).Num(), size_t(1));
				CheckRefused(RefusalOf([&]
				{ Add("pink.png", TinyPicture, FChoiceWorld::MakeValue(Env, World.Color, "Pink")); }),
				             "which this product does not have");
				CheckRefused(RefusalOf([&]
				{ Add("words.png", "only words", 0); }),
				             "PNG, JPEG, WebP or GIF");
				std::string Large((size_t{5} * 1024 * 1024) + 1, 'x');
				Large.replace(0, 8, TinyPicture, 8);
				CheckRefused(RefusalOf([&]
				{ Add("large.png", Large, 0); }),
				             "5 MB at the most");
				Large.pop_back();
				CHECK_EQ(Add("just.png", Large, 0).Num(), size_t(1));
				for (int Count = 3; Count <= 40; ++Count)
				{
					Add("more.png", TinyPicture, 0);
				}
				CheckRefused(RefusalOf([&]
				{ Add("one more.png", TinyPicture, 0); }),
				             "40 pictures at the most");
				// A value a picture belongs to does not go from under it.
				CheckRefused(RefusalOf([&]
				{ Base::Unlink(FChoiceWorld::LineOf(Env, World.Bike, World.Red)); }),
				             "which this product does not have");
			});
		});

		Run("variants: only who may change a product adds or changes its pictures", []
		{
			const FKeptFiles Files{};
			const FChoiceWorld World;
			st_id Picture = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id File = Base::AddFile(Env, "all.png", TinyPicture).Id();
				Picture = Base::Create(Env["product.picture"], Env.Vals({{"product_id", FValue::Ref(World.Bike)}, {"picture", FValue::Ref(File)}})).Id();
				Env.Commit();
			});
			CHECK(Write(World.AsClerk, "product.picture", Picture, {{"alt", "A bicycle"}}).Status != 200);
			CHECK_EQ(Write(World.AsAdmin, "product.picture", Picture, {{"alt", "A bicycle"}, {"value_id", World.Blue}}).Status, 200);
			CHECK(Write(World.AsAdmin, "product.picture", Picture, {{"product_id", World.Desk}}).Status != 200); // which does not come in blue
		});
	}

	// The picture of a new product, of this company or with 0 of all.
	st_id PictureOfProductIn(st_id Company)
	{
		st_id Picture = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Product = Base::Create(Env["product.product"], Env.Vals({{"name", "Lamp"}, {"company_id", (Company != 0) ? FValue::Ref(Company) : FValue()}}));
			const st_id File = Base::AddFile(Env, "lamp.png", TinyPicture).Id();
			Picture = Base::Create(Env["product.picture"], Env.Vals({{"product_id", FValue::Ref(Product.Id())}, {"picture", FValue::Ref(File)}})).Id();
			Env.Commit();
		});
		return Picture;
	}

	size_t FilesThere()
	{
		size_t Count = 0;
		AsSystem([&](const FEnv& Env)
		{ Count = Base::Search(Env["ir.attachment"], FDomain{}).Num(); });
		return Count;
	}

	void PictureCopyTests()
	{
		Run("variants: nobody copies a picture they may not see, or without the right to make one, and its file is not even touched", []
		{
			const FKeptFiles Files{};
			const FChoiceWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id();
				Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const Server::FHeaders AsManager = MustLogIn("eva", EvaPw); // of this company, not of South
			const st_id Far = PictureOfProductIn(World.South);
			const st_id Seen = PictureOfProductIn(0);
			const size_t Before = FilesThere();
			const auto Copy = [](const Server::FHeaders& Who, st_id Picture)
			{ return On(Who, "product.picture", "copy", {{"ids", {Picture}}}); };
			// The clerk sees the one and may make none; the manager may make some and does not see the other.
			const auto CheckBothRefused = [&]
			{
				for (const auto& [Who, Picture] : {std::pair{World.AsClerk, Seen}, std::pair{AsManager, Far}})
				{
					const FRemote Answer = Copy(Who, Picture);
					CHECK(Answer.Status != 200);
					CHECK_EQ(Says(Answer.Body.dump(), "a file was copied") ? Answer.Body.dump() : std::string(), std::string());
				}
			};
			CheckBothRefused();
			CHECK_EQ(FilesThere(), Before);
			CHECK_EQ(Copy(AsManager, Seen).Status, 200);
			CHECK_EQ(FilesThere(), Before + 1);
			CHECK(Install({"tfilecopy"}));
			CHECK_EQ(Copy(AsManager, Seen).Error(), std::string("a file was copied"));
			CheckBothRefused();
		});
	}

	void ScreenTests()
	{
		Run("variants: the window asks one choice after the other, offers what is possible, and ends at the product", []
		{
			const FChoiceWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Exclude(Env, World.Blue, {World.Small});
				Env.Commit();
			});
			const auto Shown = [&](const FRemote& Answer)
			{
				CHECK_EQ(Answer.Status, 200);
				const st_id Window = Answer.Body["result"].value("res_id", st_id(0));
				return On(World.AsAdmin, "product.choice", "read", {{"ids", {Window}}, {"fields", {"value_id", "possible_ids", "words"}}}).Body.at("records").at(0);
			};
			const FJsonDoc First = Shown(Press(World.AsAdmin, "product.product", "action_choose_combination", World.Bike));
			CHECK_EQ(First["possible_ids"].size(), size_t(3));
			const st_id Window = First["id"].get<st_id>();
			CHECK_EQ(Write(World.AsAdmin, "product.choice", Window, {{"value_id", World.Blue}}).Status, 200);
			const FJsonDoc Second = Shown(Press(World.AsAdmin, "product.choice", "action_next", Window));
			CHECK_EQ(Second["possible_ids"].size(), size_t(3));
			CHECK_EQ(Second["words"].get<std::string>(), "S: not in Blue");
			const FRemote Last = Press(World.AsAdmin, "product.choice", "action_next", Second["id"].get<st_id>());
			CHECK_EQ(Last.Status, 200);
			CHECK_EQ(Last.Body["result"].value("res_model", std::string()), "product.product");
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK_EQ(Last.Body["result"].value("res_id", st_id(0)), Combine(World.BikeOf(Env), {World.Blue, World.Medium}).Id()); });
		});

		Run("variants: the window is for who may make products, wants something chosen, and another's window is out of reach", []
		{
			const FChoiceWorld World;
			CHECK(Press(World.AsClerk, "product.product", "action_choose_combination", World.Bike).Status != 200);
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Window = Base::Create(Env["product.choice"], Env.Vals({{"family_id", FValue::Ref(World.Bike)}, {"chosen_ids", FValue::Ids({World.Red})}}));
				CheckRefused(RefusalOf([&]
				{ Window.Call(NextButton); }),
				             "Choose one first");
			});
			st_id Window = 0;
			AsSystem([&](FEnv& Env)
			{
				Window = Base::Create(Env["product.choice"], Env.Vals({{"family_id", FValue::Ref(World.Bike)}, {"value_id", FValue::Ref(World.Red)}})).Id();
				Env.Commit();
			});
			CHECK(Press(World.AsAdmin, "product.choice", "action_next", Window).Status != 200);
		});

		Run("variants: a product's form has the Choices page, and its lists say which combination each one is", []
		{
			const FChoiceWorld World;
			const std::string Form = World.Screen(World.AsAdmin, "product.product", "form");
			const std::string Read = World.Screen(World.AsClerk, "product.product", "form");
			CHECK(Says(Form, "family_value_ids") && Says(Form, "action_choose_combination") && Says(Form, "Choose a Combination."));
			CHECK(Says(Read, "family_value_ids") && !Says(Read, "action_choose_combination") && !Says(Read, "Choose a Combination."));
			CHECK(Says(World.Screen(World.AsClerk, "product.product", "list"), "combination_words"));
			for (const std::string Field : {"sale_delay", "description_pickingin", "description_pickingout", "description_picking", "product_tag_ids"}) // refused on a combination
			{
				const size_t At = Form.find("<field name=\"" + Field + "\"");
				CHECK(At != std::string::npos && Says(Form.substr(At, Form.find('>', At) - At), "readonly=\"family_id\""));
			}
			const st_id Made = MakeCombinationOf(World, {World.Red, World.Small});
			const FRemote Family = Press(World.AsClerk, "product.product", "action_open_family", Made);
			CHECK_EQ(Family.Body["result"].value("res_id", st_id(0)), World.Bike);
		});
	}

	// What the last press of a button opened: a window, or the product at the end.
	FJsonDoc OpenedBy(const FRemote& Answer)
	{
		CHECK_EQ(Answer.Status, 200);
		return Answer.Body.value("result", FJsonDoc::object());
	}
	FRemote StartChoosing(const FChoiceWorld& World, st_id Product)
	{
		return Press(World.AsAdmin, "product.product", "action_choose_combination", Product);
	}
	// Chooses a value in a window and presses Next: requests of their own, which know of the earlier ones only what was stored.
	FRemote GoOnWith(const FChoiceWorld& World, st_id Window, st_id Value)
	{
		CHECK_EQ(Write(World.AsAdmin, "product.choice", Window, {{"value_id", Value}}).Status, 200);
		return Press(World.AsAdmin, "product.choice", "action_next", Window);
	}
	// The choices were changed while a window was open: a window comes with this question, from what still holds, and says what does not.
	void CheckAskedAnew(const FRemote& Answer, const std::string& Question, const std::string& Lost)
	{
		const FJsonDoc Opened = OpenedBy(Answer);
		CHECK_EQ(Opened.value("name", std::string()), "Choose: " + Question);
		FChoiceWorld::Try([&](FEnv& Env)
		{ CHECK_EQ(std::string(Env["product.choice"].Browse({Opened.value("res_id", st_id(0))}).Get("words").AsStr()), "What can be chosen has changed meanwhile. Go on from here." + Lost); });
	}
	// The bicycle does not come in any value of this attribute any more.
	void TakeOff(const FChoiceWorld& World, st_id Attribute)
	{
		AsSystem([&](FEnv& Env)
		{
			CHECK(Base::Unlink(Base::Search(Env["product.family.value"], FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Bike)}, {.Field = "attribute_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Attribute)}})));
			Env.Commit();
		});
	}

	void OpenWindowTests()
	{
		Run("variants: a value that was taken off, or does not go with what is chosen, is named, and what still holds stays chosen", []
		{
			const FChoiceWorld World;
			const st_id First = OpenedBy(StartChoosing(World, World.Bike)).value("res_id", st_id(0));
			const st_id Second = OpenedBy(GoOnWith(World, First, World.Red)).value("res_id", st_id(0));
			AsSystem([&](FEnv& Env)
			{
				World.Exclude(Env, World.Red, {World.Small});
				Env.Commit();
			});
			const FRemote Without = GoOnWith(World, Second, World.Small);
			CheckAskedAnew(Without, "Size", "\nS: not in Red");
			const FJsonDoc Last = OpenedBy(GoOnWith(World, OpenedBy(Without).value("res_id", st_id(0)), World.Medium));
			CHECK_EQ(Last.value("res_model", std::string()), "product.product");
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK_EQ(Last.value("res_id", st_id(0)), Combine(World.BikeOf(Env), {World.Red, World.Medium}).Id()); }); // Red was kept
		});

		Run("variants: a window left open while a choice, or every one, is taken off the product goes on with what is left", []
		{
			const FChoiceWorld World;
			const st_id First = OpenedBy(StartChoosing(World, World.Bike)).value("res_id", st_id(0));
			const st_id Second = OpenedBy(GoOnWith(World, First, World.Red)).value("res_id", st_id(0));
			TakeOff(World, World.Size);
			CheckAskedAnew(GoOnWith(World, Second, World.Small), "Color", "\nS: not offered any more"); // the one choice left is asked again: no product nobody chose
			CHECK_EQ(OpenedBy(StartChoosing(World, World.Bike)).value("name", std::string()), "Choose: Color");
			TakeOff(World, World.Color);
			CHECK_EQ(OpenedBy(GoOnWith(World, Second, World.Small)).value("res_id", st_id(0)), World.Bike);
			CHECK_EQ(OpenedBy(GoOnWith(World, First, World.Red)).value("res_id", st_id(0)), World.Bike);
			CHECK_EQ(OpenedBy(StartChoosing(World, World.Bike)).value("res_id", st_id(0)), World.Bike); // an ordinary product again
		});

		Run("variants: what was chosen has to answer the first questions as they are now, one value each, and still be possible", []
		{
			const FChoiceWorld World;
			const auto WindowAfter = [&](st_id Value)
			{
				const st_id First = OpenedBy(StartChoosing(World, World.Bike)).value("res_id", st_id(0));
				return OpenedBy(GoOnWith(World, First, Value)).value("res_id", st_id(0));
			};
			const st_id WithRed = WindowAfter(World.Red);
			AsSystem([&](FEnv& Env)
			{
				CHECK(Base::Unlink(FChoiceWorld::LineOf(Env, World.Bike, World.Red)));
				FChoiceWorld::Offer(Env, World.Bike, FChoiceWorld::MakeValue(Env, World.Color, "Pink"));
				Env.Commit();
			});
			CheckAskedAnew(GoOnWith(World, WithRed, World.Small), "Color", "\nRed: not offered any more"); // as many as there are questions, and one of none
			const st_id WithBlue = WindowAfter(World.Blue);
			CheckAskedAnew(GoOnWith(World, WithBlue, World.Green), "Size", ""); // two colors: the first holds
			st_id Steel = 0;
			AsSystem([&](FEnv& Env)
			{
				Steel = FChoiceWorld::MakeValue(Env, FChoiceWorld::MakeAttribute(Env, "Frame", 1), "Steel");
				FChoiceWorld::Offer(Env, World.Bike, Steel);
				Env.Commit();
			});
			CheckAskedAnew(GoOnWith(World, WithBlue, World.Small), "Frame", ""); // which is asked before both
			const st_id WithSteel = WindowAfter(Steel);
			AsSystem([&](FEnv& Env)
			{
				World.Exclude(Env, World.Blue, {Steel});
				Env.Commit();
			});
			CheckAskedAnew(GoOnWith(World, WithSteel, World.Blue), "Color", "\nBlue: not offered any more"); // there is no other frame
			CHECK_EQ(OpenedBy(GoOnWith(World, WithSteel, World.Green)).value("name", std::string()), "Choose: Size");
		});

		Run("variants: four choices whose values were made in the opposite order of the questions are chosen to the end", []
		{
			const FChoiceWorld World;
			std::vector<st_id> Fancy; // of each choice the value that is not chosen by itself
			AsSystem([&](FEnv& Env)
			{
				for (int64_t Number = 1; Number <= 4; ++Number)
				{
					const st_id Kind = FChoiceWorld::MakeAttribute(Env, "Kind " + std::to_string(Number), 50 - (10 * Number)); // the last one is asked first
					FChoiceWorld::Offer(Env, World.Desk, FChoiceWorld::MakeValue(Env, Kind, "Plain"));
					Fancy.push_back(FChoiceWorld::MakeValue(Env, Kind, "Fancy"));
					FChoiceWorld::Offer(Env, World.Desk, Fancy.back());
				}
				Env.Commit();
			});
			FJsonDoc Opened = OpenedBy(StartChoosing(World, World.Desk));
			for (size_t Number = Fancy.size(); Number > 0U; --Number)
			{
				CHECK_EQ(Opened.value("name", std::string()), "Choose: Kind " + std::to_string(Number));
				Opened = OpenedBy(GoOnWith(World, Opened.value("res_id", st_id(0)), Fancy[Number - 1]));
			}
			CHECK_EQ(Opened.value("res_model", std::string()), "product.product");
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK_EQ(Opened.value("res_id", st_id(0)), Combine(Env["product.product"].Browse({World.Desk}), Fancy).Id()); });
		});
	}

	// The restriction written on a field is not what a screen asks with: its view has to say it.
	void PickerTests()
	{
		Run("variants: what is chosen on a screen is offered only where it fits", []
		{
			const FChoiceWorld World;
			CHECK(Says(World.Screen(World.AsAdmin, "product.choice", "form"), "possible_ids)]"));
			const std::string Line = World.Screen(World.AsAdmin, "product.family.value", "form");
			CHECK(Says(Line, ", family_id)") && Says(Line, ", attribute_id)"));
			World.SwitchParts({{"group_stock_multi_locations", true}});
			for (const char* Model : {"stock.picking", "stock.scrap", "stock.correction", "stock.count.line", "stock.count", "stock.lot", "stock.putaway.rule", "stock.storage.category", "stock.warehouse.orderpoint"})
			{
				if (!Says(World.Screen(World.AsAdmin, Model, "form"), "is_family"))
				{
					Fail(__FILE__, __LINE__, std::string(Model) + " offers products with choices");
				}
			}
		});
	}

	void UninstallTests()
	{
		Run("variants: uninstalled, each combination has a name of its own and keeps its stock, and the product with the choices is archived", []
		{
			const FChoiceWorld World;
			const st_id Red = MakeCombinationOf(World, {World.Red, World.Small});
			const st_id Blue = MakeCombinationOf(World, {World.Blue, World.Small});
			World.Receive(2, Red);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({Blue}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			std::string ErrorText;
			CHECK(Host::Uninstall("variants", ErrorText));
			CHECK_EQ(ErrorText, "");
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Products = Env["product.product"];
				CHECK_EQ(std::string(Products.Browse({Red}).Get("name").AsStr()), "City bike (Red, S)");
				CHECK_EQ(std::string(Products.Browse({Blue}).Get("name").AsStr()), "City bike (Blue, S)");
				CHECK(Products.Browse({Red}).Get("active").AsBool() && !Products.Browse({Blue}).Get("active").AsBool());
				CHECK(!Products.Browse({World.Bike}).Get("active").AsBool());
				CHECK(Products.Browse({World.Desk}).Get("active").AsBool());
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, Red) == std::make_pair(2.0, 0.0));
			});
		});
	}

	void AppsVariantStockTestsEach()
	{
		GuardTests();
		PlaceTests();
		RightTests();
		PictureTests();
		PictureCopyTests();
		ScreenTests();
		OpenWindowTests();
		PickerTests();
		UninstallTests();
	}
} // namespace

extern const FArea AppsVariantStockTests;
constinit const FArea AppsVariantStockTests("variants in stock", {&AppTfilecopy}, AppsVariantStockTestsEach);

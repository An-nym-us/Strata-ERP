// Who learns of a file: one on a record a rule or a company hides, and one named in what is written, is answered as one that
// is not there.
#include "worlds/SentFiles.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_attachment.h"
#include "worlds/LoginWorld.h"

#include <string>

using namespace Strata;

// Letters everybody inside may see and change, but only their own and only those of their companies.
struct FLetter : TModel<FLetter>
{
	STRATA_MODEL_CLASS(FLetter)
	static constexpr auto _name = "tletter.letter";
	static constexpr auto _description = "Letter";
	FChar Name = Char("name");
	FMany2one UserId = Many2one("user_id", "res.users");
	FMany2one CompanyId = Many2one("company_id", "res.company");
	FMany2one Page = File("page");
	FMany2many Pages = Files("pages");
	FRecordRule OwnRule = Rule("tletter_own", NSLOCTEXT("TLetter", "RuleOwn", "The user's own letters"), FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();
	FRecordRule CompanyRule = Rule("tletter_company", NSLOCTEXT("TLetter", "RuleCompany", "Letters of the user's companies"), FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

STRATA_STATIC_APP(AppTletter, "tletter", "1.0", "sale")
{
	App.Register<FLetter>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "letter_user,letter,model_tletter_letter,base.group_user,1,1,1,1\n");
}

namespace
{
	constexpr st_id NoFile = 987654;

	// Eva's letter, another of hers in a company she is not in, and one of Sal's: each with a file.
	struct FLetterWorld : FLoginWorld
	{
		const FKeptFiles Files{};
		Server::FHeaders AsSal{}, AsEva{};
		st_id Letter = 0, HerFile = 0, OthersFile = 0, OtherCompanysFile = 0;
		FLetterWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tletter"})
		{
			AsSal = LogIn("sal", SalPw);
			AsEva = LogIn("eva", EvaPw);
			AsSystem([&](FEnv& Env)
			{
				const st_id Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const auto Write = [&](st_id Whose, st_id Of, st_id& File)
				{
					File = Base::AddFile(Env, "page.txt", "a page").Id();
					return Base::Create(Env["tletter.letter"], Env.Vals({{"name", "letter"}, {"user_id", FValue::Ref(Whose)}, {"company_id", FValue::Ref(Of)}, {"page", FValue::Ref(File)}})).Id();
				};
				Letter = Write(Eva, Company, HerFile);
				Write(Sal, Company, OthersFile);
				Write(Eva, Elsewhere, OtherCompanysFile);
				Env.Commit();
			});
		}
		FLetterWorld(const FLetterWorld&) = delete;
		FLetterWorld& operator=(const FLetterWorld&) = delete;
		FLetterWorld(FLetterWorld&&) = delete;
		FLetterWorld& operator=(FLetterWorld&&) = delete;
		~FLetterWorld() = default;

		// All Eva is told when she gives her letter this file, in every way there is.
		[[nodiscard]] FStrings Told(st_id File) const
		{
			const FJsonDoc In = FJsonDoc::array({FJsonDoc::array({4, File})});
			const FJsonDoc Values = {{"name", "x"}, {"user_id", Eva}, {"company_id", Company}, {"page", File}};
			FStrings Out;
			const auto Ask = [&](const char* Model, const std::string& Action, const FJsonDoc& Body)
			{ Out.push_back(SaidOf(On(AsEva, Model, Action, Body), File)); };
			for (const FJsonDoc& Given : {FJsonDoc{{"page", File}}, FJsonDoc{{"pages", In}}, FJsonDoc{{"pages", {{"add", {File}}}}}, FJsonDoc{{"pages", {File, HerFile}}}})
			{
				Ask("tletter.letter", "write", {{"ids", {Letter}}, {"values", Given}});
			}
			Ask("tletter.letter", "create", {{"values", Values}});
			Ask("tletter.letter", "onchange", {{"values", Values}, {"field", "name"}});
			Ask("res.users", "call/change_own_picture", {{"ids", FJsonDoc::array()}, {"args", {File}}});
			return Out;
		}
	};

	// Everything about one file, as its address answers.
	std::string Answered(const Server::FHeaders& Who, st_id File, const std::string& What, const Server::FHeaders& More = {})
	{
		Server::FHeaders Sent = Who;
		Sent.insert(Sent.end(), More.begin(), More.end());
		const Server::FReply Reply = Server::Handle("GET", "/api/files/" + std::to_string(File) + What, "", Sent);
		return std::to_string(Reply.Status) + " " + (Reply.Read ? "bytes" : Reply.Body);
	}

	void ServerFileSeenTestsEach()
	{
		Run("files: one on a record a rule or a company hides answers at each of its addresses as one that is not there (554)", []
		{
			const FLetterWorld World;
			for (const char* What : {"", "/content", "/show", "/small"})
			{
				const std::string Missing = Answered(World.AsEva, NoFile, What);
				CHECK(Missing.starts_with("404 "));
				CHECK_EQ(Answered(World.AsEva, World.OthersFile, What), Missing);
				CHECK_EQ(Answered(World.AsEva, World.OtherCompanysFile, What), Missing);
			}
			const Server::FHeaders Part{{"Range", "bytes=0-1"}};
			CHECK_EQ(Answered(World.AsEva, World.OthersFile, "/content", Part), Answered(World.AsEva, NoFile, "/content", Part));
			CHECK_EQ(Answered(World.AsEva, World.OtherCompanysFile, "/content", Part), Answered(World.AsEva, NoFile, "/content", Part));
			CHECK_EQ(Get(World.AsEva, World.HerFile).Body, "a page");
			CHECK_EQ(Get(World.AsSal, World.OthersFile).Body, "a page");
			CHECK_EQ(Get(World.AsSal, World.HerFile).Status, 404);
		});
		Run("files: naming a file that is somebody else's says no more than naming one that is not there (496)", []
		{
			const FLetterWorld World;
			const st_id Unsaved = Add(World.AsSal, "sal's");
			const FStrings Missing = World.Told(NoFile);
			for (const std::string& Said : Missing)
			{
				CHECK(Said.starts_with("422 ") && Has(Said, "or it belongs to another record"));
			}
			CHECK_EQ(World.Told(World.OthersFile), Missing);
			CHECK_EQ(World.Told(World.OtherCompanysFile), Missing);
			CHECK_EQ(World.Told(Unsaved), Missing);
			CHECK_EQ(Get(World.AsSal, Unsaved).Body, "sal's");
		});
		Run("files: a person's own file is taken, and one already on the record may be named again", []
		{
			const FLetterWorld World;
			const st_id Added = Add(World.AsEva, "hers");
			const st_id Second = Add(World.AsEva, "hers too");
			const auto Change = [&](const FJsonDoc& Values)
			{ return On(World.AsEva, "tletter.letter", "write", {{"ids", {World.Letter}}, {"values", Values}}).Error(); };
			CHECK_EQ(Change({{"page", World.HerFile}, {"pages", {Added}}}), "");
			CHECK_EQ(Change({{"pages", {Added, Second}}}), "");
			CHECK_EQ(Change({{"pages", {{"add", {Second, Second}}}}}), "");
			CHECK_EQ(Get(World.AsEva, Second).Body, "hers too");
		});
		Run("files: an app that links a file which is not there hears the words of one that is another's (496)", []
		{
			const FLetterWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Letter = Env["tletter.letter"].Browse({World.Letter});
				const char* const Said = "or it belongs to another record";
				CHECK_ERROR(Said, Env.Atomic([&]
				{
					Base::Write(Letter, Env.Vals({{"page", FValue::Ref(NoFile)}}));
				}));
				CHECK_ERROR(Said, Env.Atomic([&]
				{
					Base::Write(Letter, Env.Vals({{"pages", FValue::Ids({NoFile})}}));
				}));
				CHECK_ERROR(Said, Base::Write(Letter, Env.Vals({{"page", FValue::Ref(World.OthersFile)}})));
			});
		});
	}
} // namespace

extern const FArea ServerFileSeenTests;
constinit const FArea ServerFileSeenTests("files seen", {&AppTletter}, ServerFileSeenTestsEach);

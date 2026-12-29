// The keys code calls methods and reads fields by (Detail::FKey): when they get their numbers, that a wrong signature is refused at
// each use, and that the host finds a library's keys in its memory as it mounts it (src/mounting/LibraryKeys.h).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Values.h"
#include "mounting/AppsFolder.h"
#include "mounting/LibraryFile.h"
#include "mounting/LibraryKeys.h"
#include "worlds/HeardLog.h"
#include "worlds/OtherHost.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <latch>
#include <memory>
#include <set>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

static constexpr TMethod<int64_t()> PassedKeys{"_passed_keys"};

namespace
{
	void NumberTests()
	{
		Run("keys: threads that use a new key at once see one number and its name", []
		{
			const TMethod<int64_t(int64_t)> New{"t_key_of_many"}; // of the test alone: those of the program have their numbers since it started
			constexpr int Threads = 16;
			std::latch Together(Threads);
			std::array<Detail::FKey::FNumbers, Threads> Seen{};
			{
				std::vector<std::jthread> Running;
				Running.reserve(Seen.size());
				for (Detail::FKey::FNumbers& Mine : Seen)
				{
					Running.emplace_back([&]
					{
						Together.arrive_and_wait();
						Mine = New.Numbers();
					});
				}
			}
			const st_name Name = Core::MakePermanentName("t_key_of_many");
			for (const Detail::FKey::FNumbers& Mine : Seen)
			{
				CHECK(Core::IsSameName(Mine.Name, Name) && Mine.Method != 0 && Mine.Method == Seen.at(0).Method);
			}
		});
		Run("keys: a constant key keeps its numbers in itself, and a copy asks for its own", []
		{
			static constexpr TMethod<void()> Written{"t_key_kept"};
			const uint32_t First = Written.Numbers().Method;
			const TMethod<void()> Copied = Written;
			TMethod<void()> Assigned{"t_key_other"};
			CHECK(Assigned.Numbers().Method != First);
			Assigned = Written;
			{
				const FOtherHost None(nullptr); // nobody is there to ask
				CHECK_EQ(Written.Numbers().Method, First);
				CHECK_ERROR("'t_key_kept' was used before its app was mounted", Copied.Numbers());
				CHECK_ERROR("'t_key_kept' was used before its app was mounted", Assigned.Numbers());
			}
			CHECK(Copied.Numbers().Method == First && Assigned.Numbers().Method == First);
			CHECK_EQ(FName("t_key_kept").NameNumber(), Core::MakePermanentName("t_key_kept"));
			FName Early("t_key_moved");
			FName Given("t_key_other");
			CHECK(Given.NameNumber() != Early.NameNumber());
			Given = FName("t_key_moved"); // it lets go of the number it had
			const FName Taken = std::move(Early);
			CHECK(Core::IsSameName(Given.NameNumber(), Core::MakePermanentName("t_key_moved")) && Core::IsSameName(Taken.NameNumber(), Given.NameNumber()));
			CHECK(std::string_view(Taken.Text) == "t_key_moved" && Taken.Signature == Detail::FKey::OnlyAName);
			CHECK_EQ(TField<int64_t>("t_key_field").Numbers().Method, 0U);
		});
		Run("keys: a name no memory is found for is not kept as none, and none is a method of its own", []
		{
			st_host_api Short = *GApi;
			Short.make_permanent_name = [](const char*, uint64_t) -> st_name
			{ return 0; };
			const TMethod<bool()> Early{"t_key_early"};
			{
				const FOtherHost Forgetful(&Short);
				CHECK_ERROR("there is no memory left for the name 't_key_early'", Early.Bind());
			}
			CHECK_EQ(Core::MethodId(0, 1), 0U);
			CHECK(Core::IsSameName(Early.NameNumber(), Core::MakePermanentName("t_key_early")));
		});
		Run("keys: what a refused app declared is taken back without asking for memory, and keeps its number", []
		{
			static_assert(noexcept(std::declval<Core::FMethodsDeclaredHere&>().TakeBack()));
			const st_name Name = Core::MakePermanentName("t_key_taken_back");
			const uint32_t Before = Core::MethodCount();
			const uint32_t Number = Core::MethodId(Name, 1);
			const uint32_t Other = Core::MethodId(Name, 2); // both may be asked for: nobody has said which it is
			CHECK(Number == Before + 1 && Other == Before + 2 && Core::MethodId(Name, 1) == Number);
			CHECK(Core::MethodFind(Name) == 0 && Core::StateOfMethod(Number) == Core::EMethodState::Unknown);
			{
				Core::FMethodsDeclaredHere Here;
				CHECK(Core::MethodId(Name, 1) == Number && Core::DeclareMethod(Number) && Core::DeclareMethod(Number) && !Core::DeclareMethod(Other));
				CHECK(Core::MethodId(Name, 2) == 0 && Core::MethodFind(Name) == Number);
				CHECK(Core::StateOfMethod(Number) == Core::EMethodState::Declared && Core::StateOfMethod(Other) == Core::EMethodState::DeclaredOtherwise);
				CHECK(Here.Asked() == std::set<uint32_t>{Number}); // the other was refused, and not given
				Here.TakeBack();
				Here.TakeBack(); // nothing is left to take
			}
			CHECK(Core::MethodFind(Name) == 0 && Core::MethodName(Number) == Name && Core::MethodSig(Number) == 1);
			CHECK(Core::DeclareMethod(Other) && !Core::DeclareMethod(Number) && Core::MethodSig(Other) == 2); // another signature is free now
			CHECK(!Core::DeclareMethod(0) && !Core::DeclareMethod(Core::MethodCount() + 1) && Core::MethodSig(Core::MethodCount() + 1) == 0);
			CHECK_EQ(Core::MethodCount(), Before + 2);
		});
		Run("keys: the methods every model has are found by their names, as a field asks for its default", []
		{
			for (const char* const Name : {"create", "write", "unlink", "search", "search_count", "display_name", "_default_today", "_default_now", "_default_company"})
			{
				const uint32_t Number = Core::MethodFind(Core::MakePermanentName(Name));
				CHECK(Number != 0 && Core::StateOfMethod(Number) == Core::EMethodState::Declared);
			}
		});
		Run("keys: a method known with other arguments or another result is refused in words, at the call and wherever a number is asked", []
		{
			CHECK(Start(Storage("method_keys")));
			CHECK(Install({"contacts"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}}));
			const TMethod<int64_t()> OtherResult{"greeting"};
			const TMethod<std::string_view(int64_t)> OtherArguments{"greeting"};
			const TMethod<std::string_view()> Right{"greeting"};
			for (int Time = 0; Time < 2; ++Time) // the first refusal is not kept as a number
			{
				CHECK_ERROR("method 'greeting' is already declared with a different signature", OtherResult(Ada));
				CHECK_ERROR("method 'greeting' is already declared with a different signature", OtherArguments(Ada, 1));
				CHECK_ERROR("method 'greeting' is already declared with a different signature", OtherResult.Bind());
			}
			CHECK_EQ(std::string(Right(Ada)), "Hello Ada");
		});
	}

	void LibraryTests()
	{
		Run("keys: an app that only calls a method as if it gave something else is refused as it is mounted, and as often as it is tried", []
		{
			std::string ErrorText;
			for (int Time = 0; Time < 2; ++Time)
			{
				for (const char* Wrong : {"/key_own", "/key_lent"})
				{
					CHECK(!Host::LoadApp(std::string(STRATA_FIXTURES_DIR) + Wrong + STRATA_LIB_EXT, ErrorText));
					CHECK(Has(ErrorText, "method 'greeting' is already declared with a different signature"));
				}
				CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/key_base" STRATA_LIB_EXT, ErrorText));
				CHECK(Has(ErrorText, "method 'display_name' is already declared with a different signature"));
				for (const char* Own : {"_key_own_asked", "_key_lent_asked", "_key_base_asked"})
				{
					CHECK_EQ(Core::MethodFind(Core::MakePermanentName(Own)), 0U); // what came with them went again
				}
			}
			ErrorText.clear();
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/key_quiet" STRATA_LIB_EXT, ErrorText)); // the same in comments, and switched off
			CHECK_EQ(ErrorText, std::string());
		});
		Run("keys: of the apps in one folder those that call a method wrongly are refused, wherever their names stand, and never the app that has it", []
		{
			const FFolder Folder;
			for (const char* Name : {"key_ahead", "key_apart", "key_owner"})
			{
				Folder.Put(Name);
			}
			FStrings Errors;
			CHECK_EQ(Host::LookAgain(Errors), FStrings{"key_owner"});
			CHECK(Errors.size() == 2 && Has(Errors.at(0), "key_ahead" STRATA_LIB_EXT ": method 't_key_owned' is already declared with a different signature"));
			CHECK(Errors.size() == 2 && Has(Errors.at(1), "key_apart" STRATA_LIB_EXT ": it calls 't_key_owned' with other arguments or another result than declared"));
			const auto IsMounted = [](const std::string& Name)
			{ return std::ranges::any_of(Host::Apps(), [&](const Host::FAppInfo& App) noexcept
			  { return App.Name == Name; }); };
			CHECK(IsMounted("key_owner") && !IsMounted("key_ahead") && !IsMounted("key_apart"));
			CHECK(std::ranges::any_of(Host::Refused(), [](const Host::FRefused& One)
			{ return One.Name == "key_apart" && Has(One.Why, "it calls 't_key_owned'"); }));
			Errors.clear();
			CHECK_EQ(Host::LookAgain(Errors), FStrings{}); // tried again, and refused at once now
			CHECK(Errors.size() == 2 && Has(Errors.at(1), "key_apart" STRATA_LIB_EXT ": method 't_key_owned' is already declared with a different signature"));
		});
		Run("keys: those of a library that a program hands over by itself are looked at too", []
		{
			Core::FLibraryFile Library;
			std::string ErrorText;
			CHECK(Library.Hold(STRATA_FIXTURES_DIR "/key_base" STRATA_LIB_EXT, ErrorText) && Library.Load(ErrorText));
			CHECK(!Host::RegisterStatic(Library.Entry(), ErrorText));
			CHECK(Has(ErrorText, "method 'display_name' is already declared with a different signature"));
		});
		Run("keys: an app's functions take the SDK's keys in every way C++ hands one over", []
		{
			std::string ErrorText;
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/passedkeys" STRATA_LIB_EXT, ErrorText));
			CHECK_EQ(ErrorText, std::string());
			CHECK(Start(Storage("passed_keys")));
			CHECK(Install({"contacts", "passedkeys"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}}));
			CHECK_EQ(PassedKeys(Ada), 7); // the seven ways of PassedKeys.cpp
		});
	}

	void FindingTests()
	{
		Run("keys: in a library's memory a key is found where it lies whole, and nothing past the end is read", []
		{
			struct FRoom
			{
				alignas(Detail::FKey) std::array<std::byte, 4 * sizeof(Detail::FKey)> Bytes{};
				std::array<char, 8> Text{{'n', 'a', 'm', 'e'}};
			};
			const auto Room = std::make_unique<FRoom>(); // of its own, so that the address sanitizer sees what is read past it
			const Detail::FKey Key(Room->Text.data(), 5);
			const auto BytesAt = [](const void* Start, size_t Count) noexcept
			{ return Detail::ListOf(static_cast<const std::byte*>(Start), Count); };
			const auto Put = [&](size_t At, size_t Size)
			{
				Room->Bytes.fill(std::byte{});
				std::ranges::copy(BytesAt(&Key, sizeof(Key)).first(Size), Detail::ListOf(Room->Bytes.data(), Room->Bytes.size()).subspan(At).begin());
			};
			const TListView<const std::byte> All(Room->Bytes);
			const TListView<const std::byte> Text = BytesAt(Room->Text.data(), Room->Text.size());
			const auto Found = [&](TListView<const std::byte> Bytes, TListView<const std::byte> Texts, bool bWritten = true)
			{
				const std::vector<Core::FFoundKey> Keys = Core::KeysInParts(std::to_array<Core::FLibraryPart>({{.Bytes = Bytes, .bWritten = bWritten}, {.Bytes = Texts, .bWritten = false}}));
				if (Keys.size() == 1)
				{
					return std::string(Keys.at(0).bOwnName ? "one" : "one, its name elsewhere");
				}
				return std::string(Keys.empty() ? "none" : "many");
			};
			constexpr size_t Whole = sizeof(Detail::FKey);
			for (const size_t At : {size_t{0}, size_t{8}, 3 * Whole})
			{
				Put(At, Whole);
				const std::vector<Core::FFoundKey> Keys = Core::KeysInParts(std::to_array<Core::FLibraryPart>({{.Bytes = All, .bWritten = true}, {.Bytes = Text, .bWritten = false}}));
				CHECK(Keys.size() == 1 && static_cast<const void*>(Keys.at(0).Key) == &Room->Bytes.at(At) && std::string(Keys.at(0).Key->Text) == "name" && Keys.at(0).Key->Signature == 5);
				CHECK_EQ(Found(All, Text, false), "none"); // it could not keep its numbers there
				CHECK_EQ(Found(All.first(At + Whole), Text), "one");
				CHECK_EQ(Found(All.first(At + Whole - 1), Text), "none");
				CHECK_EQ(Found(All.first(At + 16), Text), "none"); // the mark alone
			}
			Put(Whole, Whole);
			CHECK_EQ(Found(All.subspan(1), Text), "one"); // a part that does not begin where a key could
			CHECK_EQ(Found(All.subspan(Whole), Text), "one");
			CHECK_EQ(Found(All.subspan(Whole + 8), Text), "none");
			CHECK_EQ(Found({}, Text), "none");
			CHECK_EQ(Found(All, {}), "one, its name elsewhere");
			CHECK_EQ(Found(All, Text.first(4)), "one, its name elsewhere"); // it does not end there
			CHECK_EQ(Found(All, Text.first(5)), "one");
			CHECK_EQ(Found(All, Text.subspan(1)), "one, its name elsewhere");
			Put(Whole, 15); // a mark that is not whole
			CHECK_EQ(Found(All, Text), "none");
		});
		Run("keys: those of this program are found in it, and have had their numbers since it started", []
		{
			const auto Parts = Core::PartsOf(Detail::AddressOfFunction(&FindingTests));
			CHECK(std::ranges::any_of(Parts, &Core::FLibraryPart::bWritten) && !std::ranges::all_of(Parts, &Core::FLibraryPart::bWritten));
			const std::vector<Core::FFoundKey> Keys = Core::KeysInParts(Parts);
			CHECK_EQ(std::ranges::count(Keys, static_cast<const Detail::FKey*>(&PassedKeys), &Core::FFoundKey::Key), 1);
			CHECK(std::ranges::all_of(Keys, &Core::FFoundKey::bOwnName) && Base::DisplayName.Kept.load() != 0);
		});
		Run("keys: what a program may not write to as it runs is no place for one, though the system wrote addresses into it as it was loaded", []
		{
			static const std::array<const char*, 2> Named{{"a constant", "that holds addresses"}};
			static constinit std::atomic<const char*> Changed{"what may change"};
			const auto Parts = Core::PartsOf(Detail::AddressOfFunction(&FindingTests));
			const auto IsWritten = [&](const void* Place)
			{
				const auto At = std::bit_cast<uintptr_t>(Place);
				const auto Part = std::ranges::find_if(Parts, [At](const Core::FLibraryPart& One) noexcept
				{
					const auto Begin = std::bit_cast<uintptr_t>(One.Bytes.data());
					return At >= Begin && At - Begin < One.Bytes.size();
				});
				CHECK(Part != Parts.end());
				return Part != Parts.end() && Part->bWritten;
			};
			CHECK(!IsWritten(&Named));
			CHECK(IsWritten(&Changed));
		});
		Run("keys: one whose name was made as the library was loaded is left to its first use, and the log says so of the app", []
		{
			static constinit TMethod<int64_t()> Late{"t_key_late"}; // right as this program starts, which looks for its keys too
			const std::string Name = "display_name";                // it is found under it, and gives a text
			const auto Mount = []
			{
				const FHeardLog Log;
				Core::BindKeysOf(Detail::AddressOfFunction(&FindingTests), "late_app");
				return Log.Text();
			};
			CHECK_EQ(Mount(), "");
			Late = TMethod<int64_t()>("display_name");
			CHECK_ERROR("method 'display_name' is already declared with a different signature", static_cast<void>(Mount())); // while the name is the program's own, the wrong key is refused at once
			Late = TMethod<int64_t()>(Name.c_str());
			Late.Kept = 1; // of a try that was taken back
			const std::string Said = Mount();
			CHECK(Said.starts_with("strata: app 'late_app': the key ") && Said.ends_with(" checked when it is first used, not now\n"));
			CHECK_EQ(std::ranges::count(Said, '\n'), 1);
			CHECK_EQ(Late.Kept.load(), uint64_t{0});
			CHECK_ERROR("method 'display_name' is already declared with a different signature", Late.Bind());
			Late = TMethod<int64_t()>("t_key_late");
			CHECK_EQ(Mount(), "");
		});
	}
} // namespace

// Called as if it gave a number by a key of this program, until an app declares it as giving text.
static constexpr TMethod<int64_t()> ByTheProgram{"t_key_of_the_program"};
STRATA_STATIC_APP(AppTkeyProgram, "tkeyprogram", "1.0", "")
{
	App.Extend("res.partner").Method(TMethod<std::string_view()>("t_key_of_the_program"), [](TCall<std::string_view()>&) -> std::string_view
	{ return "text"; });
}

namespace
{
	void LaterTests()
	{
		Run("keys: an app is mounted though what was there before calls its method wrongly; the log says so once, and the call is refused", []
		{
			std::string ErrorText;
			const FHeardLog Log;
			CHECK(Host::RegisterStatic(&AppTkeyProgram, ErrorText));
			CHECK_EQ(Log.Text(), "strata: this program: it calls 't_key_of_the_program' with other arguments or another result than declared. The call is refused when it is made\n");
			CHECK(!Host::RegisterStatic(&AppTkeyProgram, ErrorText)); // there already
			CHECK_EQ(std::ranges::count(Log.Text(), '\n'), 1);
			CHECK(Start(Storage("key_of_the_program")));
			CHECK(Install({"tkeyprogram"}));
			const auto Handle = Host::NewEnv();
			const FRecordset Ada = Base::Create(FEnv(Handle.get())["res.partner"], FEnv(Handle.get()).Vals({{"name", "Ada"}}));
			CHECK_ERROR("has no method 't_key_of_the_program'", ByTheProgram(Ada));
			CHECK_ERROR("is already declared with a different signature", TMethod<int64_t()>("t_key_of_the_program")(Ada));
		});
	}

	void MountingMethodKeyTestsEach()
	{
		NumberTests();
		LibraryTests();
		FindingTests();
		LaterTests(); // last: a wrong key of this program is found from then on
	}
} // namespace

extern const FArea MountingMethodKeyTests;
constinit const FArea MountingMethodKeyTests("keys of methods and fields", {}, MountingMethodKeyTestsEach);

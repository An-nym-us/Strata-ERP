// The few files that see memory as another type (SdkValueParts.h, SdkMemory.h, AppHandles.h, SocketAddress.h) and the key
// maker of OpenSslParts.h: what is not what it is taken for is refused, never read.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/AppHandles.h"
#include "models/Definitions.h"
#include "server/OpenSslParts.h"
#include "wire/SocketAddress.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#	include <WinSock2.h>
#	include <ws2ipdef.h>
#endif

using namespace Strata;

namespace
{
	// Whether this is refused as a mistake of the code that asked for it.
	template <typename WorkType>
	bool IsMistake(const WorkType& Work)
	{
		try
		{
			Work();
		}
		catch (const std::logic_error&)
		{
			return true;
		}
		return false;
	}

	void ValueTests()
	{
		Run("values: what one holds is read as its own kind alone, and one that holds nothing gives nothing", []
		{
			const std::array<st_id, 2> Two{{5, 7}};
			const st_value Number = Detail::WholeValue<ST_DATE>(-3);
			const st_value Half = Detail::FractionValue(0.5);
			const st_value Word = Detail::TextValue("word");
			const st_value Records = Detail::IdsValue<ST_IDS_ADD>(Two.data(), 2);
			CHECK_EQ(Detail::WholeIn(Number), -3);
			CHECK_EQ(Detail::FractionIn(Half), 0.5);
			CHECK_EQ(Detail::TextIn(Word), "word");
			CHECK(std::ranges::equal(Detail::IdsIn(Records), Two));
			CHECK_ERROR("was read as a whole number", Detail::WholeIn(Word));
			CHECK_ERROR("was read as a whole number", Detail::WholeIn(Half));
			CHECK_ERROR("was read as a fraction", Detail::FractionIn(Number));
			CHECK_ERROR("was read as text", Detail::TextIn(Number));
			CHECK_ERROR("was read as text", Detail::TextIn(Records));
			CHECK_ERROR("was read as a list of records", Detail::IdsIn(Word));
			CHECK_ERROR("was read as a pointer", Detail::PointedAtBy<st_domain>(Number));
			CHECK_ERROR("was read as a pointer", Detail::CommandsIn(Detail::PointerValue(&Number)));
			const st_value None = Detail::NoValue();
			CHECK_EQ(Detail::FractionIn(None), 0.0);
			CHECK(Detail::WholeIn(None) == 0 && Detail::TextIn(None).empty() && Detail::IdsIn(None).empty());
			CHECK(!Detail::PointedAtBy<st_domain>(None) && Detail::CommandsIn(None).empty());
			// review: kinds that do not exist yet, as a newer app might send one to an older host
			st_value Unknown = Number;
			Unknown.type = 33; // whose bit would be that of ST_BOOL
			CHECK_ERROR("a value of kind 33", Detail::WholeIn(Unknown));
		});
		Run("values: a list that is nowhere, or where no such thing can stand, is refused, and so is a text longer than a length says", []
		{
			alignas(st_id) const std::array<char, 24> Room{};
			CHECK_ERROR("lists 1 things", Detail::IdsIn(Detail::IdsValue(nullptr, 1)));
			CHECK(Detail::IdsIn(Detail::IdsValue(nullptr, 0)).empty());
			CHECK_ERROR("lists 1 things", Detail::CommandsIn(Detail::PointerValue<ST_COMMANDS>(nullptr, 1)));
			const void* const Between = std::span(Room).subspan(1).data();
			CHECK_ERROR("points at no place", Detail::CommandsIn(Detail::PointerValue<ST_COMMANDS>(Between, 0)));
			st_value Word = Detail::TextValue(std::string_view());
			Word.len = 3;
			CHECK_ERROR("lists 3 things", Detail::TextIn(Word));
			CHECK_ERROR("lists 3 things", FValue(Word).AsStr()); // and an app that hands one over is refused, the server goes on
			CHECK_ERROR("lists 3 things", Detail::TCellCodec<std::string_view>::Val(Word));
			CHECK_ERROR("lists 3 things", TAbi<std::string_view>::FromValue(nullptr, Word));
			CHECK_ERROR("points at no place", TAbi<FDomain>::FromValue(nullptr, Detail::PointerValue(Between)));
			CHECK_EQ(TAbi<FDomain>::FromValue(nullptr, Word).n, 0U);
			const std::string_view Long{Room.data(), size_t{UINT32_MAX} + 1}; // never read, so it need not be there
			CHECK_ERROR("longer than a value can be", static_cast<void>(FValue(Long)));
			CHECK_EQ(Detail::TextValue(Long.substr(1)).len, UINT32_MAX);
		});
		Run("values: bytes sort by what they are, not by where they stand, and text comes after every number", []
		{
			const std::string_view Both = "ba";
			const std::string_view Later = Both.substr(0, 1);
			const std::string_view First = Both.substr(1); // what sorts later stands before
			const auto Order = [](const FValue& Left, const FValue& Right)
			{ return Detail::ValueOrder(Left.Raw, Right.Raw); };
			CHECK_EQ(Order(FValue::Bytes(Later), FValue::Bytes(First)), 1);
			CHECK_EQ(Order(FValue::Bytes(First), FValue::Bytes(Later)), -1);
			CHECK_EQ(Order(FValue::Bytes(std::string("same")), FValue::Bytes(std::string("same"))), 0);
			CHECK_EQ(Order("", INT64_MAX), 1);
			CHECK_EQ(Order(INT64_MAX, ""), -1);
			CHECK_EQ(Order(FValue(), ""), -1);
			CHECK_EQ(Order(2, 1.5), 1);
		});
	}

	void MemoryTests()
	{
		Run("memory: text and bytes are the same bytes, and what is not there or not whole is refused", []
		{
			std::string Text = "abc";
			CHECK_EQ(Detail::BytesOf(Text).size(), size_t{3});
			CHECK_EQ(Detail::TextFrom(Detail::BytesOf(Text).data(), 2), "ab");
			CHECK_EQ(Detail::RoomIn(Text, 1).size(), size_t{2});
			Detail::RoomIn(Text, 1).at(0) = 'x';
			CHECK_EQ(Text, "axc");
			CHECK(Detail::RoomIn(Text, 3).empty());
			CHECK(IsMistake([&]
			{ Detail::RoomIn(Text, 4); }));
			CHECK(Detail::TextFrom(nullptr, 0).empty());
			CHECK(IsMistake([]
			{ Detail::TextFrom(nullptr, 1); }));
			const std::vector<st_id> Ids{1, -2};
			const std::string Kept(Detail::TextOver(TListView<const st_id>(Ids)));
			CHECK(Kept.size() == 16 && std::ranges::equal(Detail::ValuesOver<st_id>(Kept), Ids));
			CHECK(IsMistake([&]
			{ Detail::ValuesOver<st_id>(std::string_view(Kept).substr(0, 9)); }));
			CHECK(IsMistake([&]
			{ Detail::ValuesOver<st_id>(std::string_view(Kept).substr(1, 8)); }));
		});
		Run("memory: a part finds what holds it by its distance, which is never behind its start", []
		{
			struct FHolder
			{
				int64_t First = 4;
				int64_t Part = 0;
			};
			const FHolder Holder;
			CHECK_EQ(Detail::BytesBetween(&Holder, &Holder.Part), size_t{8});
			CHECK_EQ(Detail::HolderOf<FHolder>(&Holder.Part, 8).First, 4);
			CHECK(IsMistake([&]
			{ Detail::BytesBetween(&Holder.Part, &Holder); }));
			CHECK(IsMistake([&]
			{ Detail::BytesBetween(nullptr, &Holder); }));
		});
		Run("memory: a handle and a method's address lead back to what they were made from", []
		{
			Core::FAppDef App;
			App.Name = "kept";
			CHECK_EQ(Core::HostSide(Core::AppSide<st_appdef>(&App))->Name, "kept");
			CHECK(Core::HostSide(static_cast<st_vals*>(nullptr)) == nullptr);
			int (*const Function)(int) = [](int Number)
			{ return Number + 1; };
			CHECK_EQ(Detail::FunctionAt<int (*)(int)>(Detail::AddressOfFunction(Function))(4), 5);
		});
	}

	void AddressTests()
	{
		Run("memory: a computer's address is read as the kind it says it is", []
		{
			sockaddr_storage Room{};
			sockaddr& Address = RequirePointed(Network::AddressIn(Room));
			CHECK(!Network::Version4Of(Address) && !Network::Version6Of(Address));
			Address.sa_family = AF_INET;
			CHECK(Network::Version4Of(Address) && !Network::Version6Of(Address));
			Address.sa_family = AF_INET6;
			CHECK(!Network::Version4Of(Address) && Network::Version6Of(Address));
			constexpr size_t Long = sizeof(sockaddr_in6);
			CHECK(Network::BytesOfAddress(&Address, Long).size() == Long && Network::AddressOver(Network::BytesOfAddress(&Address, Long)).sa_family == AF_INET6);
			CHECK(IsMistake([&]
			{ Network::AddressOver(Network::BytesOfAddress(&Address, Long).first(sizeof(sockaddr) - 1)); }));
			CHECK(IsMistake([&]
			{ Network::AddressOver(Network::BytesOfAddress(&Address, Long).subspan(1)); }));
			CHECK(IsMistake([&]
			{ Network::BytesOfAddress(&Address, sizeof(sockaddr) - 1); }));
			CHECK(IsMistake([&]
			{ Network::BytesOfAddress(&Address, sizeof(sockaddr_storage) + 1); }));
			CHECK(IsMistake([]
			{ Network::BytesOfAddress(nullptr, sizeof(sockaddr)); }));
		});
		Run("keys: one is made of the kind, the curve and the size asked for, and of nothing OpenSSL does not know", []
		{
			using Core::OpenSsl::NewKeyOf;
			std::array<char, 32> Curve{};
			CHECK(EVP_PKEY_get_group_name(NewKeyOf("EC", "P-384").get(), Curve.data(), Curve.size(), nullptr) == 1 && std::string_view(Curve.data()) == "secp384r1");
			CHECK_EQ(EVP_PKEY_get_bits(NewKeyOf("RSA", nullptr, 1024).get()), 1024);
			CHECK_ERROR("a key cannot be made", NewKeyOf("no kind"));
			CHECK_ERROR("a key cannot be made", NewKeyOf("EC", "no curve"));
			ERR_clear_error();
		});
	}

	void BasicsMemoryStepTestsEach()
	{
		ValueTests();
		MemoryTests();
		AddressTests();
	}
} // namespace

extern const FArea BasicsMemoryStepTests;
constinit const FArea BasicsMemoryStepTests("memory steps", {}, BasicsMemoryStepTestsEach);

// Passwords: made into the text that is kept, and checked against it. See Crypto.h.
#include "basics/CryptoParts.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"

#include <Strata/Sdk.h>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <semaphore>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core::Crypto
{
	namespace
	{
		// The costs of a new password. RFC 9106's second recommendation keeps 64 MiB and
		// three passes with four lanes; one lane and two passes keep a login near a tenth of
		// a second on one core, which is what a server answering many people can pay.
		constexpr uint32_t PassesNow = 2;
		constexpr uint32_t MemoryNowKiB = uint32_t{64} * 1024;
		constexpr uint32_t LanesNow = 1;
		constexpr size_t SaltBytes = 16;
		constexpr size_t HashBytes = 32;

		// Costs a kept text may ask for at most. A kept text is data: one that asks for
		// terabytes of memory or a billion passes must not be able to stop the server.
		// No more memory than a new password gets: the HashesAtOnce turns count runs, so
		// this is what bounds what they hold together (4 x 64 MiB). More passes than a new one has
		// are for less memory: all in all no check costs more than four times a new one's.
		constexpr uint32_t MostMemoryKiB = MemoryNowKiB;
		constexpr uint32_t MostPasses = 64;
		constexpr uint64_t MostPassesTimesMemory = uint64_t{4} * PassesNow * MemoryNowKiB;
		constexpr uint32_t MostLanes = 16;
		// Odoo's own is 600,000 rounds, unless its password.hashing.rounds asks for more. Four times that take a second or two.
		constexpr uint32_t MostRounds = 2'400'000;

		// The pieces of a kept text between '$' signs; the first is empty.
		std::vector<std::string_view> Pieces(std::string_view Text)
		{
			std::vector<std::string_view> Out;
			size_t Start = 0;
			while (true)
			{
				const size_t Next = Text.find('$', Start);
				Out.push_back(Text.substr(Start, Next == std::string_view::npos ? std::string_view::npos : Next - Start));
				if (Next == std::string_view::npos)
				{
					return Out;
				}
				Start = Next + 1;
			}
		}

		bool Number(std::string_view Text, uint32_t Most, uint32_t& Out)
		{
			const std::optional<int64_t> Value = WholeNumber(Text);
			if (Text.size() > 10 || !Value || *Value <= 0 || std::cmp_greater(*Value, Most))
			{
				return false;
			}
			Out = NumberAs<uint32_t>(*Value);
			return true;
		}

		struct FKdfFree
		{
			void operator()(EVP_KDF* Kdf) const noexcept
			{
				EVP_KDF_free(Kdf);
			}
			void operator()(EVP_KDF_CTX* Ctx) const noexcept
			{
				EVP_KDF_CTX_free(Ctx);
			}
		};

		// Kept: a login may still wait for its turn when the program ends.
		std::counting_semaphore<HashesAtOnce>& HashTurns() noexcept
		{
			static TKeptToTheEnd<std::counting_semaphore<HashesAtOnce>> const Turns(HashesAtOnce);
			return *Turns;
		}
		std::atomic<int> GHashesRunning{0};
		std::atomic<int> GMostHashes{0};
		std::atomic<uint64_t> GArgon2idRuns{0};
		std::atomic<EFault> GFault{EFault::None};

		// One of the HashesAtOnce turns, held while it lives: a slow hash waits here for a free turn before it takes its memory
		// or its processor.
		struct FHashTurn
		{
			FHashTurn() noexcept
			{
				HashTurns().acquire();
				const int Now = ++GHashesRunning;
				int Most = GMostHashes.load();
				while (Now > Most && !GMostHashes.compare_exchange_weak(Most, Now))
				{
				}
			}
			~FHashTurn()
			{
				--GHashesRunning;
				HashTurns().release();
			}
			FHashTurn(const FHashTurn&) = delete;
			FHashTurn& operator=(const FHashTurn&) = delete;
			FHashTurn(FHashTurn&&) = delete;
			FHashTurn& operator=(FHashTurn&&) = delete;
		};

		// Bytes given to OpenSSL, whose parameters are of a kind it could write to: so it gets a copy, and since they may be a
		// password, nothing of that is left in memory afterwards.
		class FGivenBytes
		{
		public:
			explicit FGivenBytes(std::string_view InBytes)
				: Bytes(InBytes)
			{
			}
			~FGivenBytes()
			{
				OPENSSL_cleanse(Bytes.data(), Bytes.size()); // untested: what is left in memory that was given back, no test sees
			}
			FGivenBytes(const FGivenBytes&) = delete;
			FGivenBytes& operator=(const FGivenBytes&) = delete;
			FGivenBytes(FGivenBytes&&) = delete;
			FGivenBytes& operator=(FGivenBytes&&) = delete;

			// The parameter of this name; it points here.
			OSSL_PARAM As(const char* Name) noexcept
			{
				return OSSL_PARAM_construct_octet_string(Name, Bytes.data(), Bytes.size());
			}

		private:
			std::string Bytes;
		};
	} // namespace

	std::string Argon2id(std::string_view Password, std::string_view Salt, uint32_t Passes, uint32_t MemoryKiB, uint32_t Lanes,
	                     std::string_view Secret, std::string_view Extra, size_t Length)
	{
		std::unique_ptr<EVP_KDF, FKdfFree> const Kdf(GFault == EFault::NoArgon2id ? nullptr : EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr));
		if (!Kdf)
		{
			Fail("this OpenSSL has no Argon2id (3.2 or newer is needed)");
		}
		std::unique_ptr<EVP_KDF_CTX, FKdfFree> const Ctx(EVP_KDF_CTX_new(Kdf.get()));
		if (!Ctx)
		{
			Fail("Argon2id could not be started");
		}
		uint32_t Threads = 1;
		uint32_t Version = 0x13;
		FGivenBytes GivenPassword(Password);
		FGivenBytes GivenSalt(Salt);
		FGivenBytes GivenSecret(Secret);
		FGivenBytes GivenExtra(Extra);
		std::vector<OSSL_PARAM> Params;
		Params.push_back(GivenPassword.As(OSSL_KDF_PARAM_PASSWORD));
		Params.push_back(GivenSalt.As(OSSL_KDF_PARAM_SALT));
		Params.push_back(OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &Passes));
		Params.push_back(OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_THREADS, &Threads));
		Params.push_back(OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &Lanes));
		Params.push_back(OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &MemoryKiB));
		Params.push_back(OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_VERSION, &Version));
		if (!Secret.empty())
		{
			Params.push_back(GivenSecret.As(OSSL_KDF_PARAM_SECRET));
		}
		if (!Extra.empty())
		{
			Params.push_back(GivenExtra.As(OSSL_KDF_PARAM_ARGON2_AD));
		}
		Params.push_back(OSSL_PARAM_construct_end());
		std::string Out(Length, '\0');
		{
			const FHashTurn Turn;
			++GArgon2idRuns;
			if (EVP_KDF_derive(Ctx.get(), Detail::RoomIn(Out).data(), Length, Params.data()) != 1)
			{
				Fail("Argon2id");
			}
		}
		EFault Once = EFault::WrongArgon2idOnce;
		if ((GFault.compare_exchange_strong(Once, EFault::None) || GFault == EFault::WrongArgon2id) && !Out.empty())
		{
			Out.front() = NumberCutTo<char>(NumberCutTo<unsigned char>(Out.front()) ^ 1U);
		}
		return Out;
	}

	bool SelfTest(std::string& ErrorText)
	{
		try
		{ // RFC 9106 section 5.3: Argon2id with every input set, and the tag it gives
			const std::string Tag = Argon2id(std::string(32, '\x01'), std::string(16, '\x02'), 3, 32, 4, std::string(8, '\x03'), std::string(12, '\x04'), 32);
			if (Hex(Tag) == "0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659")
			{
				return true;
			}
			ErrorText = "Argon2id does not give RFC 9106's published value, so this OpenSSL cannot be trusted with passwords";
		}
		catch (const std::exception& Error)
		{
			ErrorText = Error.what();
		}
		return false;
	}

	int MostHashesAtOnce() noexcept
	{
		return GMostHashes.exchange(GHashesRunning.load());
	}

	uint64_t Argon2idRuns() noexcept
	{
		return GArgon2idRuns.exchange(0);
	}

	void InjectFault(EFault Fault) noexcept
	{
		GFault = Fault;
	}

	std::string Pbkdf2Sha512(std::string_view Password, std::string_view Salt, uint32_t Rounds, size_t Length)
	{
		std::string Out(Length, '\0');
		const TListView<const char> Given(Password);
		const FHashTurn Turn;
		if (PKCS5_PBKDF2_HMAC(Given.data(), NumberAs<int>(Given.size()), Detail::BytesOf(Salt).data(), NumberAs<int>(Salt.size()),
		                      NumberAs<int>(Rounds), EVP_sha512(), NumberAs<int>(Length), Detail::RoomIn(Out).data()) != 1)
		{
			Fail("PBKDF2");
		}
		return Out;
	}

	namespace
	{
		// How often a hash is worked out at most until two runs agree. Two are enough unless the computer made a mistake.
		constexpr int MostRunsOfAHash = 5;

		// What `Hash` gives, trusted only when it is `Want` or when two runs gave the same: a computer whose memory or processor
		// slips once in very many times would otherwise refuse somebody with the right password, or keep one nobody can log in
		// with. Every wrong password costs two runs, that of an unknown login too, so the two still take the same time.
		std::string HashAgreedOn(const std::function<std::string()>& Hash, std::string_view Want = {})
		{
			std::vector<std::string> Given;
			while (Given.size() < MostRunsOfAHash)
			{
				std::string Now = Hash();
				if ((!Want.empty() && SameSecret(Now, Want)) || std::ranges::find(Given, Now) != Given.end())
				{
					return Now;
				}
				Given.push_back(std::move(Now));
			}
			Fail("no two runs of a password's hash gave the same: this computer miscalculates");
		}

		thread_local FHashedAhead* GHashedAhead = nullptr; // the last one made on this thread that still lives
		std::atomic<void (*)()> GWhenHashing{nullptr};

		std::string HashNow(std::string_view Password)
		{
			if (void (*const Heard)() = GWhenHashing.load())
			{
				Heard();
			}
			const std::string Salt = RandomBytes(SaltBytes);
			const std::string Hash = HashAgreedOn([&]
			{ return Argon2id(Password, Salt, PassesNow, MemoryNowKiB, LanesNow, {}, {}, HashBytes); });
			return "$argon2id$v=19$m=" + std::to_string(MemoryNowKiB) + ",t=" + std::to_string(PassesNow) + ",p=" + std::to_string(LanesNow) + "$" + ToBase64(Salt, EBase64::Plain) + "$" + ToBase64(Hash, EBase64::Plain);
		}
	} // namespace

	FHashedAhead::FHashedAhead(std::string_view InPassword)
		: Password(InPassword), Hash(HashNow(InPassword)), Before(GHashedAhead)
	{
		GHashedAhead = this;
	}

	FHashedAhead::~FHashedAhead()
	{
		GHashedAhead = Before;
	}

	std::string FHashedAhead::TakeFor(std::string_view Text) noexcept
	{
		return Text == Password ? std::exchange(Hash, {}) : std::string();
	}

	void SetWhenHashing(void (*Heard)()) noexcept
	{
		GWhenHashing = Heard;
	}

	std::string HashPassword(std::string_view Password)
	{
		std::string const Ahead = (GHashedAhead != nullptr) ? GHashedAhead->TakeFor(Password) : std::string();
		return Ahead.empty() ? HashNow(Password) : Ahead;
	}

	namespace
	{
		// The pieces of $argon2id$v=19$m=..,t=..,p=..$salt$hash.
		bool CheckArgon2id(std::string_view Password, const std::vector<std::string_view>& Parts, bool& bReplace)
		{
			std::string Salt;
			std::string Want;
			uint32_t Memory = 0;
			uint32_t Passes = 0;
			uint32_t Lanes = 0;
			struct FCost
			{
				std::string_view Name;
				uint32_t Most;
				uint32_t* Into;
			};
			std::string_view Costs = Parts.at(3);
			for (const FCost& Cost : {FCost{.Name = "m=", .Most = MostMemoryKiB, .Into = &Memory}, FCost{.Name = "t=", .Most = MostPasses, .Into = &Passes}, FCost{.Name = "p=", .Most = MostLanes, .Into = &Lanes}})
			{
				if (Costs.substr(0, 2) != Cost.Name)
				{
					return false;
				}
				const size_t End = Costs.find(',');
				const std::string_view Value = Costs.substr(2, End == std::string_view::npos ? std::string_view::npos : End - 2);
				if (!Number(Value, Cost.Most, *Cost.Into))
				{
					return false;
				}
				Costs = End == std::string_view::npos ? std::string_view() : Costs.substr(End + 1);
			}
			if (!Costs.empty() || Memory < 8 * Lanes || NumberAs<uint64_t>(Passes) * Memory > MostPassesTimesMemory || !FromBase64(Parts.at(4), EBase64::Plain, Salt) || !FromBase64(Parts.at(5), EBase64::Plain, Want) || Salt.size() < 8 || Want.size() < 16 || Want.size() > 64)
			{
				return false;
			}
			const bool bMatch = SameSecret(HashAgreedOn([&]
			{ return Argon2id(Password, Salt, Passes, Memory, Lanes, {}, {}, Want.size()); }, Want),
			                               Want);
			bReplace = bMatch && (Memory != MemoryNowKiB || Passes != PassesNow || Lanes != LanesNow);
			return bMatch;
		}

		// The pieces of Odoo's (passlib) $pbkdf2-sha512$rounds$salt$hash.
		bool CheckPbkdf2(std::string_view Password, const std::vector<std::string_view>& Parts, bool& bReplace)
		{
			std::string Salt;
			std::string Want;
			uint32_t Rounds = 0;
			if (!Number(Parts.at(2), MostRounds, Rounds) || !FromBase64(Parts.at(3), EBase64::Passlib, Salt) || !FromBase64(Parts.at(4), EBase64::Passlib, Want) || Want.size() != 64)
			{
				return false;
			}
			const bool bMatch = SameSecret(HashAgreedOn([&]
			{ return Pbkdf2Sha512(Password, Salt, Rounds, Want.size()); }, Want),
			                               Want);
			bReplace = bMatch;
			return bMatch;
		}
	} // namespace

	bool CheckPassword(std::string_view Password, std::string_view Kept, bool& bReplace)
	{
		bReplace = false;
		const std::vector<std::string_view> Parts = Pieces(Kept);
		if (Parts.size() == 6 && Parts.at(0).empty() && Parts.at(1) == "argon2id" && Parts.at(2) == "v=19")
		{
			return CheckArgon2id(Password, Parts, bReplace);
		}
		if (Parts.size() == 5 && Parts.at(0).empty() && Parts.at(1) == "pbkdf2-sha512")
		{
			return CheckPbkdf2(Password, Parts, bReplace);
		}
		return false;
	}
} // namespace Strata::Core::Crypto

// Passwords, tokens and base64 held to values worked out elsewhere.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "server/OpenSslParts.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <openssl/crypto.h>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <openssl/err.h>
#include <openssl/x509.h>

using namespace Strata;

namespace
{
	// Passwords and tokens: OpenSSL's algorithms held to values worked out elsewhere
	// (RFC 9106's own test vector; Python's hashlib for Odoo's format).
	std::string PublicPart(const EVP_PKEY* Key)
	{
		unsigned char* Bytes = nullptr;
		const int Length = i2d_PUBKEY(Key, &Bytes);
		std::string Out(Detail::TextFrom(Bytes, static_cast<size_t>(Length)));
		OPENSSL_free(Bytes);
		return Out;
	}

	void CryptoTests()
	{
		using namespace Strata::Core;
		using OpenSsl::NewKeyOf;
		Run("passwords: Argon2id gives RFC 9106's published value", []
		{
			std::string ErrorText;
			CHECK(Crypto::SelfTest(ErrorText) && ErrorText.empty());
			CHECK_EQ(Crypto::Sha256Hex("strata"), std::string("82ba7e1f6f4171d3648bb4f785ca31992efe32df6e024acb5bccd297feb2f263"));
		});
		Run("names: a name the database makes is kept whole up to 63 bytes, and a longer one is cut to 54 and tagged by its hash, as Odoo does", []
		{
			CHECK_EQ(Crypto::NameForDatabase(std::string(63, 'x')), std::string(63, 'x'));
			CHECK_EQ(Crypto::NameForDatabase(std::string(64, 'x')), std::string(54, 'x') + "_7ce10097"); // Python's hashlib gives the same
			CHECK_EQ(Crypto::NameForDatabase(""), std::string());
		});
		Run("passwords: signing keys are taken of three kinds alone, and what is refused leaves no word behind for the next one", []
		{
			const std::string Curve = PublicPart(NewKeyOf("EC", "P-256").get());
			CHECK(Crypto::IsSigningKey(Curve) && Crypto::IsSigningKey(PublicPart(NewKeyOf("ED25519").get())) && Crypto::IsSigningKey(PublicPart(NewKeyOf("RSA", nullptr, 2048).get())));
			CHECK(!Crypto::IsSigningKey(PublicPart(NewKeyOf("RSA-PSS").get())) && !Crypto::IsSigningKey(PublicPart(NewKeyOf("X25519").get())));
			ERR_clear_error();
			CHECK(!Crypto::IsSigningKey("no key") && ERR_peek_error() == 0);
			CHECK(!Crypto::IsSignedBy("no key", "text", "signature") && ERR_peek_error() == 0);
			CHECK(!Crypto::IsSignedBy(Curve, "text", "no signature") && ERR_peek_error() == 0);
			CHECK(!Crypto::IsSignedBy(PublicPart(NewKeyOf("RSA", nullptr, 2048).get()), "text", std::string(256, 'x')) && ERR_peek_error() == 0);
		});
		Run("startup: an OpenSSL of more than a year ago is warned about", []
		{
			const auto Warned = [](const char* Version, const char* Today)
			{
				FDateValue Day;
				CHECK(FDateValue::Parse(Today, Day));
				return !Crypto::OldLibraryWarning(Version, Day).empty();
			};
			CHECK(!Warned("OpenSSL 3.5.4 30 Sep 2025", "2026-09-30"));
			CHECK(Warned("OpenSSL 3.5.4 30 Sep 2025", "2026-10-01"));
			CHECK(!Warned("OpenSSL 3.5.4", "2030-01-01")); // no date, nothing to say
			CHECK(Crypto::LibraryVersion().rfind("OpenSSL 3", 0) == 0);
		});
		Run("startup: the server refuses to start when Argon2id fails its self-test (X5)", []
		{
			constexpr auto Faults = std::to_array<std::pair<Crypto::EFault, const char*>>({{Crypto::EFault::NoArgon2id, "this OpenSSL has no Argon2id"},
			                                                                               {Crypto::EFault::WrongArgon2id, "does not give RFC 9106's published value"}});
			for (const auto& [Fault, Why] : Faults)
			{
				Crypto::InjectFault(Fault);
				std::string ErrorText;
				Server::FServer Server;
				const bool bStarted = Server.Start("127.0.0.1", 0, ErrorText);
				Crypto::InjectFault(Crypto::EFault::None); // before any CHECK, so a failure here cannot reach later tests
				CHECK(!bStarted && Server.Port() == 0);
				CHECK(Has(ErrorText, "the server does not start: ") && Has(ErrorText, Why));
			}
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText) && Server.Port() > 0);
			Server.Stop();
		});
		Run("passwords: at most four hashes are worked out at once, ours or Odoo's, the others wait (ROADMAP problem 1)", []
		{
			const std::string Salt = "0123456789abcdef";
			const std::string Odoo = "$pbkdf2-sha512$200000$" + Crypto::ToBase64(Salt, Crypto::EBase64::Passlib) + "$" + Crypto::ToBase64(Crypto::Pbkdf2Sha512("correct horse", Salt, 200000, 64), Crypto::EBase64::Passlib);
			Crypto::MostHashesAtOnce(); // the count starts again
			std::atomic<int> Failed{0};
			std::vector<std::thread> Logins;
			Logins.reserve(24);
			for (int Index = 0; Index < 24; ++Index)
			{
				Logins.emplace_back([&Failed, &Odoo, Index]
				{
					try
					{
						bool bReplace = false;
						if (Index % 2 == 0)
						{
							Crypto::HashPassword("correct horse");
						}
						else if (!Crypto::CheckPassword("correct horse", Odoo, bReplace))
						{
							++Failed;
						}
					}
					catch (const std::exception&)
					{
						++Failed;
					}
				});
			}
			for (std::thread& Login : Logins)
			{
				Login.join();
			}
			CHECK_EQ(Failed.load(), 0);
			CHECK_EQ(Crypto::MostHashesAtOnce(), Crypto::HashesAtOnce); // never more, and the four turns are used
		});
		Run("passwords: a kept text asking for more than 64 MiB is refused, so four turns hold 256 MiB at most", []
		{
			// Right texts for the password, at the limit and 8 KiB past it: only the size refuses one.
			const std::string Salt = Crypto::RandomBytes(16);
			const auto Kept = [&Salt](uint32_t MemoryKiB, const char* Passes = ",t=1")
			{
				const std::string Hash = Crypto::Argon2id("correct horse", Salt, 1, MemoryKiB, 1, {}, {}, 32);
				return "$argon2id$v=19$m=" + std::to_string(MemoryKiB) + Passes + ",p=1$" + Crypto::ToBase64(Salt, Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(Hash, Crypto::EBase64::Plain);
			};
			bool bReplace = false;
			CHECK(Crypto::CheckPassword("correct horse", Kept(64 * 1024), bReplace) && bReplace);
			CHECK(!Crypto::CheckPassword("correct horse", Kept((64 * 1024) + 8), bReplace));
			CHECK(!Crypto::CheckPassword("correct horse", Kept(64 * 1024, ",x=1"), bReplace)); // nor one whose costs are named otherwise
			// Many passes over little memory are fine; all in all no more than four times what a new password costs.
			const auto Costing = [&Salt](uint32_t MemoryKiB, uint32_t Passes)
			{ return "$argon2id$v=19$m=" + std::to_string(MemoryKiB) + ",t=" + std::to_string(Passes) + ",p=1$" + Crypto::ToBase64(Salt, Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(Crypto::Argon2id("correct horse", Salt, Passes, MemoryKiB, 1, {}, {}, 32), Crypto::EBase64::Plain); };
			CHECK(Crypto::CheckPassword("correct horse", Costing(8 * 1024, 64), bReplace));
			CHECK(!Crypto::CheckPassword("correct horse", Costing((8 * 1024) + 8, 64), bReplace));
		});
		Run("passwords: a kept password checks, a wrong one does not, and no two are kept alike", []
		{
			const std::string Kept = Crypto::HashPassword("correct horse");
			CHECK(Kept.rfind("$argon2id$v=19$m=65536,t=2,p=1$", 0) == 0);
			bool bReplace = true;
			CHECK(Crypto::CheckPassword("correct horse", Kept, bReplace));
			CHECK(!bReplace);
			CHECK(!Crypto::CheckPassword("correct horsE", Kept, bReplace));
			CHECK(!Crypto::CheckPassword("", Kept, bReplace));
			CHECK(Kept != Crypto::HashPassword("correct horse")); // a new salt each time
			CHECK(Crypto::NewToken() != Crypto::NewToken());
			CHECK_EQ(Crypto::NewToken().size(), size_t{43});
		});
		Run("passwords: a computer that works a hash out wrongly once neither refuses the right password nor keeps one nobody can use", []
		{
			const std::string Kept = Crypto::HashPassword("correct horse");
			bool bReplace = true;
			Crypto::Argon2idRuns();
			const bool bUsual = Crypto::CheckPassword("correct horse", Kept, bReplace);
			CHECK(bUsual && Crypto::Argon2idRuns() == 1); // a right one costs no more than before
			Crypto::InjectFault(Crypto::EFault::WrongArgon2idOnce);
			const bool bRight = Crypto::CheckPassword("correct horse", Kept, bReplace);
			CHECK(bRight && !bReplace && Crypto::Argon2idRuns() == 2);
			Crypto::InjectFault(Crypto::EFault::WrongArgon2idOnce);
			const bool bWrong = Crypto::CheckPassword("correct horsE", Kept, bReplace);
			CHECK(!bWrong && Crypto::Argon2idRuns() == 3); // the first two differ, so a third is asked
			Crypto::InjectFault(Crypto::EFault::WrongArgon2idOnce);
			const std::string New = Crypto::HashPassword("correct horse");
			CHECK_EQ(Crypto::Argon2idRuns(), uint64_t{3});
			CHECK(Crypto::CheckPassword("correct horse", New, bReplace));
		});
		Run("passwords: Odoo's kept passwords are accepted, and marked to be made again", []
		{
			const std::string Odoo = "$pbkdf2-sha512$25000$MDEyMzQ1Njc4OWFiY2RlZg$NAtVcXr7DbXedVbBm.JvbbmENXwAmeETSMIk.8rC9F5GBbGumPcNIpwLppBM7vaXnbPUqZhH3UgUjzNRgCPZMg";
			bool bReplace = false;
			CHECK(Crypto::CheckPassword("correct horse", Odoo, bReplace));
			CHECK(bReplace);
			CHECK(!Crypto::CheckPassword("correct horse!", Odoo, bReplace));
			// Rounds are data too: right texts for the password, at four times Odoo's own and one more (565).
			const auto WithRounds = [](uint32_t Rounds)
			{ return "$pbkdf2-sha512$" + std::to_string(Rounds) + "$" + Crypto::ToBase64("saltsalt", Crypto::EBase64::Passlib) + "$" + Crypto::ToBase64(Crypto::Pbkdf2Sha512("right", "saltsalt", Rounds, 64), Crypto::EBase64::Passlib); };
			CHECK(Crypto::CheckPassword("right", WithRounds(2'400'000), bReplace));
			CHECK(!Crypto::CheckPassword("right", WithRounds(2'400'001), bReplace));
		});
		Run("base64: each kind reads back what it wrote, and refuses the other kinds' letters", []
		{
			const std::string Bytes("\xfb\xff\x00\x01\xfe", 5);
			std::string Back;
			for (const Crypto::EBase64 Kind : {Crypto::EBase64::Standard, Crypto::EBase64::Plain, Crypto::EBase64::Url, Crypto::EBase64::Passlib})
			{
				CHECK(Crypto::FromBase64(Crypto::ToBase64(Bytes, Kind), Kind, Back) && Back == Bytes);
			}
			CHECK_EQ(Crypto::ToBase64(Bytes, Crypto::EBase64::Standard), std::string("+/8AAf4="));
			CHECK_EQ(Crypto::ToBase64(Bytes, Crypto::EBase64::Url), std::string("-_8AAf4"));
			CHECK_EQ(Crypto::ToBase64(Bytes, Crypto::EBase64::Passlib), std::string("./8AAf4"));
			CHECK(!Crypto::FromBase64("./8AAf4", Crypto::EBase64::Standard, Back));
			CHECK(!Crypto::FromBase64("+/8AAf4", Crypto::EBase64::Passlib, Back));
			for (const char* One : {"-/8AAf4=", "+_8AAf4="}) // the signs of both at once are neither
			{
				CHECK(!Crypto::FromBase64(One, Crypto::EBase64::Standard, Back) && !Crypto::FromBase64(One, Crypto::EBase64::Url, Back));
			}
			CHECK(!Crypto::FromBase64("+/8AAf4=", Crypto::EBase64::Passlib, Back));
			CHECK(!Crypto::FromBase64("AA=A", Crypto::EBase64::Standard, Back));
			// Read through OpenSSL, which would let some other characters pass as line ends: none does here.
			for (const char* Not : {"AAAA-", "AAAA=-", "AAA A", " AAAA", "AAAA\t", "AAAAA", "A", "AAAA===", "AA\032AA",
			                        "AAAA\n", "AA_A"})
			{
				CHECK(!Crypto::FromBase64(Not, Crypto::EBase64::Passlib, Back));
			}
			for (const char* Not : {"AAA A", " AAAA", "AAAA\t", "AAAAA", "A", "AAAA===", "AA.A", "AA\032AA",
			                        "A=AA"})
			{
				CHECK(!Crypto::FromBase64(Not, Crypto::EBase64::Standard, Back));
			}
			CHECK(Crypto::FromBase64("aGVs\r\nbG8=\n", Crypto::EBase64::Standard, Back) && Back == "hello"); // lines, as files have them
			CHECK(Crypto::FromBase64("aGVsbG8", Crypto::EBase64::Plain, Back) && Back == "hello");
			CHECK(Crypto::FromBase64("-_8=", Crypto::EBase64::Url, Back) && Back == "\xfb\xff");
			CHECK(Crypto::FromBase64("", Crypto::EBase64::Standard, Back) && Back.empty());
		});
		Run("passwords: a kept text that is broken or asks for huge costs is refused, never run", []
		{
			bool bReplace = false;
			for (const char* Bad : {"", "plain", "$argon2id$v=19$m=4294967295,t=2,p=1$MDEyMzQ1Njc4OWFiY2RlZg$MDEyMzQ1Njc4OWFiY2RlZjAxMjM0NTY3ODlhYmNkZWY",
			                        "$argon2id$v=19$m=65536,t=99999,p=1$MDEyMzQ1Njc4OWFiY2RlZg$MDEyMzQ1Njc4OWFiY2RlZjAxMjM0NTY3ODlhYmNkZWY",
			                        "$argon2id$v=19$m=65536,t=2,p=1$***$MDEyMzQ1Njc4OWFiY2RlZjAxMjM0NTY3ODlhYmNkZWY", "$argon2id$v=16$m=65536,t=2,p=1$MDEy$MDEy",
			                        "$pbkdf2-sha512$999999999999$MDEy$MDEy", "$pbkdf2-sha512$0$MDEyMzQ1Njc4OWFiY2RlZg$NAtV", "$argon2i$v=19$m=65536,t=2,p=1$MDEyMzQ1Njc4OWFiY2RlZg$MDEy",
			                        "$argon2id$v=19$m=65536,t=2,p=1,x=4$MDEyMzQ1Njc4OWFiY2RlZg$MDEyMzQ1Njc4OWFiY2RlZjAxMjM0NTY3ODlhYmNkZWY"})
			{
				CHECK(!Crypto::CheckPassword("anything", Bad, bReplace));
			}
			// Nor when the password is the right one: only the shape is wrong, or the salt or the result too short or too long.
			const auto Kept = [](size_t SaltBytes, size_t HashBytes, const std::string& More = "")
			{
				const std::string Salt(SaltBytes, 's');
				return "$argon2id$v=19$m=64,t=1,p=1" + More + "$" + Crypto::ToBase64(Salt, Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(Crypto::Argon2id("right", SaltBytes < 8 ? std::string(8, 's') : Salt, 1, 64, 1, {}, {}, HashBytes), Crypto::EBase64::Plain);
			};
			CHECK(Crypto::CheckPassword("right", Kept(8, 16), bReplace) && bReplace);
			CHECK(Crypto::CheckPassword("right", Kept(16, 64), bReplace));
			for (const std::string& Bad : {Kept(8, 15), Kept(8, 65), Kept(7, 32), Kept(8, 32, ",x=4")})
			{
				CHECK(!Crypto::CheckPassword("right", Bad, bReplace));
			}
			const std::string Rest = "$" + Crypto::ToBase64("saltsalt", Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(std::string(32, 'h'), Crypto::EBase64::Plain);
			CHECK(!Crypto::CheckPassword("right", "$argon2id$v=19$m=15,t=1,p=2" + Rest, bReplace)); // less memory than its lanes take
			const std::string Least = Crypto::Argon2id("right", "saltsalt", 1, 16, 2, {}, {}, 32);  // and the least they can do with
			CHECK(Crypto::CheckPassword("right", "$argon2id$v=19$m=16,t=1,p=2$" + Crypto::ToBase64("saltsalt", Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(Least, Crypto::EBase64::Plain), bReplace));
			const std::string Most = Crypto::Argon2id("right", "saltsalt", 8, 65536, 1, {}, {}, 32); // as much work as is done at all
			CHECK(Crypto::CheckPassword("right", "$argon2id$v=19$m=65536,t=8,p=1$" + Crypto::ToBase64("saltsalt", Crypto::EBase64::Plain) + "$" + Crypto::ToBase64(Most, Crypto::EBase64::Plain), bReplace));
		});
	}

	void BasicsCryptoTestsEach()
	{
		CryptoTests();
	}
} // namespace

extern const FArea BasicsCryptoTests;
constinit const FArea BasicsCryptoTests("passwords", {}, BasicsCryptoTestsEach);

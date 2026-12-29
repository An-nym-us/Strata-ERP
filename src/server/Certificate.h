// The certificate encrypted connections (HTTPS) are made with: Strata's own, made when it is needed, or one
// that was bought or given out. All of the work is OpenSSL's; this file only says what is in a certificate and where it is kept.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Strata::Core
{
	// What a file holds, as it is; empty when it cannot be read.
	std::string ReadWholeFile(const std::filesystem::path& File);

	// A certificate and its private key, as PEM texts.
	struct FCertificate
	{
		std::string Certificate{}; // with those it was signed by, if there are any
		std::string Key{};         // secret: never printed, and kept where only this user can read it
	};

	// How long a certificate Strata makes is good for, and how long before the end a new one is made.
	inline constexpr int CertificateDays = 397, RenewDays = 30;
	// How many names one of Strata's own is for at the most: those of networks the computer was on stay in it.
	inline constexpr size_t MostCertificateNames = 64;

	// A certificate signed by itself for the names and addresses given ("erp.example.com", "192.168.1.20").
	FCertificate MakeCertificate(const std::vector<std::string>& Names, int Days = CertificateDays);
	// Whether a certificate was made for a name or an address, read as a browser reads it.
	bool IsCertificateFor(const std::string& Certificate, const std::string& Name);
	// The names and addresses it was made for, the first one first.
	std::vector<std::string> NamesOfCertificate(const std::string& Certificate);
	// The same as people read them: "erp.example.com, 10.0.0.5"; "no name" for none.
	std::string NamesOfCertificateText(const std::string& Certificate);
	// How many whole days it is still good for; below 0 when it has ended.
	int CertificateDaysLeft(const std::string& Certificate);
	// How many whole days it was made to be good for, from its first to its last.
	int CertificateLifetimeDays(const std::string& Certificate);
	// Whether it is signed by itself, as Strata's own is: a browser asks before it trusts one.
	bool IsOwnCertificate(const std::string& Certificate);
	// Its SHA-256 fingerprint as browsers show it ("AB:CD:..."), to compare before trusting it.
	std::string CertificateFingerprint(const std::string& Certificate);

	// Reads a certificate and its key from two files; throws an FError that says what is wrong with them.
	FCertificate ReadCertificate(const std::string& CertificateFile, const std::string& KeyFile);

	// The most a certificate file given on the Settings screen may hold, and the most certificates it may chain.
	inline constexpr size_t MostCertificateBytes = size_t{256} * 1024, MostChainedCertificates = 10;
	// A certificate given as the contents of files: `First` the certificate (PEM, those it was signed by after it, the key too
	// if it is in the same file) and `Second` its key (PEM); or `First` one .pfx or .p12 file holding both, `Second` empty.
	// `Password` opens a .pfx or a key protected by one, and is kept nowhere. The key comes out as PEM without a password.
	// Throws an FError that says in plain words what is wrong.
	FCertificate OpenCertificateFiles(const std::string& First, const std::string& Second, const std::string& Password);
	// What keeps a certificate from being shown to people who come under `Name`, in plain words: none when nothing does.
	// The chain is checked against what this computer trusts, as a browser on it would
	std::vector<std::string> CertificateProblems(const FCertificate& Pair, const std::string& Name);
	// Who gave it out: the organisation of its issuer, or the issuer's name.
	std::string CertificateIssuer(const std::string& Certificate);
	// When it ends, in microseconds since 1970 (UTC).
	int64_t CertificateEndsAt(const std::string& Certificate);
	// For tests: authorities to trust besides those of this computer, as PEM. Empty: none.
	void TrustAlsoForTests(const std::string& Authorities);
	// Strata's own certificate from a folder: the one that is kept there, or a new one where there is none, it is
	// not for all of the names, or it ends soon. A new one is for the names of the one before it as well, so that a
	// computer that moves between networks does not need another at every move: people have to trust each anew.
	FCertificate OwnCertificate(const std::string& Folder, const std::vector<std::string>& Names);
	// Where it is kept when nobody names a folder: in the user's own data, which other users cannot read.
	std::string OwnCertificateFolder();

	// What this computer is called and the addresses it has, with "localhost" and its own address. Not its long (IPv6)
	// addresses: systems change those every day, and each change would mean a certificate people have to trust again.
	std::vector<std::string> NamesOfThisComputer();

	// The certificate a server that is running shows to whoever connects. It can be changed at any time: connections
	// that begin after that get the new one.
	class FServedCertificate
	{
	public:
		FServedCertificate() = default;
		FServedCertificate(const FServedCertificate&) = delete;
		FServedCertificate& operator=(const FServedCertificate&) = delete;
		FServedCertificate(FServedCertificate&&) = delete;
		FServedCertificate& operator=(FServedCertificate&&) = delete;
		~FServedCertificate() = default;

		// Throws an FError, and goes on with the one before, when the two cannot be used together.
		void Take(const FCertificate& Pair);
		std::string Certificate() const;
		// This one and those of the databases (TakeForDatabases).
		std::vector<std::string> Certificates() const;
		// Whether who asks for this name is shown one that somebody else signed: not Strata's own.
		bool IsSignedByOthers(const std::string& Name) const;
		// Whether a connection that asks for this name is shown a certificate made for it, its database's or this one.
		bool IsFor(const std::string& Name) const;
		// For a front door: the certificates given on the Settings screens of the databases behind it, by database. One is
		// shown only to a connection that asks for a name it is made for and that opens its own database (`DatabaseOf`), so
		// that the administrator of one database cannot take the names of another (F25). Says, for each it cannot use, why.
		std::vector<std::string> TakeForDatabases(const std::map<std::string, FCertificate>& ByDatabase, std::function<std::string(const std::string&)> DatabaseOf);
		// Has an SSL_CTX show it. This object has to live as long as the context.
		void ServeWith(void* SslContext) noexcept;

	private:
		struct FLoaded;
		struct FByDatabase;
		static std::shared_ptr<const FLoaded> Load(const FCertificate& Pair);
		std::shared_ptr<const FLoaded> Now() const;
		std::shared_ptr<const FLoaded> For(const std::string& Name) const;
		static int Show(void* Ssl, void* Self) noexcept;
		mutable std::mutex Mutex{};
		std::shared_ptr<const FLoaded> Held{};
		std::shared_ptr<const FByDatabase> Databases{};
	};
} // namespace Strata::Core

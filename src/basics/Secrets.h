// Secrets the server must be able to read again: the password of a mailbox, a token another service gave. They are in
// the database sealed with a key that is not: whoever gets hold of the database, or of a backup of it, has none of them.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// Writes a file only this user may read, whatever its folder allows (282). It is there whole or not at all. `bReplace` off: one that is there already stays.
	void WritePrivateFile(const std::filesystem::path& Final, const std::string& Text, bool bReplace = true);
	// Writes a file that is there anew, whole or not at all: whose it is, its group and who may do what with it stay as they were, so
	// that whoever may read it still can. Throws, and leaves it as it is, when this account may not give it those.
	void RewriteFile(const std::filesystem::path& File, const std::string& Text);
	// Makes `Folder`, its parents as they come, for this account alone, and what is made in it on Windows too (247). False
	// when it was there already: it is then left as it is, its rights being somebody's choice.
	bool MakePrivateFolder(const std::filesystem::path& Folder);
	// Why this account cannot write in `Folder`, for the log: it names the folder, whose it is and how to give it to this
	// account. Empty: it can.
	std::string WhyNotWritable(const std::filesystem::path& Folder);
	// From now on, every file and folder this process makes on Linux is its account's alone, wherever it is made: backups,
	// uploads and the files of a copied database among them (S17, S38). On Windows what is made takes the rights of its
	// folder, which MakePrivateFolder sets. Nor does the system write down the memory of this process when it crashes, with the
	// keys and passwords in it (476), nor give it to a program that collects crashes: Windows makes no report of it at all, whatever
	// this computer keeps of the crashes of others. What our own file of a crash says (CrashCatcher.h) is all there is, and when the
	// system ends the process at once (a broken heap, a fast fail) that file says no more than that it happened.
	void KeepNewFilesPrivate() noexcept;

	// Where the key is kept: in `Folder`/secrets.key, made when it is first needed. Every server of one database needs the same
	// file. Until this is called the key is one of this process alone, so nothing sealed outlives it.
	void SetSecretsFolder(const std::string& Folder);

	// Whether the key is at hand: only then does a secret that will not open say something of the secret. Without its file, or
	// before SetSecretsFolder, nothing kept opens, and nobody may take that for a reason to give it up.
	bool HasSecretsKey();

	// The text sealed (AES-256-GCM, through OpenSSL). `Purpose` is sealed in with it: a text sealed for one purpose does not
	// open for another, so that nobody who can write to the database moves a password to where it is sent elsewhere.
	std::string SealSecret(std::string_view Purpose, std::string_view Text);
	// Throws an FError when it was sealed with another key or for another purpose, or was changed since.
	std::string OpenSecret(std::string_view Purpose, std::string_view Sealed);
	// Whether a text is one that was sealed, and none that was kept as it is before that was done.
	bool IsSealed(std::string_view Text) noexcept;

	// The same with a key of 32 bytes that is not this server's, but one every server of a database has, for what is shown to
	// a browser and comes back. For what is kept in the database it is none: whoever has the database has that key too.
	std::string SealWith(const std::string& Key, std::string_view Purpose, std::string_view Text);
	std::string OpenWith(const std::string& Key, std::string_view Purpose, std::string_view Sealed);

	// A name for a text, 64 hex digits, the same on every server that has the key and another one for every purpose. Who has
	// not the key can neither read the text out of it nor find it by trying texts.
	std::string NameByKey(std::string_view Purpose, std::string_view Text);

} // namespace Strata::Core

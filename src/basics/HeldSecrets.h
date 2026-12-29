// The secrets this program holds in its memory while it runs: the key all kept ones are sealed with, the code of a first login.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	// Made first in main() with the program's run, and wiped with it. What it holds lies in memory of its own and never in the
	// program's data, which the smaller dumps of a program contain. The program itself writes none when it breaks
	// (KeepNewFilesPrivate); this is for one that somebody asks for. The kind Windows Error Reporting calls "mini" takes 32 KB of the
	// ordinary memory along as well, and with it now and then a secret (952).
	class FHeldSecrets
	{
	public:
		FHeldSecrets() noexcept;
		~FHeldSecrets();
		FHeldSecrets(const FHeldSecrets&) = delete;
		FHeldSecrets& operator=(const FHeldSecrets&) = delete;
		FHeldSecrets(FHeldSecrets&&) = delete;
		FHeldSecrets& operator=(FHeldSecrets&&) = delete;

		// The secret of this name, which `Make` gives when there is none yet. One that cannot be made is asked for again.
		std::string Get(std::string_view Name, const std::function<std::string()>& Make);
		bool Has(std::string_view Name);
		// Wipes it.
		void Forget(std::string_view Name);

	private:
		class FHeld
		{
		public:
			FHeld(std::string_view InName, std::string& Secret); // takes the secret over, and wipes what it is given
			~FHeld();
			FHeld(const FHeld&) = delete;
			FHeld& operator=(const FHeld&) = delete;
			FHeld(FHeld&&) = delete;
			FHeld& operator=(FHeld&&) = delete;
			[[nodiscard]] std::string Text() const
			{
				return {Bytes.begin(), Bytes.end()};
			}

			[[nodiscard]] bool IsNamed(std::string_view Given) const noexcept
			{
				return Name == Given;
			}

		private:
			const std::string Name;
			std::vector<char> Bytes;
		};
		// Null when there is none of this name. The lock is held.
		[[nodiscard]] const FHeld* Find(std::string_view Name) const noexcept;

		std::mutex Mutex{};
		std::vector<std::unique_ptr<const FHeld>> Held{}; // two or three
	};
	// Those of the program's run. Throws outside of one.
	FHeldSecrets& HeldSecrets();

} // namespace Strata::Core

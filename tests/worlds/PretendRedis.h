// Redis as Strata uses it, on this computer: AUTH, SELECT, PING, PUBLISH and SUBSCRIBE, its connections served at once, and what
// a test wants instead of a command's answer.
#pragma once

#include "worlds/PretendMail.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Pretend
{

	class FRedis
	{
	public:
		// `Password`: none lets anybody in; `User`: none, the default one.
		explicit FRedis(std::string InPassword = "", std::string InUser = "", bool bTls = false) noexcept(false);
		~FRedis();
		FRedis(const FRedis&) = delete;
		FRedis(FRedis&&) = delete;
		FRedis& operator=(const FRedis&) = delete;
		FRedis& operator=(FRedis&&) = delete;

		[[nodiscard]] int Port() const noexcept;
		[[nodiscard]] std::string Certificate() const;
		// Every command, as it came, in order; AUTH's password is in it.
		[[nodiscard]] std::vector<std::vector<std::string>> Heard() const;
		// Publishes, as another server would.
		void Say(const std::string& Channel, const std::string& Message);
		// Sends `Raw` as it is to whoever listens on `Channel`: what Redis might push that is no message.
		void SayRaw(const std::string& Channel, const std::string& Raw);
		// Ends every connection now, as a Redis that is started again.
		void DropEveryone() noexcept;
		// What it answers to a command instead, raw; none: as Redis does.
		void AnswerInstead(std::function<std::optional<std::string>(const std::vector<std::string>&)> Answer);

	private:
		struct FState;
		std::shared_ptr<FState> State;
		std::unique_ptr<FListener> Listener{};
	};

} // namespace Pretend

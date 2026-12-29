// Strata/SdkText.h
//
// Texts people read, errors, and names: the first part of the app author's layer (Strata/Sdk.h).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <unordered_set>

#include "SdkNumbers.h"
#include "Strata/Abi.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <list>
#include <new>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Strata
{

	// What each library of an app, and the host, has one of: STRATA_KEEPS makes them, as STRATA_APP does by itself.
	extern const st_host_api* GApi;

	// ---- texts people read, the way Unreal does them ---------------------------
	//
	//   #define LOCTEXT_NAMESPACE "Sale"
	//   ...
	//   throw FError(LOCTEXT("OverLimit", "The order is over the customer's credit limit"));
	//   FLocText::Format(LOCTEXT("LineCount", "Order {0} has {1} lines"), Name, Count)
	//
	// The text written in the code is the source, and what shows when there is
	// nothing better. A language is one table: the file i18n/fr.po in the app's
	// folder gives its text for each namespace and key. When the source has changed
	// since it was translated, the source shows until the table catches up.
	// The language is the context value "lang" of the work being done.
	class FLocText
	{
		const char* Namespace = "";
		const char* Key = "";
		const char* Source = "";

		template <class T>
		static std::string Piece(const T& Value)
		{
			if constexpr (std::is_same_v<T, FLocText>)
			{
				return Value.ToString();
			}
			else if constexpr (std::is_array_v<T>)
			{
				return std::string(std::data(Value)); // a text in quotes, up to its end
			}
			else if constexpr (std::is_convertible_v<const T&, std::string_view>)
			{
				return std::string(std::string_view(Value));
			}
			else if constexpr (std::is_floating_point_v<T>)
			{
				std::array<char, 40> Buffer{}; // more than fifteen digits, a sign, a point and an exponent take
				const std::to_chars_result Written = std::to_chars(Buffer.data(), std::next(Buffer.data(), std::ssize(Buffer)), static_cast<double>(Value), std::chars_format::general, 15);
				return {Buffer.data(), Written.ptr};
			}
			else
			{
				return std::to_string(Value);
			}
		}

	public:
		constexpr FLocText() = default;
		constexpr FLocText(const char* InNamespace, const char* InKey, const char* InSource)
			: Namespace(InNamespace), Key(InKey), Source(InSource)
		{
		}
		// The text in the language of the work being done.
		[[nodiscard]] std::string ToString() const
		{
			const st_str Text = GApi->translate(nullptr, Namespace, std::string_view(Namespace).size(), Key, std::string_view(Key).size(), Source, std::string_view(Source).size());
			return {Text.ptr, Text.len};
		}
		[[nodiscard]] constexpr const char* GetNamespace() const
		{
			return Namespace;
		}
		[[nodiscard]] constexpr const char* GetKey() const
		{
			return Key;
		}
		[[nodiscard]] constexpr const char* GetSource() const
		{
			return Source;
		}
		// Puts values where the text has {0}, {1}, ...: texts, numbers or other FTexts.
		template <class... ArgumentTypes>
		static std::string Format(const FLocText& Pattern, const ArgumentTypes&... Args)
		{
			const std::array<std::string, sizeof...(Args)> PieceTexts{{Piece(Args)...}};
			const std::string Text = Pattern.ToString();
			std::string Out;
			for (size_t At = 0; At < Text.size(); ++At)
			{
				const size_t ClosingBrace = Text.at(At) == '{' ? Text.find('}', At) : std::string::npos;
				if (ClosingBrace != std::string::npos && ClosingBrace > At + 1 && ClosingBrace - At <= 3)
				{
					size_t Index = 0;
					const FNumberRead Read = ReadNumber(std::string_view(Text).substr(At + 1, ClosingBrace - At - 1), Index);
					if (Read.bWholeText && Index < sizeof...(Args))
					{
						Out += PieceTexts.at(Index);
						At = ClosingBrace;
						continue;
					}
				}
				Out += Text.at(At);
			}
			return Out;
		}
	};

	// what() of each error below stands in STRATA_KEEPS and says the words it was made with: a compiler writes what belongs to a class
	// with virtual functions where the first of them is written, and into every file when that is in a header.
	struct FError : std::runtime_error
	{
		using std::runtime_error::runtime_error;
		// An error people read: thrown in the language of the work being done.
		explicit FError(const FLocText& Text)
			: std::runtime_error(Text.ToString())
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Odoo's UserError: what was asked for cannot be done, said to the person who asked. Every other
	// refusal is one too, so code that catches this catches them all.
	using FUserError = FError;
	// Odoo's ValidationError: the values break a rule of the model (a required field left empty, a
	// constraint, what a check method finds wrong).
	struct FValidationError : FError
	{
		FValidationError() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Odoo's MissingError: the record is no longer there.
	struct FMissingError : FError
	{
		FMissingError() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Odoo's AccessError: the user may not do this (CheckAccess, the rights of their roles). It keeps
	// its kind across the host and back, through any number of methods.
	struct FAccessError : FError
	{
		FAccessError() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// An exception that was not a refusal (std::out_of_range, a JSON library's own error, anything
	// not an FError: a bug) on its way through the host's plain-C interface, which carries errors as
	// text. It is an FError, so code that handles errors goes on as before; a test or a fuzz target
	// catches it first to tell a bug from a refusal.
	struct FFault : FError
	{
		FFault() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	class FRecordset;
	class FVals;
	class FDomain;
	class FEnv;
	template <class MethodSignature>
	struct TMethod;
	template <class MethodSignature>
	struct TCall;

	namespace Detail
	{

		// What a method, a field or a model is called in code, and the numbers the host gave it. A key stands ready in the
		// program, with nothing to run when that starts, and keeps its numbers once it has them. The host finds the keys of a library
		// by their mark as it mounts it, and gives them theirs (src/mounting/LibraryKeys.h); one made later asks at its first use.
		struct FKey
		{
			static constexpr uint64_t OnlyAName = UINT64_MAX; // no method: a name alone
			// The mark a key begins with: sixteen bytes made by chance, that nothing else has.
			static constexpr uint64_t MarkFirst = 0x9d1f3a7c5be24861U, MarkSecond = 0xe46b0d92c8175fa3U;

			struct FNumbers
			{
				st_name Name;
				uint32_t Method; // 0 for a name alone
			};

			uint64_t First = MarkFirst, Second = MarkSecond;
			const char* Text;
			uint64_t Signature;                    // of a method, by Detail::Signature
			mutable std::atomic<uint64_t> Kept{0}; // the name above, the method below: one word, so that both are seen or none

			constexpr explicit FKey(const char* InText, uint64_t InSignature = OnlyAName) noexcept
				: Text(InText), Signature(InSignature)
			{
			}
			constexpr FKey(const FKey& Other) noexcept // a copy asks for itself
				: FKey(Other.Text, Other.Signature)
			{
				if (!std::is_constant_evaluated())
				{
					Other.StandInMemory();
				}
			}
			constexpr FKey(FKey&& Other) noexcept // there is nothing to take from a key: a copy again
				: FKey(Other.Text, Other.Signature)
			{
				if (!std::is_constant_evaluated())
				{
					Other.StandInMemory();
				}
			}
			FKey& operator=(const FKey& Other) noexcept
			{
				Other.StandInMemory();
				if (this != &Other)
				{
					Text = Other.Text;
					Signature = Other.Signature;
					Kept = 0;
				}
				return *this;
			}
			FKey& operator=(FKey&& Other) noexcept
			{
				return *this = std::as_const(Other);
			}
			~FKey() = default;

			// The only way to the numbers. Throws for a method that is known with other arguments or another result.
			FNumbers Numbers() const
			{
				const uint64_t Known = Kept.load(std::memory_order_acquire);
				const uint64_t Both = (Known != 0U) ? Known : Ask();
				return {.Name = NumberCutTo<st_name>(Both >> 32U), .Method = NumberCutTo<uint32_t>(Both)};
			}
			// Asks for the numbers now, so that a wrong signature is refused here.
			void Bind() const
			{
				static_cast<void>(Numbers());
			}
			st_name NameNumber() const
			{
				return Numbers().Name;
			}
			// Asks the host, and keeps what it says. Two threads that ask at once get the same numbers.
			uint64_t Ask() const;
			// Keeps a compiler that sees the whole library from taking a key apart into what is used of it: the host looks for it whole.
			void StandInMemory() const noexcept
			{
				const FKey* const volatile Here = this;
				static_cast<void>(Here);
			}
		};
		// The host reads and writes the keys of a library that may be older than itself: from interface 18 on, the oldest taken, they are
		// as they are.
		static_assert(std::is_standard_layout_v<FKey> && sizeof(FKey) == 40 && alignof(FKey) == 8 && offsetof(FKey, First) == 0 && offsetof(FKey, Second) == 8 && offsetof(FKey, Text) == 16 && offsetof(FKey, Signature) == 24 && offsetof(FKey, Kept) == 32);

		// The host's number for a name, the same for as long as it runs. No text has none: 0. The host gives 0 for a name it
		// could not keep too, and what goes by that would be lost without a word.
		inline st_name MakePermanentName(std::string_view Text)
		{
			const st_name Kept = GApi->make_permanent_name(Text.data(), Text.size());
			if (Kept == 0 && !Text.empty())
			{
				throw FFault("there is no memory left for the name '" + std::string(Text) + "'");
			}
			return Kept;
		}
		inline uint64_t FKey::Ask() const
		{
			if (GApi == nullptr)
			{
				throw FFault(std::string("'") + Text + "' was used before its app was mounted");
			}
			StandInMemory();
			const st_name Name = MakePermanentName(Text);
			const uint32_t Method = Signature == OnlyAName ? 0 : GApi->method_id(Name, Signature);
			if ((Method == 0U) && Signature != OnlyAName)
			{
				throw FError(std::string("method '") + Text + "' is already declared with a different signature");
			}
			const uint64_t Above = Name;
			const uint64_t Both = (Above << 32U) | Method;
			Kept.store(Both, std::memory_order_release);
			return Both;
		}
		inline std::string NameStr(st_name Name)
		{
			const st_str Text = GApi->name_str(Name);
			return {Text.ptr, Text.len};
		}
		// What an exception says. Its words come from a function an app may have written, which may go wrong itself.
		inline std::string_view WordsOf(const std::exception& Problem) noexcept
		{
			try
			{
				return Problem.what();
			}
			catch (...)
			{
				return "unknown error";
			}
		}
		inline void SetError(st_env* Env, std::string_view Message, uint32_t Kind = ST_ERROR_REFUSAL) noexcept
		{
			GApi->set_error(Env, Kind, Message.data(), Message.size());
		}
		// Whether the work in this environment has an error waiting. It is kept on the plain
		// environment, which a sudo twin points to, so either one can be asked.
		inline bool Failed(const st_env* Env) noexcept
		{
			return Env->main->error != 0;
		}
		// A bug rather than a refusal: anything but an FError, or an FFault passed on (null: not even an std::exception).
		inline bool IsFault(const std::exception* Problem) noexcept
		{
			return (Problem == nullptr) || (dynamic_cast<const FError*>(Problem) == nullptr) || (dynamic_cast<const FFault*>(Problem) != nullptr);
		}
		// The st_error_kind of a caught exception (null: not even an std::exception).
		inline uint32_t KindOf(const std::exception* Problem) noexcept
		{
			if (IsFault(Problem))
			{
				return ST_ERROR_FAULT;
			}
			if (dynamic_cast<const FAccessError*>(Problem) != nullptr)
			{
				return ST_ERROR_ACCESS;
			}
			if (dynamic_cast<const FValidationError*>(Problem) != nullptr)
			{
				return ST_ERROR_INVALID;
			}
			return (dynamic_cast<const FMissingError*>(Problem) != nullptr) ? ST_ERROR_MISSING : ST_ERROR_REFUSAL;
		}
		// Throws an error of this kind: what a pending error is thrown again as.
		[[noreturn]] inline void Throw(uint32_t Kind, const std::string& Message)
		{
			if (Kind == ST_ERROR_FAULT)
			{
				throw FFault(Message);
			}
			if (Kind == ST_ERROR_ACCESS)
			{
				throw FAccessError(Message);
			}
			if (Kind == ST_ERROR_INVALID)
			{
				throw FValidationError(Message);
			}
			if (Kind == ST_ERROR_MISSING)
			{
				throw FMissingError(Message);
			}
			throw FError(Message);
		}
		// Turns a caught exception into the environment's pending error, with its kind.
		inline void Fail(st_env* Env, const std::exception* Problem) noexcept
		{
			SetError(Env, (Problem != nullptr) ? WordsOf(*Problem) : "unknown error", KindOf(Problem));
		}
		// Throws the pending error again, as the kind it was left as, and clears it.
		[[noreturn]] inline void Raise(st_env* Env)
		{
			const st_str Message = GApi->get_error(Env);
			const std::string MessageText(Message.ptr, Message.len);
			const uint32_t Kind = Env->main->error;
			GApi->clear_error(Env);
			Throw(Kind, MessageText);
		}
		// Memory the host keeps for as long as the environment is open. Where it gives none, it is thrown here in the app: the
		// host's reason when it refused so much, and std::bad_alloc when there is none left.
		inline void* TakeMemory(st_env* Env, size_t Bytes)
		{
			void* const Taken = GApi->alloc(Env, Bytes);
			if (Taken == nullptr)
			{
				if (Env->main->error != 0U)
				{
					Raise(Env);
				}
				throw std::bad_alloc();
			}
			return Taken;
		}

	} // namespace Detail

	// A name bound once, for model and event names used on hot paths.
	struct FName : Detail::FKey
	{
		constexpr explicit FName(const char* InText) noexcept
			: FKey(InText)
		{
		}
	};

} // namespace Strata

// Texts people read; see FLocText. LOCTEXT takes its namespace from LOCTEXT_NAMESPACE.
#define NSLOCTEXT(Namespace, Key, Source) ::Strata::FLocText(Namespace, Key, Source)
#define LOCTEXT(Key, Source) ::Strata::FLocText(LOCTEXT_NAMESPACE, Key, Source)

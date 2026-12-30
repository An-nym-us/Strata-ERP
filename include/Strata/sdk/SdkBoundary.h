// Strata/SdkBoundary.h
//
// How each C++ type crosses the binary boundary, and typed method keys (part of Strata/Sdk.h).
#pragma once

#include "SdkEnv.h"

#include <memory>
#include <type_traits>

namespace Strata
{

	// ---- how each C++ type crosses the boundary --------------------------------
	// Using a type with no TAbi<> specialisation in a method signature is a compile
	// error, which is what keeps unsafe types (std::string, std::vector, ...) out.

	template <class T>
	struct TAbi;

	template <>
	struct TAbi<void>
	{
		using Raw = void;
		static constexpr uint64_t Code = ST_SIG_NOTHING;
	};
	template <>
	struct TAbi<bool>
	{
		using Raw = uint8_t;
		static constexpr uint64_t Code = ST_SIG_BOOL;
		static Raw ToRaw(const bool& bValue) noexcept
		{
			return bValue ? Raw{1} : Raw{0};
		}
		static bool FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return RawValue != 0;
		}
		static st_value ToValue(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return FValue(RawValue != 0).Raw;
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value) noexcept
		{
			return ToRaw(FValue(Value).AsBool());
		}
	};
	template <>
	struct TAbi<int64_t>
	{
		using Raw = int64_t;
		static constexpr uint64_t Code = ST_SIG_INT;
		static Raw ToRaw(const int64_t& Value) noexcept
		{
			return Value;
		}
		static int64_t FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return RawValue;
		}
		static st_value ToValue(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return FValue(RawValue).Raw;
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value) noexcept
		{
			return FValue(Value).AsInt();
		}
	};
	template <>
	struct TAbi<double>
	{
		using Raw = double;
		static constexpr uint64_t Code = ST_SIG_FLOAT;
		static Raw ToRaw(const double& Value) noexcept
		{
			return Value;
		}
		static double FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return RawValue;
		}
		static st_value ToValue(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return FValue(RawValue).Raw;
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value) noexcept
		{
			return FValue(Value).AsFloat();
		}
	};
	template <>
	struct TAbi<std::string_view>
	{
		using Raw = st_str;
		static constexpr uint64_t Code = ST_SIG_TEXT;
		static Raw ToRaw(const std::string_view& Text) noexcept
		{
			return st_str{.ptr = Text.data(), .len = Text.size()};
		}
		static std::string_view FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return {RawValue.ptr, RawValue.len};
		}
		static st_value ToValue(st_env* /*unused*/, Raw RawValue)
		{
			return FValue(std::string_view(RawValue.ptr, RawValue.len)).Raw;
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value)
		{
			return ToRaw(FValue(Value).AsStr());
		}
	};
	template <>
	struct TAbi<FValue>
	{
		using Raw = st_value;
		static constexpr uint64_t Code = ST_SIG_VALUE;
		static Raw ToRaw(const FValue& Value) noexcept
		{
			return Value.Raw;
		}
		static FValue FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return {RawValue};
		}
		static st_value ToValue(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return RawValue;
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value) noexcept
		{
			return Value;
		}
	};
	template <>
	struct TAbi<FVals>
	{
		using Raw = st_vals*;
		static constexpr uint64_t Code = ST_SIG_VALS;
		static Raw ToRaw(const FVals& Vals) noexcept
		{
			return Vals.Raw();
		}
		static FVals FromRaw(st_env* /*unused*/, Raw RawValue) noexcept
		{
			return FVals(RawValue);
		}
		static st_value ToValue(st_env* /*unused*/, const st_vals* RawValue) noexcept
		{
			return Detail::PointerValue(RawValue);
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value)
		{
			return Value.type == ST_PTR ? static_cast<st_vals*>(const_cast<void*>(Detail::PointedAtBy<void>(Value))) : nullptr;
		}
	};
	template <>
	struct TAbi<FRecordset>
	{
		using Raw = st_rs;
		static constexpr uint64_t Code = ST_SIG_RECORDS;
		static Raw ToRaw(const FRecordset& Record) noexcept
		{
			return Record.Raw();
		}
		static FRecordset FromRaw(st_env* Env, Raw RawValue) noexcept
		{
			return {Env, RawValue};
		}
		static st_value ToValue(st_env* Env, Raw RawValue)
		{
			return FValue::Ids(FRecordset(Env, RawValue)).Raw;
		}
		static Raw FromValue(st_env* Env, const st_value& /*unused*/) noexcept
		{
			Detail::SetError(Env, "recordset arguments are not supported in name-based calls");
			return st_rs{};
		}
	};
	template <>
	struct TAbi<FDomain>
	{
		using Raw = st_domain;
		static constexpr uint64_t Code = ST_SIG_DOMAIN;
		static Raw ToRaw(const FDomain& Domain)
		{
			return Domain.Raw();
		}
		static FDomain FromRaw(st_env* /*unused*/, Raw RawValue)
		{
			return FDomain::FromRaw(RawValue);
		}
		static st_value ToValue(st_env* /*unused*/, Raw /*unused*/) noexcept
		{
			return st_value{};
		}
		static Raw FromValue(st_env* /*unused*/, const st_value& Value)
		{
			const st_domain* const Given = Value.type == ST_PTR ? Detail::PointedAtBy<st_domain>(Value) : nullptr;
			return (Given != nullptr) ? *Given : st_domain{};
		}
	};

	namespace Detail
	{
		// The signature the host is told: 4 bits per type, the return type first (see st_sig).
		template <class ResultType, class... ArgumentTypes>
		constexpr uint64_t Signature() noexcept
		{
			static_assert(sizeof...(ArgumentTypes) <= 15, "a method takes at most 15 arguments");
			uint64_t MethodSignature = 0;
			uint32_t Shift = 0;
			for (const uint64_t TypeCode : {TAbi<ResultType>::Code, TAbi<ArgumentTypes>::Code...})
			{
				MethodSignature |= TypeCode << Shift;
				Shift += 4;
			}
			return MethodSignature;
		}
		template <class ResultType, class... ArgumentTypes>
		using TRawFn = TAbi<ResultType>::Raw(STRATA_CALL*)(st_call*, typename TAbi<ArgumentTypes>::Raw...);
	} // namespace Detail

	template <class T>
	T FEnv::Setting(const TField<T>& SettingKey) const
	{
		return TAbi<T>::FromRaw(Ptr, TAbi<T>::FromValue(Ptr, Setting(SettingKey.Text).Raw));
	}

	// ---- typed method keys -----------------------------------------------------
	// inline constexpr TMethod<bool(FVals)> Write{"write"};   then   Write(Records, Vals)
	// Best declared outside of functions: then the host looks as the app is mounted whether the method has these arguments and this result.

	template <class ResultType, class... ArgumentTypes>
	struct TMethod<ResultType(ArgumentTypes...)> : Detail::FKey
	{
		constexpr explicit TMethod(const char* InText) noexcept
			: FKey(InText, Detail::Signature<ResultType, ArgumentTypes...>())
		{
		}

		ResultType operator()(const FRecordset& RawRecords, std::type_identity_t<ArgumentTypes>... Args) const
		{
			const st_rs Self = RawRecords.Raw();
			st_env* const Env = RawRecords.RawEnv();
			if (Self.cache == nullptr)
			{
				throw FError(std::string("method '") + Text + "' called on a null recordset");
			}
			const st_model* Model = Self.cache->model;
			const TListView<const st_chain> Chains = Detail::ListOf(Model->chains, Model->nchains);
			const uint32_t Number = Numbers().Method;
			const st_chain* const MethodChain = Number < Chains.size() ? &Chains.at(Number) : nullptr;
			if ((MethodChain == nullptr) || MethodChain->len == 0)
			{
				throw FError("model '" + Detail::NameStr(Model->name) + "' has no method '" + Text + "'");
			}
			st_call Call{.env = Env, .self = Self, .chain = MethodChain, .pos = 0, .method = Number};
			auto& Function = RequirePointed(Detail::FunctionAt<Detail::TRawFn<ResultType, ArgumentTypes...>>(Detail::ListOf(MethodChain->fns, MethodChain->len).at(0)));
			if constexpr (std::is_void_v<ResultType>)
			{
				Function(&Call, TAbi<ArgumentTypes>::ToRaw(Args)...);
				if (Detail::Failed(Env))
				{
					Detail::Raise(Env);
				}
			}
			else
			{
				const auto Result = Function(&Call, TAbi<ArgumentTypes>::ToRaw(Args)...);
				if (Detail::Failed(Env))
				{
					Detail::Raise(Env);
				}
				return TAbi<ResultType>::FromRaw(Env, Result);
			}
		}
	};

	// What an implementation receives: the records it runs on, plus Super().
	template <class ResultType, class... ArgumentTypes>
	struct TCall<ResultType(ArgumentTypes...)> : FRecordset
	{
		st_call* Frame;
		explicit TCall(st_call* Call) noexcept
			: FRecordset(Call->env, Call->self), Frame(Call)
		{
		}

		// Runs the next implementation in the chain: the app installed before this one.
		ResultType Super(std::type_identity_t<ArgumentTypes>... Args) const
		{
			const size_t Next = NumberAs<size_t>(Frame->pos) + 1;
			if (Next >= Frame->chain->len)
			{
				if constexpr (std::is_void_v<ResultType>)
				{
					return;
				}
				else
				{
					return ResultType{};
				}
			}
			// The frame is reused: step to the next implementation, call it, step
			// back. Implementations never throw across the boundary, so the step
			// back always runs.
			auto& Function = RequirePointed(Detail::FunctionAt<Detail::TRawFn<ResultType, ArgumentTypes...>>(Detail::ListOf(Frame->chain->fns, Frame->chain->len).at(Next)));
			if constexpr (std::is_void_v<ResultType>)
			{
				Frame->pos++;
				Function(Frame, TAbi<ArgumentTypes>::ToRaw(Args)...);
				Frame->pos--;
				if (Detail::Failed(Frame->env))
				{
					Detail::Raise(Frame->env);
				}
			}
			else
			{
				Frame->pos++;
				const auto Result = Function(Frame, TAbi<ArgumentTypes>::ToRaw(Args)...);
				Frame->pos--;
				if (Detail::Failed(Frame->env))
				{
					Detail::Raise(Frame->env);
				}
				return TAbi<ResultType>::FromRaw(Frame->env, Result);
			}
		}
	};

	namespace Detail
	{

		// Wraps a stateless callable as a plain C function. Exceptions stop here.
		template <class F, class ResultType, class... ArgumentTypes>
		struct TTramp
		{
			static TAbi<ResultType>::Raw STRATA_CALL FunctionPointer(st_call* Call, typename TAbi<ArgumentTypes>::Raw... Args) noexcept
			{
				try
				{
					using FCalled = TCall<ResultType(ArgumentTypes...)>;
					// Unchanged for a method that asks for it so.
					std::conditional_t<std::is_invocable_v<F, const FCalled&, ArgumentTypes...>, const FCalled, FCalled> Self(Call);
					if constexpr (std::is_void_v<ResultType>)
					{
						F{}(Self, TAbi<ArgumentTypes>::FromRaw(Call->env, Args)...);
						return;
					}
					else
					{
						return TAbi<ResultType>::ToRaw(F{}(Self, TAbi<ArgumentTypes>::FromRaw(Call->env, Args)...));
					}
				}
				catch (const std::exception& Exception)
				{
					Fail(Call->env, &Exception);
				}
				catch (...)
				{
					Fail(Call->env, nullptr);
				}
				if constexpr (!std::is_void_v<ResultType>)
				{
					return typename TAbi<ResultType>::Raw{};
				}
			}
		};

		// Unpacks dynamic arguments and calls any implementation with this signature.
		template <class ResultType, class... ArgumentTypes>
		struct TThunk
		{
			template <size_t... Positions>
			static int Run(void* Function, st_call* Call, const st_value* Args, st_value* Returned, std::index_sequence<Positions...> /*unused*/)
			{
				[[maybe_unused]] const TListView<const st_value> Given = ListOf(Args, sizeof...(ArgumentTypes));
				auto& Called = RequirePointed(FunctionAt<TRawFn<ResultType, ArgumentTypes...>>(Function));
				if constexpr (std::is_void_v<ResultType>)
				{
					Called(Call, TAbi<ArgumentTypes>::FromValue(Call->env, Given.at(Positions))...);
					*Returned = st_value{};
				}
				else
				{
					*Returned = TAbi<ResultType>::ToValue(Call->env, Called(Call, TAbi<ArgumentTypes>::FromValue(Call->env, Given.at(Positions))...));
				}
				return Failed(Call->env) ? 0 : 1;
			}
			// Exceptions stop here too: the answer is made after the implementation returns, and memory for it may run out (416).
			static int STRATA_CALL FunctionPointer(void* Function, st_call* Call, const st_value* Args, uint32_t Count, st_value* Returned) noexcept
			{
				if (Count != sizeof...(ArgumentTypes))
				{
					SetError(Call->env, "wrong number of arguments");
					return 0;
				}
				try
				{
					return Run(Function, Call, Args, Returned, std::index_sequence_for<ArgumentTypes...>{});
				}
				catch (const std::exception& Exception)
				{
					Fail(Call->env, &Exception);
				}
				catch (...)
				{
					Fail(Call->env, nullptr); // untested: only what is no exception of the standard library comes here
				}
				return 0;
			}
		};

		template <class ServiceType>
		struct TServiceTramp
		{
			static void* STRATA_CALL Make() noexcept
			{
				try
				{
					return std::make_unique<ServiceType>().release();
				}
				catch (...)
				{
					return nullptr;
				}
			}
			static void STRATA_CALL Free(void* Ptr) noexcept
			{
				const std::unique_ptr<ServiceType> Freed(static_cast<ServiceType*>(Ptr));
			}
		};

		// What the host calls an app's code through: a lambda without captures, made again from its type alone (F{}).
		// A named function would give a pointer type, whose F{} is a null pointer, called at the first use.
		template <class F>
		inline constexpr bool IsLambdaWithoutCaptures = std::is_class_v<F> && std::is_empty_v<F> && std::is_default_constructible_v<F>;

		template <class F>
		struct THookTramp
		{
			// untested: checked when compiled; a test that broke it would not build
			static_assert(IsLambdaWithoutCaptures<F>, "a hook is given as a lambda without captures: [](FEnv Env) { ... }. To use a named function, call it from one: [](FEnv Env) { SetUp(Env); }");
			static void STRATA_CALL FunctionPointer(st_env* Env) noexcept
			{
				try
				{
					F{}(FEnv(Env));
				}
				catch (const std::exception& CaughtError)
				{
					Fail(Env, &CaughtError);
				}
				catch (...)
				{
					Fail(Env, nullptr);
				}
			}
		};

		template <class F>
		struct TEventTramp
		{
			// untested: checked when compiled; a test that broke it would not build
			static_assert(IsLambdaWithoutCaptures<F>, "a subscriber is given as a lambda without captures: [](FEnv Env, const FValue* Args, uint32_t Count) { ... }. To use a named function, call it from one");
			static void STRATA_CALL FunctionPointer(st_env* Env, void* /*unused*/, const st_value* Args, uint32_t Count) noexcept
			{
				try
				{
					F{}(FEnv(Env), TwinOf<FValue>(Args), Count);
				}
				catch (const std::exception& CaughtError)
				{
					Fail(Env, &CaughtError);
				}
				catch (...)
				{
					Fail(Env, nullptr);
				}
			}
		};

	} // namespace Detail

} // namespace Strata

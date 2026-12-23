// Strata/SdkBoundary.h
//
// How each C++ type crosses the binary boundary, and typed method keys (part of Strata/Sdk.h).
#pragma once

#include "SdkEnv.h"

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
		static Raw ToRaw(const bool& bValue)
		{
			return static_cast<Raw>(bValue);
		}
		static bool FromRaw(st_env*, Raw RawValue)
		{
			return RawValue != 0;
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			return FValue(RawValue != 0).Raw;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return static_cast<Raw>(FValue(Value).AsBool());
		}
	};
	template <>
	struct TAbi<int64_t>
	{
		using Raw = int64_t;
		static constexpr uint64_t Code = ST_SIG_INT;
		static Raw ToRaw(const int64_t& Value)
		{
			return Value;
		}
		static int64_t FromRaw(st_env*, Raw RawValue)
		{
			return RawValue;
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			return FValue(RawValue).Raw;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return FValue(Value).AsInt();
		}
	};
	template <>
	struct TAbi<double>
	{
		using Raw = double;
		static constexpr uint64_t Code = ST_SIG_FLOAT;
		static Raw ToRaw(const double& Value)
		{
			return Value;
		}
		static double FromRaw(st_env*, Raw RawValue)
		{
			return RawValue;
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			return FValue(RawValue).Raw;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return FValue(Value).AsFloat();
		}
	};
	template <>
	struct TAbi<std::string_view>
	{
		using Raw = st_str;
		static constexpr uint64_t Code = ST_SIG_TEXT;
		static Raw ToRaw(const std::string_view& Text)
		{
			return st_str{Text.data(), Text.size()};
		}
		static std::string_view FromRaw(st_env*, Raw RawValue)
		{
			return std::string_view(RawValue.ptr, static_cast<size_t>(RawValue.len));
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			return FValue(std::string_view(RawValue.ptr, static_cast<size_t>(RawValue.len))).Raw;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			std::string_view Text = FValue(Value).AsStr();
			return st_str{Text.data(), Text.size()};
		}
	};
	template <>
	struct TAbi<FValue>
	{
		using Raw = st_value;
		static constexpr uint64_t Code = ST_SIG_VALUE;
		static Raw ToRaw(const FValue& Value)
		{
			return Value.Raw;
		}
		static FValue FromRaw(st_env*, Raw RawValue)
		{
			return FValue(RawValue);
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			return RawValue;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return Value;
		}
	};
	template <>
	struct TAbi<FVals>
	{
		using Raw = st_vals*;
		static constexpr uint64_t Code = ST_SIG_VALS;
		static Raw ToRaw(const FVals& Vals)
		{
			return Vals.Raw();
		}
		static FVals FromRaw(st_env*, Raw RawValue)
		{
			return FVals(RawValue);
		}
		static st_value ToValue(st_env*, Raw RawValue)
		{
			st_value Value{};
			Value.type = ST_PTR;
			Value.u.p = RawValue;
			return Value;
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return Value.type == ST_PTR ? static_cast<st_vals*>(const_cast<void*>(Value.u.p)) : nullptr;
		}
	};
	template <>
	struct TAbi<FRecordset>
	{
		using Raw = st_rs;
		static constexpr uint64_t Code = ST_SIG_RECORDS;
		static Raw ToRaw(const FRecordset& Record)
		{
			return Record.Raw();
		}
		static FRecordset FromRaw(st_env* Env, Raw RawValue)
		{
			return FRecordset(Env, RawValue);
		}
		static st_value ToValue(st_env* Env, Raw RawValue)
		{
			st_id* Ids = static_cast<st_id*>(Detail::TakeMemory(Env, sizeof(st_id) * (RawValue.n ? RawValue.n : 1)));
			for (uint32_t Index = 0; Index < RawValue.n; ++Index)
			{
				Ids[Index] = RawValue.cache->ids[RawValue.rows[Index]];
			}
			st_value Value{};
			Value.type = ST_IDS;
			Value.len = RawValue.n;
			Value.u.ids = Ids;
			return Value;
		}
		static Raw FromValue(st_env* Env, const st_value&)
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
		static FDomain FromRaw(st_env*, Raw RawValue)
		{
			return FDomain::FromRaw(RawValue);
		}
		static st_value ToValue(st_env*, Raw)
		{
			return st_value{};
		}
		static Raw FromValue(st_env*, const st_value& Value)
		{
			return Value.type == ST_PTR && Value.u.p ? *static_cast<const st_domain*>(Value.u.p) : st_domain{};
		}
	};

	namespace Detail
	{
		// The signature the host is told: 4 bits per type, the return type first (see st_sig).
		template <class ResultType, class... ArgumentTypes>
		constexpr uint64_t Signature()
		{
			static_assert(sizeof...(ArgumentTypes) <= 15, "a method takes at most 15 arguments");
			const uint64_t Codes[] = {TAbi<ResultType>::Code, TAbi<ArgumentTypes>::Code...};
			uint64_t MethodSignature = 0;
			int Shift = 0;
			for (uint64_t Code : Codes)
			{
				MethodSignature |= Code << Shift;
				Shift += 4;
			}
			return MethodSignature;
		}
		template <class ResultType, class... ArgumentTypes>
		using TRawFn = typename TAbi<ResultType>::Raw(STRATA_CALL*)(st_call*, typename TAbi<ArgumentTypes>::Raw...);
	} // namespace Detail

	template <class T>
	T FEnv::Setting(const TField<T>& Key) const
	{
		return TAbi<T>::FromRaw(Ptr, TAbi<T>::FromValue(Ptr, Setting(Key.Text).Raw));
	}

	// ---- typed method keys -----------------------------------------------------
	// TMethod<bool(FVals)> Write{"write"};   then   Write(Records, Vals)
	// Declared outside of functions: keys get their numbers once, when their library is loaded.

	template <class ResultType, class... ArgumentTypes>
	struct TMethod<ResultType(ArgumentTypes...)> : Detail::FKey
	{
		const char* Text;
		st_name Name = 0;
		uint32_t Id = 0;
		explicit TMethod(const char* Str)
			: Text(Str)
		{
		}

		void Bind() override
		{
			Name = Detail::MakePermanentName(Text);
			Id = GApi->method_id(Name, Detail::Signature<ResultType, ArgumentTypes...>());
			if (!Id)
			{
				throw FError(std::string("method '") + Text + "' is already declared with a different signature");
			}
		}

		ResultType operator()(const FRecordset& RawRecords, std::type_identity_t<ArgumentTypes>... Args) const
		{
			st_rs Self = RawRecords.Raw();
			st_env* Env = RawRecords.RawEnv();
			if (!Self.cache)
			{
				throw FError(std::string("method '") + Text + "' called on a null recordset");
			}
			const st_model* Model = Self.cache->model;
			if (Id >= Model->nchains || Model->chains[Id].len == 0)
			{
				throw FError("model '" + Detail::NameStr(Model->name) + "' has no method '" + Text + "'");
			}
			const st_chain* MethodChain = &Model->chains[Id];
			st_call Call{Env, Self, MethodChain, 0, Id};
			auto FunctionPointer = reinterpret_cast<Detail::TRawFn<ResultType, ArgumentTypes...>>(MethodChain->fns[0]);
			if constexpr (std::is_void_v<ResultType>)
			{
				FunctionPointer(&Call, TAbi<ArgumentTypes>::ToRaw(Args)...);
				if (Detail::Failed(Env))
				{
					Detail::Raise(Env);
				}
			}
			else
			{
				auto Result = FunctionPointer(&Call, TAbi<ArgumentTypes>::ToRaw(Args)...);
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
		explicit TCall(st_call* Call)
			: FRecordset(Call->env, Call->self), Frame(Call)
		{
		}

		// Runs the next implementation in the chain: the app installed before this one.
		ResultType Super(std::type_identity_t<ArgumentTypes>... Args) const
		{
			if (Frame->pos + 1 >= Frame->chain->len)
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
			auto FunctionPointer = reinterpret_cast<Detail::TRawFn<ResultType, ArgumentTypes...>>(Frame->chain->fns[Frame->pos + 1]);
			if constexpr (std::is_void_v<ResultType>)
			{
				Frame->pos++;
				FunctionPointer(Frame, TAbi<ArgumentTypes>::ToRaw(Args)...);
				Frame->pos--;
				if (Detail::Failed(Frame->env))
				{
					Detail::Raise(Frame->env);
				}
			}
			else
			{
				Frame->pos++;
				auto Result = FunctionPointer(Frame, TAbi<ArgumentTypes>::ToRaw(Args)...);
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
			static typename TAbi<ResultType>::Raw STRATA_CALL FunctionPointer(st_call* Call, typename TAbi<ArgumentTypes>::Raw... Args) noexcept
			{
				try
				{
					TCall<ResultType(ArgumentTypes...)> Self(Call);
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
			static int Run(void* Function, st_call* Call, const st_value* Args, st_value* Returned, std::index_sequence<Positions...>)
			{
				(void)Args;
				auto FunctionPointer = reinterpret_cast<TRawFn<ResultType, ArgumentTypes...>>(Function);
				if constexpr (std::is_void_v<ResultType>)
				{
					FunctionPointer(Call, TAbi<ArgumentTypes>::FromValue(Call->env, Args[Positions])...);
					*Returned = st_value{};
				}
				else
				{
					auto Result = FunctionPointer(Call, TAbi<ArgumentTypes>::FromValue(Call->env, Args[Positions])...);
					*Returned = TAbi<ResultType>::ToValue(Call->env, Result);
				}
				return Failed(Call->env) ? 0 : 1;
			}
			static int STRATA_CALL FunctionPointer(void* Function, st_call* Call, const st_value* Args, uint32_t Count, st_value* Returned) noexcept
			{
				if (Count != sizeof...(ArgumentTypes))
				{
					SetError(Call->env, "wrong number of arguments");
					return 0;
				}
				return Run(Function, Call, Args, Returned, std::index_sequence_for<ArgumentTypes...>{});
			}
		};

		template <class ServiceType>
		struct TServiceTramp
		{
			static void* STRATA_CALL Make() noexcept
			{
				try
				{
					return new ServiceType();
				}
				catch (...)
				{
					return nullptr;
				}
			}
			static void STRATA_CALL Free(void* Ptr) noexcept
			{
				delete static_cast<ServiceType*>(Ptr);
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
			static void STRATA_CALL FunctionPointer(st_env* Env, void*, const st_value* Args, uint32_t Count) noexcept
			{
				try
				{
					F{}(FEnv(Env), reinterpret_cast<const FValue*>(Args), Count);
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

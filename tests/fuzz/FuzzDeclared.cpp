// Fuzz target: models and fields declared in records of a database (Core::FitDeclared). The input is lines: "M name" a new
// model, "E name" more for one that is there, "I name" what it takes from, "O key=value" an option of it, "F name type" a
// field, "A key=value" an option of that field, "B name" a method it brings, "C name" a check by that method of the last field,
// "L model field" what the app leaves out itself, "S kind" a hook, which is refused, "X" goes on with a model of a definition that
// is over; a value that begins with # is a number. Each is said by the functions an app calls. Whatever they say, there are
// classes, each part left out has its reason, and what the apps ship is as it was without them.
#include "Fuzz.h"
#include "basics/AppHandles.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Declared.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/OpenDefinition.h"
#include "mounting/Runtime.h"

#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr size_t MostLines = 60; // more says nothing new, and takes long

	int64_t NumberIn(std::string_view Text) noexcept
	{
		return Core::WholeNumber(Text).value_or(0);
	}

	// What an app holds while it declares: the handles the host gave it, and the names of what it said last.
	class FDeclaringByLines
	{
	public:
		explicit FDeclaringByLines(st_appdef* InMade) noexcept
			: Made(InMade)
		{
		}

		void Say(std::string_view Line)
		{
			const char Kind = Line.empty() ? ' ' : Line.front();
			const std::string_view Rest = Line.substr(std::min<size_t>(2, Line.size()));
			if (Kind == 'M' || Kind == 'E')
			{
				Model = Api.get().def_model(Made, Core::MakePermanentName(Rest), Kind == 'E' ? 1 : 0);
				Field = 0;
			}
			else if (Kind == 'L')
			{
				const size_t Space = std::min(Rest.find(' '), Rest.size());
				const std::string_view Of = Rest.substr(std::min(Space + 1, Rest.size()));
				Api.get().def_leave_out(Made, Core::MakePermanentName(Rest.substr(0, Space)), Of.empty() ? 0 : Core::MakePermanentName(Of), Why.data(), Why.size());
			}
			else if (Kind == 'S')
			{
				Api.get().def_hook(Made, NumberAs<uint32_t>(NumberIn(Rest) & 7), [](st_env* /*Env*/) noexcept {});
			}
			else if (Kind == 'X')
			{ // the handle of another definition, which is over: nothing behind it may be looked at
				Model = AppSideOfGone();
			}
			else
			{
				SayOfModel(Kind, Rest);
			}
		}

	private:
		static st_modeldef* AppSideOfGone()
		{
			std::vector<Core::FModelDef> Gone(1);
			return Core::AppSide<st_modeldef>(Gone.data());
		}

		void SayOfModel(char Kind, std::string_view Rest)
		{
			if (Kind == 'I')
			{
				Api.get().def_inherit(Model, Core::MakePermanentName(Rest));
			}
			else if (Kind == 'O' || Kind == 'A')
			{
				SayOption(Kind == 'A', Rest);
			}
			else if (Kind == 'F')
			{
				const size_t Space = std::min(Rest.find(' '), Rest.size());
				Field = Core::MakePermanentName(Rest.substr(0, Space));
				Api.get().def_field(Model, Field, NumberAs<uint32_t>(NumberIn(Rest.substr(std::min(Space + 1, Rest.size()))) & 31));
			}
			else if (Kind == 'B')
			{
				static constinit int Anything = 0; // nobody runs it here
				Api.get().def_method(Model, Core::MethodId(Core::MakePermanentName(Rest), 0), &Anything, [](void* /*Function*/, st_call* /*Call*/, const st_value* /*Given*/, uint32_t /*Count*/, st_value* /*Out*/) noexcept
				{ return 0; });
			}
			else if (Kind == 'C')
			{
				Api.get().def_constraint(Model, ST_C_METHOD, Core::MakePermanentName(Rest), &Field, Field == 0 ? 0 : 1, nullptr, "", 0);
			}
		}

		void SayOption(bool bOfField, std::string_view Text)
		{
			const size_t Equals = std::min(Text.find('='), Text.size());
			const std::string_view Said = Text.substr(std::min(Equals + 1, Text.size()));
			const st_name Key = Core::MakePermanentName(Text.substr(0, Equals));
			const FValue Value = Said.starts_with('#') ? FValue(NumberIn(Said.substr(1))) : FValue(Said);
			if (bOfField)
			{
				Api.get().def_field_attr(Model, Field, Key, Value.Raw);
			}
			else
			{
				Api.get().def_attr(Model, Key, Value.Raw);
			}
		}

		static constexpr std::string_view Why = "it is not to be now";
		std::reference_wrapper<const st_host_api> Api = Core::FRuntime::AppApi();
		st_appdef* Made;
		st_modeldef* Model = nullptr;
		st_name Field = 0;
	};

	void ExpectAsShipped(const Core::FRegistry& Plain, const Core::FRegistry& Now)
	{
		for (const auto& Shipped : Plain.AllModels())
		{
			const Core::FModelClass* const Model = Now.Get(Shipped->Name);
			Fuzz::Expect(Model != nullptr && Model->Table == Shipped->Table && Model->OriginApp == Shipped->OriginApp, "a shipped model is another");
			for (const Core::FField& Field : Shipped->Fields)
			{
				const Core::FField* const Same = RequirePointed(Model).FieldNamed(Field.Name);
				Fuzz::Expect(Same != nullptr && Same->Type == Field.Type && Same->Flags == Field.Flags && Same->Groups == Field.Groups && Same->Comodel == Field.Comodel, "a shipped field is another");
			}
		}
	}
} // namespace

STRATA_FUZZ_TARGET(Declared)
{
	static const Core::TKeptToTheEnd<std::shared_ptr<Core::FRegistry>> Kept(Core::MakeRegistry({"base"})); // the apps' own classes, the same for every input: memory and nothing else
	const Core::FRegistry& Plain = RequirePointed((*Kept).get());
	const auto Parts = std::make_shared<Core::FAppDef>();
	{
		const Core::FOpenDefinition Asked(*Parts, Core::FOpenDefinition::EAsked::Records);
		FDeclaringByLines App(Core::AppSide<st_appdef>(Parts.get()));
		std::string_view Left = Input;
		for (size_t Line = 0; Line < MostLines && !Left.empty(); ++Line)
		{
			const size_t End = std::min(Left.find('\n'), Left.size());
			App.Say(Left.substr(0, End));
			Left.remove_prefix(std::min(End + 1, Left.size()));
		}
	}
	Fuzz::Expect(Parts->Hooks.empty(), "code was taken out of records");
	if (!Parts->Error.empty())
	{
		return; // all of it is refused, and the app goes on with what it had
	}
	const Core::FFitted Fitted = Core::FitDeclared(Plain, {{.App = "base", .Parts = Parts}});
	Fuzz::Expect(Fitted.Classes != nullptr, "there are no classes");
	for (const Core::FLeftOut& One : Fitted.LeftOut)
	{
		Fuzz::Expect(!One.Why.empty(), "a part is left out without a reason");
	}
	ExpectAsShipped(Plain, *Fitted.Classes);
}

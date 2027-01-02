// Studio's layer on a screen, and what comes after it (Layer.h).
#include "Documents.h"
#include "Layer.h"
#include "Windows.h"

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	thread_local bool GOnlyTrying = false;
	struct FOnlyTrying
	{
		const bool bBefore = GOnlyTrying;

		FOnlyTrying()
		{
			GOnlyTrying = true;
		}
		~FOnlyTrying()
		{
			GOnlyTrying = bBefore;
		}
		FOnlyTrying(const FOnlyTrying&) = delete;
		FOnlyTrying& operator=(const FOnlyTrying&) = delete;
	};

	// Thrown to undo what was only tried.
	struct FTriedEnough
	{
	};

	// Refuses the first change of its layer that has no place on the view: the engine leaves such a one out and says nothing to
	// whoever wrote it.
	void RequirePlaced(const FRecordset& View)
	{
		const FRecordset Layer = Studio::LayersOn(View);
		const FVals Whole = Base::WholeView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "");
		for (const Studio::FDocument& Change : Studio::Parsed(Whole.Get("left_out").AsStr()))
		{
			if (Change["view"] == Layer.Id())
			{
				throw FError(Change["why"].get<std::string>());
			}
		}
	}

	// The views that change this one, in the order the engine goes through them.
	FRecordset ChangesOf(const FRecordset& View)
	{
		FRecordset Out = View.Browse({});
		for (const FRecordset&& Child : Base::Search(View.Env()["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View.Id())}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id")))
		{
			if (Cast<FIrUiView>(Child).IsExtension() && !Child.Get("arch_db").AsStr().empty())
			{
				Out = Out | Child;
			}
		}
		return Out;
	}

	// Adds a view that comes after Studio's layer and what changes it, branch by branch. What changes a layer is one too, and an
	// app's own changes come before every layer whatever their number.
	void AddLater(const FRecordset& View, bool bOfLayer, int Depth, FRecordset& Later)
	{
		const bool bLayer = bOfLayer || View.Get("layer").AsBool();
		Later = bLayer ? Later | View : Later;
		if (Depth < Studio::MostInherited) // untested (always so): the engine refuses a circle when it is written
		{
			for (const FRecordset&& Child : ChangesOf(View))
			{
				AddLater(Child, bLayer, Depth + 1, Later);
			}
		}
	}
} // namespace

std::string FStudioSequence::OnNextById_Implementation(FSuper Super)
{
	if (!Studio::IsOnlyTrying() || Num() != 1)
	{
		return Super();
	}
	CheckAccess(EPerm::Read); // as the sequence asks itself
	FIrSequence Counted = Cast<FIrSequence>(Sudo());
	if (!CountsBeside(Counted))
	{
		return Super(); // its number is kept with it, and goes back with everything else
	}
	// access: a sequence that whoever asks may read, and its double, which goes with what is tried
	const FRecordset Sequences = Env().Sudo()["ir.sequence"];
	const std::string Marker = "studio.tried." + std::to_string(Id());
	FRecordset Double = Base::Search(Sequences, FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = Marker}}.Limit(1));
	if (Double.IsEmpty())
	{
		FVals Values = Env().Vals({{"name", Marker}, {"code", Marker}, {"implementation", "no_gap"}, {"number_next", NextNumber(Counted)}});
		for (const char* Copied : {"prefix", "suffix", "padding", "number_increment"})
		{
			Values.Set(Copied, Sudo().Get(Copied));
		}
		Double = Base::Create(Sequences, Values);
	}
	return Cast<FIrSequence>(Double).NextById();
}

FRecordset Studio::LayersOn(const FRecordset& Views)
{
	return Base::Search(Views.Env().Sudo()["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = LayerKey}, {.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Views)}}.WithArchived());
}

// As a layer (ir.ui.view, layer) it may keep a part of the screen from more people than the app does, and shows it to nobody the
// app hides it from.
void Studio::WriteLayer(const FRecordset& View, const std::string& Arch)
{
	const FRecordset Layer = LayersOn(View);
	const FEnv Env = View.Env();
	if (Arch.empty() && Base::Search(Env["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Layer)}}.WithArchived()).IsEmpty())
	{
		Base::Unlink(Layer);
	}
	else if (Layer.IsEmpty())
	{
		Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "Studio: " + std::string(View.Get("name").AsStr())},
		                                          {"model", View.Get("model")},
		                                          {"type", View.Get("type")},
		                                          {"key", LayerKey},
		                                          {"mode", "extension"},
		                                          {"layer", true},
		                                          {"priority", LayerPriority},
		                                          {"inherit_id", FValue::Ref(View.Id())},
		                                          {"arch_db", Arch}}));
	}
	else
	{ // one that another view hangs on stays, and changes nothing
		Base::Write(Layer, Env.Vals({{"arch_db", Arch.empty() ? "<data/>" : Arch}, {"active", true}, {"layer", true}}));
	}
}

void Studio::PutLayer(const FRecordset& View, const std::string& Arch)
{
	WriteLayer(View, Arch);
	if (!Arch.empty()) // untested: without a change none can lack its place; it only spares putting the screen together
	{
		RequirePlaced(View);
	}
}

// review: this follows FCombining::ApplyViewsThatChange and HoldBack (src/views/InheritedViews.cpp) step by step, and has to be
// changed with them
FRecordset Studio::LaterViews(const FRecordset& View)
{
	const FRecordset Layer = LayersOn(View);
	const int64_t Number = Layer.IsEmpty() ? LayerPriority : Layer.Get("priority").AsInt();
	FRecordset Later = View.Browse({});
	FRecordset Last = View.Browse({}); // what was changed in the XML on the screen itself: after every layer, and nothing that hangs on it counts
	for (const FRecordset&& Child : ChangesOf(View))
	{
		const int64_t Own = Child.Get("priority").AsInt();
		if (Child.Get("key").AsStr() == FIrUiView::OwnChangesKey)
		{
			Last = Last | Child;
		}
		else if (Child.Id() == Layer.Id())
		{
			AddLater(Child, true, 0, Later);
		}
		else if (Own > Number || (Own == Number && !Layer.IsEmpty() && Child.Id() > Layer.Id()))
		{
			AddLater(Child, false, 0, Later);
		}
	}
	return (Later - Layer) | Last;
}

void Studio::PutAside(const FRecordset& Views)
{
	if (!Views.IsEmpty())
	{
		Base::Write(Views, Views.Env().Vals({{"active", false}}));
	}
}

void Studio::OnlyTry(const FEnv& Env, const std::function<void()>& Body)
{
	const FOnlyTrying Trying;
	try
	{
		Env.Atomic([&]
		{
			Body();
			throw FTriedEnough{};
		});
	}
	catch (const FTriedEnough&)
	{ // undone, as it was meant
	}
}

bool Studio::IsOnlyTrying()
{
	return GOnlyTrying;
}

std::string Studio::WholeScreen(const FRecordset& View)
{
	return std::string(Base::GetView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "").Get("arch").AsStr());
}

std::string Studio::WholeWithRoles(const FRecordset& View)
{
	return std::string(Base::WholeView(View.Env()[std::string(View.Get("model").AsStr())], View.Id(), "").Get("arch").AsStr());
}

FRecordset Studio::PublishedOn(const FRecordset& View, uint32_t Most)
{
	return Base::Search(View.Env()["studio.screen"], FDomain{{.Field = "view_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}}.OrderBy("number desc").Limit(Most));
}

int Studio::StepsBelow(FRecordset View)
{
	int Out = 0;
	for (View = View.Related("inherit_id"); Out < MostInherited && !View.IsEmpty(); View = View.Related("inherit_id"))
	{
		++Out;
	}
	return Out;
}

std::string Studio::BuiltOn(const FRecordset& Views)
{
	std::string Named;
	for (const FRecordset&& View : WithAllBelow(Views, "inherit_id") - Views)
	{
		Named += (Named.empty() ? "'" : ", '") + TextIn(View, "name") + "' (" + std::to_string(View.Id()) + ")";
	}
	return Named;
}

// The database keeps a view another one is built on.
void Studio::RequireNoneBuiltOn(const FRecordset& Views)
{
	if (const std::string Named = BuiltOn(Views); !Named.empty())
	{
		throw FError(FLocText::Format(LOCTEXT("ViewsBuiltOn", "Other views inherit from what was made in Studio: {0}. Delete them or let them inherit from another view first."), Named));
	}
}

FRecordset Studio::NamedBy(const FRecordset& Record)
{
	return Base::Search(Record.Env()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Record.Model()}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Record.Id()}}.Limit(1));
}

std::string Studio::AppOf(const FRecordset& View)
{
	if (View.Get("key").AsStr() == LayerKey)
	{
		return "studio";
	}
	const FRecordset Named = NamedBy(View);
	return Named.IsEmpty() ? std::string() : std::string(Named.Get("module").AsStr());
}

#undef LOCTEXT_NAMESPACE

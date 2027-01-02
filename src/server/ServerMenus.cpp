// Menus and the windows they open: where a client starts (ServerMenus.h).
#include "server/ServerMenus.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "server/ServerActions.h"
#include "server/ServerMenuLooks.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "views/ViewForUser.h"

#include <base/models/ir_actions.h>
#include <base/models/ir_ui_menu.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		std::string TextOf(const FRecordset& Record, const std::string_view& Field)
		{
			const FValue Value = Record.Get(Field);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

	} // namespace

	std::map<st_id, std::string> ExternalIds(const Strata::FEnv& Env, const char* Model)
	{
		std::map<st_id, std::string> Out;
		// access: external ids are the administrators' to read; the ones of menus and actions name their texts for every user.
		const FRecordset Rows = Base::Search(Env.Sudo()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}});
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			Out[Rows[Index].Get("res_id").AsInt()] = TextOf(Rows[Index], "module") + "." + TextOf(Rows[Index], "name");
		}
		return Out;
	}

	std::string NamedIn(const std::map<st_id, std::string>& Keys, const char* Model, st_id Id, const std::string& Source)
	{
		const auto Key = Keys.find(Id);
		const std::string* Text = Key == Keys.end() || Core::GLang.IsEmpty() ? nullptr : Core::TextFor(Core::GLang, Model, Key->second, Source);
		return (Text != nullptr) ? *Text : Source;
	}

	std::string PictureOf(const std::string& Written)
	{
		const size_t Comma = Written.find(',');
		return Comma == std::string::npos ? std::string() : Host::Picture(Written.substr(0, Comma), Written.substr(Comma + 1));
	}

	const FModelClass* ReadableModel(const FRequest& ClientRequest, const std::string& Name)
	{
		const st_name Known = FindPermanentName(Name);
		const FModelClass* Model = (Known != 0U) ? ClientRequest.Env()->ModelRegistry->Get(Known) : nullptr;
		return (Model != nullptr) && Core::IsOperationAllowed(ClientRequest.Env(), Model, ST_PERM_READ) ? Model : nullptr;
	}

	namespace
	{
		// An entry that is for the person by its own roles and by what it opens.
		struct FMenuEntry
		{
			std::string Name{};
			std::string Icon{}; // the picture as a row names it: "sale,static/icon.svg", with a colour behind it or without
			int64_t Sequence = 0;
			bool bLast = false;   // it has no number to stand by: after all that have one, as the storage puts it
			FJson Action{};       // null: it opens nothing
			st_id Uploaded = 0;   // an ir.attachment said to be its picture
			bool bHidden = false; // by what an app says of it: then neither it nor what stands under it now is sent
		};
		using FMenuEntries = std::map<st_id, FMenuEntry>;

		// The entry as it was shipped; none where it is for others, or opens what the person may not.
		std::optional<FMenuEntry> EntryShipped(const FRequest& ClientRequest, const FRecordset& Menu)
		{
			const std::vector<st_id> Roles = Menu.Related("group_ids").Ids();
			if (!Roles.empty() && !Core::HoldsAny(ClientRequest.Env(), Roles))
			{
				return std::nullopt;
			}
			const FValue Sequence = Menu.Get("sequence");
			FMenuEntry Out{.Name = TextOf(Menu, "name"), .Icon = TextOf(Menu, "web_icon"), .Sequence = Sequence.AsInt(), .bLast = Sequence.IsNull()};
			const std::string Action = TextOf(Menu, "action");
			const size_t Comma = Action.find(',');
			if (Comma == std::string::npos)
			{
				return Out;
			}
			const st_id ActionId = Core::WholeNumber(std::string_view(Action).substr(Comma + 1)).value_or(0);
			const std::string Kind = Action.substr(0, Comma);
			const FModelClass* Opened = Kind == "ir.actions.act_window" ? Core::ModelOfWindow(ClientRequest.Env(), ActionId) : nullptr;
			Out.Action = (Opened != nullptr) ? FJson{{"model", Kind}, {"id", ActionId}, {"res_model", Opened->NameText}} : OtherActionJson(ClientRequest, Kind, ActionId);
			return Out.Action.is_null() ? std::nullopt : std::optional(std::move(Out));
		}

		// What an app says of an entry, but for where it stands.
		void PutLook(const FRequest& ClientRequest, const FMenuLook& Look, FMenuEntry& Entry)
		{
			Entry.Name = Look.Name.empty() ? Entry.Name : Look.Name;
			Entry.Sequence = Look.Sequence.value_or(Entry.Sequence);
			Entry.bLast = Entry.bLast && !Look.Sequence;
			Entry.Uploaded = Look.Picture;
			Entry.bHidden = Look.bHidden || (!Look.Roles.empty() && !Core::HoldsAny(ClientRequest.Env(), Look.Roles));
			if (!Look.Color.empty())
			{
				Entry.Icon = Entry.Icon.substr(0, Entry.Icon.find(',', Entry.Icon.find(',') + 1)) + "," + Look.Color; // in place of a colour of its own
			}
		}

		// Whether an entry is for the person where it was shipped: every entry above it there is for them too. What may be said of an
		// entry never gives anybody one for which this is false.
		// review: a folder without roles whose own entries are kept from them is for them, though it was not shown while they saw
		// nothing in it: once an entry they are sent is moved into it, they are sent its name and picture
		bool WasSent(const FMenuPlaces& Shipped, const FMenuEntries& Entries, st_id Menu)
		{
			bool bSent = ReachesTop(Shipped, Menu);
			while (bSent && Menu != 0)
			{
				bSent = Entries.contains(Menu);
				Menu = Shipped.at(Menu);
			}
			return bSent;
		}

		// The entries a person is sent, as they stand under one another.
		struct FMenuTree
		{
			FMenuEntries Entries;
			FUploadedPictures Pictures;
			std::map<st_id, std::vector<st_id>> Children{}; // in order; under 0 those at the top

			FMenuTree(FMenuEntries InEntries, FUploadedPictures InPictures)
				: Entries(std::move(InEntries)), Pictures(std::move(InPictures))
			{
			}

			// One that opens nothing and holds nothing is not shown.
			[[nodiscard]] bool IsShown(st_id Menu) const
			{
				const auto Under = Children.find(Menu);
				const bool bHolds = Under != Children.end() && std::ranges::any_of(Under->second, [this](st_id Child)
				{ return IsShown(Child); });
				return bHolds || !Entries.at(Menu).Action.is_null();
			}

			// Those under `Parent`, each with its own.
			FJson Below(st_id Parent)
			{
				FJson Out = FJson::array();
				for (const st_id Menu : Children[Parent])
				{
					if (!IsShown(Menu))
					{
						continue;
					}
					const FMenuEntry& Entry = Entries.at(Menu);
					FJson Node = {{"id", Menu}, {"name", Entry.Name}, {"sequence", Entry.Sequence}};
					const std::string Uploaded = Pictures.Take(Menu, Entry.Uploaded);
					if (const std::string Picture = Uploaded.empty() ? PictureOf(Entry.Icon) : Uploaded; !Picture.empty())
					{
						Node.emplace("icon", Picture);
					}
					Node.emplace("action", FJson(Entry.Action));
					CountAnswer(Node);
					Node.emplace("children", Below(Menu));
					Out.push_back(std::move(Node));
				}
				return Out;
			}
		};
	} // namespace

	FJson MenusJson(const FRequest& ClientRequest)
	{
		// access: read as the system; each entry is sent only to whom its roles, those above it and what is said of it name
		const Strata::FEnv Env = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo();
		const std::map<st_id, std::string> Keys = ExternalIds(Env, "ir.ui.menu");
		const FRecordset Menus = Base::Search(Env["ir.ui.menu"], FDomain());
		const std::map<st_id, FMenuLook> Looks = ReadMenuLooks(Base::MenuLooksOf(Env["ir.ui.menu"]));
		FMenuPlaces Shipped;
		FMenuEntries Entries;
		std::vector<st_id> Order;
		for (uint32_t Index = 0; Index < Menus.Num(); ++Index)
		{
			const FRecordset Menu = Menus[Index];
			const FValue Parent = Menu.Get("parent_id");
			Shipped.emplace(Menu.Id(), Parent.IsNull() ? 0 : Parent.AsInt());
			std::optional<FMenuEntry> Entry = EntryShipped(ClientRequest, Menu);
			if (!Entry)
			{
				continue; // not for this user: nothing shipped under it is reached either
			}
			Entry->Name = NamedIn(Keys, "ir.ui.menu", Menu.Id(), Entry->Name);
			if (const auto Look = Looks.find(Menu.Id()); Look != Looks.end())
			{
				PutLook(ClientRequest, Look->second, *Entry);
			}
			Order.push_back(Menu.Id());
			Entries.emplace(Menu.Id(), std::move(*Entry));
		}
		std::ranges::stable_sort(Order, {}, [&Entries](st_id Menu)
		{
			const FMenuEntry& Entry = Entries.at(Menu);
			return std::tuple(Entry.bLast, Entry.Sequence, Menu);
		});
		const FMenuPlaces Places = PlacesSaid(Shipped, Looks);
		FMenuTree Tree(std::move(Entries), FUploadedPictures(Env, Looks));
		for (const st_id Menu : Order)
		{
			if (!Tree.Entries.at(Menu).bHidden && WasSent(Shipped, Tree.Entries, Menu))
			{
				Tree.Children[Places.at(Menu)].push_back(Menu);
			}
		}
		return Tree.Below(0);
	}

	void PutViewKinds(FJson& Action, const std::string& Written, const FJson& First)
	{
		FJson Modes = FJson::array();
		FJson Views = FJson::array();
		FJson ViewId = First;
		for (size_t At = 0; At <= Written.size();)
		{
			const size_t End = std::min(Written.find(',', At), Written.size());
			std::string Mode = Written.substr(At, End - At);
			std::erase(Mode, ' ');
			if (!Mode.empty())
			{
				// The first kind written has the view, also where there is no such kind: it is never another's.
				const FJson Own = std::exchange(ViewId, nullptr);
				const std::string Kind = KindOfView(Mode);
				// Each kind there is, once: what is written is a text of any length.
				if (!Kind.empty() && std::ranges::find(Modes, FJson(Kind)) == Modes.end())
				{
					Views.push_back(FJson::array({Own, Kind}));
					Modes.push_back(Kind);
				}
			}
			At = End + 1;
		}
		Action["view_mode"] = std::move(Modes);
		Action["views"] = std::move(Views);
	}

	FJson WindowActionJson(const FRequest& ClientRequest, st_id Id, EWindowAs As)
	{
		FJson Out;
		const Strata::FEnv Env(ClientRequest.Env()->Raw());
		const FModelClass* const Model = Core::ModelOfWindow(ClientRequest.Env(), Id);
		if (Model == nullptr)
		{
			return Out;
		}
		const FRecordset Action = Env.Sudo()["ir.actions.act_window"].Browse({Id}); // access: ModelOfWindow: it is there for them
		Out["id"] = Id;
		Out["type"] = "ir.actions.act_window";
		Out["name"] = NamedIn(ExternalIds(Env, "ir.actions.act_window"), "ir.actions.act_window", Id, TextOf(Action, "name"));
		Out["res_model"] = TextOf(Action, "res_model");
		Out["target"] = TextOf(Action, "target");
		Out["limit"] = Action.Get("limit").AsInt();
		Out["res_id"] = (Action.Get("res_id").AsInt() != 0) ? FJson(Action.Get("res_id").AsInt()) : FJson(nullptr);
		Out["help"] = TextOf(Action, "help");
		const FValue ViewId = Action.Get("view_id");
		const FValue SearchViewId = Action.Get("search_view_id");
		Out["search_view_id"] = SearchViewId.IsNull() ? FJson(nullptr) : FJson(SearchViewId.AsInt());
		PutViewKinds(Out, TextOf(Action, "view_mode"), ViewId.IsNull() ? FJson(nullptr) : FJson(ViewId.AsInt()));
		const FWindowLook Look = As == EWindowAs::Arranged ? ReadWindowLook(Base::WindowLooksOf(Action)) : FWindowLook();
		PutKindsSaid(Env.Sudo(), Model, Look, Out); // access: only which kinds of view can be opened is asked, of a window that is there for them
		for (const char* Name : {"domain", "context"})
		{
			const bool bDomain = std::string_view(Name) == "domain";
			const std::string Kept = bDomain ? TextOf(Action, Name) : ContextSaid(Look, TextOf(Action, Name));
			const std::string Written = Core::ConditionFor(ClientRequest.Env(), Model, Kept); // access: ConditionFor: names no field kept from them, nor does a filter put on
			Out[Name] = WrittenJson(Written, bDomain ? FJson::array() : FJson::object());
			const std::string AsWritten = std::string(Name) + "_text";
			Out[std::string_view(AsWritten)] = Written;
		}
		return Out;
	}

	FJson ActionJson(const FRequest& ClientRequest, const std::string& IdText)
	{
		FJson Out = WindowActionJson(ClientRequest, Core::WholeNumber(IdText).value_or(0), EWindowAs::Arranged);
		if (Out.is_null())
		{ // the same answer for an action that is gone and for one that opens what the user may not read
			RefuseRequest(404, "there is no window action with id " + NameForMessage(IdText));
		}
		return Out;
	}

} // namespace Strata::Server

// How an app has menus and windows shown (ServerMenuLooks.h).
#include "server/ServerMenuLooks.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "records/Files.h"
#include "server/ServerRequest.h"
#include "views/FoundViews.h"
#include "views/ViewForUser.h"

#include <base/models/ir_attachment.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{
		// What an app said, or an empty object for what is none.
		FJson ReadLooks(std::string_view Text)
		{
			// fuzzed: MenuLooks, WindowLook
			FJson Read = Text.size() <= MostLooksBytes ? Core::ReadOutsideJson(Text) : FJson(); // not a body: what an app says of its menus and windows
			return Read.is_object() ? Read : FJson::object();
		}

		// What stands under a key of an object; null when nothing does.
		FJson Under(const FJson& Said, const char* Key)
		{
			return Said.value(Key, FJson());
		}

		// A list that is said, or an empty one for anything else.
		FJson ListIn(const FJson& Said)
		{
			return Said.is_array() ? Said : FJson::array();
		}

		std::string WordsIn(const FJson& Said)
		{
			return Said.is_string() ? Said.get<std::string>() : std::string();
		}

		// The number of a record; none for anything else.
		std::optional<st_id> RecordIn(const FJson& Said)
		{
			const std::optional<int64_t> Number = Core::WholeNumberIn(Said);
			return Number.value_or(0) > 0 ? Number : std::nullopt;
		}

		// The roles that are said, or none where any of them cannot be read.
		std::optional<std::vector<st_id>> RolesIn(const FJson& Said)
		{
			std::vector<st_id> Out;
			for (const FJson& One : ListIn(Said))
			{
				Out.push_back(RecordIn(One).value_or(0));
			}
			const bool bRead = Said.is_array() && std::ranges::find(Out, st_id{0}) == Out.end();
			return bRead ? std::optional(Out) : std::nullopt;
		}

		FMenuLook MenuLookIn(const FJson& Said)
		{
			FMenuLook Out;
			const std::string Color = WordsIn(Under(Said, "color"));
			Out.Name = WordsIn(Under(Said, "name"));
			Out.Color = Host::IsPictureColor(Color) ? Color : std::string();
			Out.Picture = RecordIn(Under(Said, "picture")).value_or(0);
			Out.Sequence = Core::WholeNumberIn(Under(Said, "sequence"));
			Out.Parent = Core::WholeNumberIn(Under(Said, "parent"));
			// review: these two decide who is sent the entry: where one is there and cannot be read, nobody is
			const std::optional<std::vector<st_id>> Roles = RolesIn(Said.value("groups", FJson::array()));
			Out.Roles = Roles.value_or(std::vector<st_id>());
			Out.bHidden = !Roles || Said.value("hidden", FJson(false)) != FJson(false);
			return Out;
		}
	} // namespace

	std::map<st_id, FMenuLook> ReadMenuLooks(std::string_view Text)
	{
		std::map<st_id, FMenuLook> Out;
		const FJson All = ReadLooks(Text);
		for (const auto& [Key, Said] : All.items())
		{
			const st_id Menu = Core::WholeNumber(Key).value_or(0);
			if (Said.is_object() && Key == std::to_string(Menu)) // one way to write each number, so that none is there twice
			{
				Out.emplace(Menu, MenuLookIn(Said));
			}
		}
		return Out;
	}

	bool ReachesTop(const FMenuPlaces& Places, st_id Menu)
	{
		for (size_t Level = 1; Level <= MostMenuLevels; ++Level)
		{
			const auto Place = Places.find(Menu);
			if (Place == Places.end())
			{
				return false;
			}
			if (Place->second == 0)
			{
				return true;
			}
			Menu = Place->second;
		}
		return false;
	}

	namespace
	{
		// The entries whose way up comes back to themselves.
		std::set<st_id> EntriesInCircles(const FMenuPlaces& Places)
		{
			std::set<st_id> Out;
			std::map<st_id, st_id> PassedFrom; // from which entry each was first come by
			for (const auto& [Start, Above] : Places)
			{
				auto At = Places.find(Start);
				while (At != Places.end() && PassedFrom.emplace(At->first, Start).second)
				{
					At = Places.find(At->second);
				}
				if (At != Places.end() && PassedFrom.at(At->first) == Start)
				{ // come by on this same way: a circle
					for (st_id Entry = At->first; Out.insert(Entry).second;)
					{
						Entry = Places.at(Entry);
					}
				}
			}
			return Out;
		}

		// The nearest entry on the way up from this one, itself too, that does not stand where it was shipped. There has to be one.
		st_id NearestMoved(const FMenuPlaces& Shipped, const FMenuPlaces& Places, st_id Entry)
		{
			while (Places.at(Entry) == Shipped.at(Entry))
			{
				Entry = Places.at(Entry);
			}
			return Entry;
		}

		// The moves that cannot be: those in a circle, or, once there is none, the nearest move above each entry that no longer
		// comes to the top as it did. An entry that never did asks nothing of anybody.
		std::set<st_id> WrongMoves(const FMenuPlaces& Shipped, const FMenuPlaces& Places)
		{
			std::set<st_id> Out;
			for (const st_id Entry : EntriesInCircles(Places))
			{
				if (Places.at(Entry) != Shipped.at(Entry))
				{
					Out.insert(Entry);
				}
			}
			if (!Out.empty())
			{
				return Out;
			}
			for (const auto& [Entry, Above] : Places)
			{
				if (ReachesTop(Shipped, Entry) && !ReachesTop(Places, Entry)) // so its way is not the shipped one: something on it moved
				{
					Out.insert(NearestMoved(Shipped, Places, Entry));
				}
			}
			return Out;
		}
	} // namespace

	FMenuPlaces PlacesSaid(const FMenuPlaces& Shipped, const std::map<st_id, FMenuLook>& Looks)
	{
		FMenuPlaces Out = Shipped;
		for (const auto& [Entry, Look] : Looks)
		{
			const auto Place = Out.find(Entry);
			if (Place != Out.end() && Look.Parent)
			{
				Place->second = *Look.Parent;
			}
		}
		// Taking one move back can make another wrong: each round takes back one at the least, so it comes to an end.
		for (std::set<st_id> Wrong = WrongMoves(Shipped, Out); !Wrong.empty(); Wrong = WrongMoves(Shipped, Out))
		{
			for (const st_id Entry : Wrong)
			{
				Out.at(Entry) = Shipped.at(Entry);
			}
		}
		return Out;
	}

	FUploadedPictures::FUploadedPictures(const Strata::FEnv& System, const std::map<st_id, FMenuLook>& Looks)
	{
		std::vector<st_id> Named;
		for (const auto& [Menu, Look] : Looks)
		{
			if (Look.Picture != 0)
			{
				Named.push_back(Look.Picture);
			}
		}
		if (Named.empty()) // untested (always so): it only saves a search that finds nothing
		{
			return;
		}
		// access: only files of a menu, each shown for that menu alone (Take), to whoever is sent it (MenusJson)
		const FRecordset Found = Base::Search(System["ir.attachment"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Named)}, {.Field = "res_model", .OperatorCode = ST_EQ, .Value = "ir.ui.menu"}, {.Field = "ready", .OperatorCode = ST_EQ, .Value = true}});
		for (const FRecordset&& File : Found)
		{
			Files.emplace(File.Id(), File);
		}
	}

	std::string FUploadedPictures::Take(st_id Menu, st_id File)
	{
		static constexpr auto Kinds = FixedSet<std::string_view>({"image/png", "image/jpeg", "image/webp"}); // no SVG: it can hold a program
		const auto Found = Files.find(File);
		if (Room == 0 || Found == Files.end() || Found->second.Get("res_id").AsInt() != Menu) // untested (without "Room == 0"): with no room left it only saves a read
		{
			return "";
		}
		std::string Bytes;
		bool bRead = false;
		Core::WithoutThrowing("reading the uploaded picture of a menu", [&] // the shipped one stands in for it, and everybody gets in
		{
			Bytes = Base::BytesOf(Found->second, 0, NumberAs<int64_t>(MostPictureBytes + 1));
			bRead = true;
		});
		if (!bRead)
		{
			Room = 0; // a store that does not answer is waited for once, not once for each picture
			return "";
		}
		const std::string Kind = Core::KindOfBytes(Bytes).Mime;
		if (Bytes.size() > MostPictureBytes || !Kinds.contains(Kind))
		{
			return "";
		}
		if (Bytes.size() > Room)
		{
			Room = 0; // nor is any other read after it
			return "";
		}
		Room -= Bytes.size();
		return "data:" + Kind + ";base64," + Crypto::ToBase64(Bytes, Crypto::EBase64::Standard);
	}

	std::string KindOfView(std::string_view Written)
	{
		if (Written == "tree")
		{
			return "list";
		}
		return Core::IsSubview(Written) ? std::string(Written) : std::string();
	}

	namespace
	{
		// A kind that may be put into a window or taken out of it: records are opened in the form and found with the search,
		// whatever is said.
		std::string MovableKind(const FJson& Said)
		{
			const std::string Kind = KindOfView(WordsIn(Said));
			return Kind == "form" || Kind == "search" ? std::string() : Kind;
		}

		// The first MostFilters names of filters in a list; what is no name is passed over.
		std::vector<std::string> FilterNamesIn(const FJson& Said)
		{
			const auto IsOfName = [](char Letter) noexcept
			{ return Ascii::IsLetterOrDigit(Letter) || Letter == '_'; };
			std::vector<std::string> Out;
			for (const FJson& One : ListIn(Said))
			{
				const std::string Name = WordsIn(One);
				if (Out.size() < MostFilters && !Name.empty() && Name.size() <= LongestFilterName && std::ranges::all_of(Name, IsOfName))
				{
					Out.push_back(Name);
				}
			}
			return Out;
		}

		std::vector<std::pair<std::string, st_id>> AddedKindsIn(const FJson& Said)
		{
			std::vector<std::pair<std::string, st_id>> Out;
			for (const FJson& One : ListIn(Said))
			{
				const FJson Entry = One.is_object() ? One : FJson::object();
				const std::string Kind = MovableKind(Under(Entry, "kind"));
				const FJson View = Under(Entry, "view");
				const std::optional<st_id> Id = View.is_null() ? std::optional<st_id>(0) : RecordIn(View);
				if (!Kind.empty() && Id)
				{
					Out.emplace_back(Kind, *Id);
				}
			}
			return Out;
		}
	} // namespace

	FWindowLook ReadWindowLook(std::string_view Text)
	{
		const FJson Said = ReadLooks(Text);
		FWindowLook Out;
		Out.Added = AddedKindsIn(Under(Said, "added"));
		for (const FJson& One : ListIn(Under(Said, "removed")))
		{
			Out.Removed.push_back(MovableKind(One));
		}
		Out.First = KindOfView(WordsIn(Under(Said, "first")));
		Out.FiltersOn = FilterNamesIn(Under(Said, "filters_on"));
		Out.FiltersOff = FilterNamesIn(Under(Said, "filters_off"));
		return Out;
	}

	namespace
	{
		// Whether a client that asks for this kind of view gets one: the view `Id`, when it stands on its own, is switched on and of
		// this model and kind; for 0 the model's own, written or made from its fields. One it does not get would keep the whole
		// window from opening, as a client asks for all its views at once.
		bool CanBeShown(const Strata::FEnv& System, const FModelClass* Model, const std::string& Kind, st_id Id)
		{
			try
			{
				// access: only whether there is one is told; what a person sees of it is decided when they ask for it
				Core::FFoundView Found;
				Core::FindView(System, Model, Id, Kind, Found);
				return Id == 0 || (Found.Id == Id && Found.Type == Kind && System["ir.ui.view"].Browse({Id}).Get("active").AsBool());
			}
			catch (const FError&)
			{
				return false;
			}
		}

		// Whether a kind of view shows records together; the others show one, or none.
		bool ShowsTogether(const FJson& View)
		{
			const FJson& Kind = View.at(1);
			return Kind != "form" && Kind != "search" && Kind != "document";
		}
	} // namespace

	void PutKindsSaid(const Strata::FEnv& System, const FModelClass* Model, const FWindowLook& Look, FJson& Window)
	{
		const FJson Shipped = Window.at("views");
		FJson Views = FJson::array(); // [view id or null, kind]
		const auto PlaceOf = [&Views](const std::string& Kind)
		{
			return std::ranges::find_if(Views, [&](const FJson& One)
			{ return One.at(1) == Kind; });
		};
		for (const FJson& One : Shipped)
		{
			if (std::ranges::find(Look.Removed, One.at(1).get<std::string>()) == Look.Removed.end())
			{
				Views.push_back(One);
			}
		}
		for (const auto& [Kind, View] : Look.Added)
		{
			if (PlaceOf(Kind) == Views.end() && CanBeShown(System, Model, Kind, View))
			{
				Views.push_back(FJson::array({View == 0 ? FJson(nullptr) : FJson(View), Kind}));
			}
		}
		if (std::ranges::none_of(Views, ShowsTogether))
		{
			return; // nothing would show the records together: all of it is left out
		}
		auto First = PlaceOf(Look.First);
		if (First == Views.end() && !Shipped.empty() && ShowsTogether(Shipped.front()))
		{
			First = std::ranges::find_if(Views, ShowsTogether); // a form that only came to be first would open a new record at once
		}
		if (First != Views.end())
		{
			const FJson Moved = *First;
			Views.erase(First);
			Views.insert(Views.begin(), Moved);
		}
		FJson Modes = FJson::array();
		for (const FJson& One : Views)
		{
			Modes.push_back(One.at(1));
		}
		Window.at("view_mode") = std::move(Modes);
		Window.at("views") = std::move(Views);
	}

	FJson WrittenJson(const std::string& Written, FJson Empty)
	{
		constexpr size_t Most = size_t{64} << 10U; // it is written by hand; read, it takes many times its length
		std::string Json;
		if (Written.empty())
		{
			return Empty;
		}
		// fuzzed: PyValue (the JSON is what PythonToJson wrote, no deeper than its reader allows)
		return Written.size() <= Most && Core::PythonToJson(Written, Json) ? FJson::parse(Json) : FJson(nullptr);
	}

	namespace
	{
		// A text between quotes as the server and the client both read one: a backslash makes the sign after it one of the text.
		std::string QuotedForPython(const std::string& Text)
		{
			std::string Out = "'";
			for (const char Letter : Text)
			{
				if (Letter == '\'' || Letter == '\\')
				{
					Out += '\\';
				}
				Out += Letter;
			}
			return Out + "'";
		}

		// Plain values written as Python: what WrittenJson reads as the same again.
		std::string PythonOf(const FJson& Value)
		{
			if (Value.is_string())
			{
				return QuotedForPython(Value.get<std::string>());
			}
			if (Value.is_boolean())
			{
				return Value.get<bool>() ? "True" : "False";
			}
			if (Value.is_null())
			{
				return "None";
			}
			if (!Value.is_structured())
			{
				return Value.dump(); // a number
			}
			std::string Out;
			for (const auto& [Key, One] : Value.items())
			{
				Out += (Out.empty() ? "" : ", ") + (Value.is_object() ? QuotedForPython(Key) + ": " : std::string()) + PythonOf(One);
			}
			return Value.is_object() ? "{" + Out + "}" : "[" + Out + "]";
		}
	} // namespace

	std::string ContextSaid(const FWindowLook& Look, const std::string& Written)
	{
		const FJson Shipped = WrittenJson(Written, FJson::object());
		if (!Shipped.is_object())
		{
			return Written;
		}
		FJson Said = Shipped;
		for (const std::string& Name : Look.FiltersOn)
		{
			const std::string Key = "search_default_" + Name;
			Said[std::string_view(Key)] = 1;
		}
		for (const std::string& Name : Look.FiltersOff)
		{
			Said.erase("search_default_" + Name);
		}
		const std::string Out = Said == Shipped ? Written : PythonOf(Said);
		return WrittenJson(Out, FJson::object()) == Said ? Out : Written; // one that became too long to be read stays as it was
	}

} // namespace Strata::Server

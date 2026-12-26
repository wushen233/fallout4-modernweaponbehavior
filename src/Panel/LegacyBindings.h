#pragma once

#include <toml.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <map>

namespace Panel::Legacy
{
    using Chord = std::pair<int, int>;
    using Bindings = std::map<std::string, Chord, std::less<>>;

    inline int KeyCode(std::string_view Key)
    {
        if (Key.size() == 1 && ((Key.front() >= 'A' && Key.front() <= 'Z') || (Key.front() >= '0' && Key.front() <= '9')))
            return Key.front();
        if (Key.starts_with('F'))
        {
            int Number{};
            const auto End = Key.data() + Key.size();
            const auto Parsed = std::from_chars(Key.data() + 1, End, Number);
            if (Parsed.ptr == End && Number >= 1 && Number <= 24) return 111 + Number;
        }
        static const std::map<std::string_view, int> Codes{
            { "BACKSPACE", 8 }, { "TAB", 9 }, { "ENTER", 13 }, { "CAPSLOCK", 20 }, { "SPACE", 32 }, { "PAGEUP", 33 },
            { "PAGEDOWN", 34 }, { "END", 35 }, { "HOME", 36 }, { "LEFT", 37 }, { "UP", 38 }, { "RIGHT", 39 }, { "DOWN", 40 },
            { "INSERT", 45 }, { "DELETE", 46 }, { "MOUSE1", 256 }, { "MOUSE2", 257 }, { "MOUSE3", 258 },
            { "MOUSE4", 259 }, { "MOUSE5", 260 }, { "PADUP", 266 }, { "PADDOWN", 267 }, { "PADLEFT", 268 }, { "PADRIGHT", 269 },
            { "PADSTART", 270 }, { "PADBACK", 271 }, { "PADLS", 272 }, { "PADRS", 273 }, { "PADLB", 274 }, { "PADRB", 275 },
            { "PADA", 276 }, { "PADB", 277 }, { "PADX", 278 }, { "PADY", 279 }, { "PADLT", 280 }, { "PADRT", 281 }
        };
        const auto Found = Codes.find(Key);
        return Found == Codes.end() ? 0 : Found->second;
    }

    inline Chord Parse(std::string Value)
    {
        std::erase_if(Value, [](unsigned char C) { return std::isspace(C); });
        std::ranges::transform(Value, Value.begin(), [](unsigned char C) { return static_cast<char>(std::toupper(C)); });
        std::string_view Rest{ Value };
        int Mods{};
        for (auto Pos = Rest.find('+'); Pos != Rest.npos; Pos = Rest.find('+'))
        {
            const auto Part = Rest.substr(0, Pos);
            if (Part == "SHIFT") Mods |= 1;
            else if (Part == "CTRL" || Part == "CONTROL") Mods |= 2;
            else if (Part == "ALT") Mods |= 4;
            else if (const int Pad = KeyCode(Part); Pad >= 266 && !Mods) Mods = (Pad - 265) << 8;
            else return {};
            Rest.remove_prefix(Pos + 1);
        }
        const auto Code = KeyCode(Rest);
        if (!Code || (Code >= 266 ? (Mods & 7) : (Mods >> 8))) return {};
        return { Code, Mods };
    }

    inline Bindings Read(std::istream& Input)
    {
        Bindings Result;
        const auto Config = toml::parse(Input, "DearModdingUI.toml");
        for (const auto Section : { "Hotkeys", "GamepadHotkeys" })
        {
            if (!Config.contains(Section) || !Config.at(Section).is_table()) continue;
            for (const auto& [ID, Value] : Config.at(Section).as_table())
            {
                if (!ID.starts_with("mwb.") || !Value.is_string()) continue;
                if (const auto Binding = Parse(Value.as_string()); Binding.first)
                    Result.try_emplace(ID, Binding);
            }
        }
        return Result;
    }
}

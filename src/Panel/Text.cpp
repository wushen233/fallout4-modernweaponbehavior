/*
    This file is part of Modern Weapon Behavior.
    Modern Weapon Behavior is free software: you can redistribute it
    and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of
    the License, or (at your option) any later version.
    Modern Weapon Behavior is distributed in the hope that it will
    be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
    See the GNU General Public License for more details.
    You should have received a copy of the GNU General Public License
    along with Modern Weapon Behavior. If not, see <https://www.gnu.org/licenses/>.
*/

#include "Text.h"
#include "Fusion.h"

#include <DearModdingUI/Client.h>

#include <chrono>
#include <deque>
#include <map>

namespace
{
    constexpr auto KeyPrefix = "$MWB_"sv;
    constexpr auto ProbeKey = "$MWB_Language"sv;

    struct Entry
    {
        std::string Value;
        bool        Final = false;
    };

    std::mutex                                Lock;
    std::map<std::string, Entry, std::less<>> Cache;
    std::deque<std::string>                   Registrations;
    std::atomic_bool                          Known{ false };

    [[nodiscard]] std::string FullKey(std::string_view Key)
    {
        std::string Result{ KeyPrefix };
        Result += Key;

        return Result;
    }
}

namespace Panel
{
    const std::string& Tr(std::string_view Key, std::string_view English)
    {
        if (Fusion::Active)
            return Fusion::Lookup(Key, English);

        const std::scoped_lock Guard{ Lock };

        auto Found = Cache.find(Key);

        if (Found == Cache.end())
            Found = Cache.emplace(std::string{ Key }, Entry{ std::string{ English }, false }).first;

        auto& Item = Found->second;

        if (!Item.Final)
        {
            DMUI_Result Result{};
            auto        Translated = dmui::Client::ResolveText(ClientID, FullKey(Key), &Result);

            if (Result != DMUI_RESULT_HOST_NOT_READY)
            {
                Item.Final = true;
                Known = true;

                if (Translated && !Translated->empty())
                    Item.Value = std::move(*Translated);
            }
        }

        return Item.Value;
    }

    const std::string& Tr(const Text& Which)
    {
        return Tr(Which.Key, Which.English);
    }

    const char* Registered(std::string_view Key, std::string_view English, bool HostTranslates)
    {
        const std::scoped_lock Guard{ Lock };

        return Registrations.emplace_back(HostTranslates ? FullKey(Key) : std::string{ English }).c_str();
    }

    std::uint32_t LanguageRevision()
    {
        using Clock = std::chrono::steady_clock;
        static Clock::time_point NextProbe{};
        static std::optional<std::string> Last;
        static std::uint32_t Revision = 0;

        // DMUI exposes translated strings but no language generation counter.
        const std::scoped_lock Guard{ Lock };
        const auto Now = Clock::now();
        if (Now < NextProbe)
            return Revision;

        NextProbe = Now + std::chrono::milliseconds{ 500 };
        DMUI_Result Result{};
        auto Current = dmui::Client::ResolveText(ClientID, "$MWB_Page_Reload", &Result);
        if (Result != DMUI_RESULT_HOST_NOT_READY && Current != Last)
        {
            Last = std::move(Current);
            for (auto& [Key, Item] : Cache)
                Item.Final = false;
            ++Revision;
        }
        return Revision;
    }

    bool LanguageKnown()
    {
        if (Known)
            return true;

        DMUI_Result Result{};
        (void)dmui::Client::ResolveText(ClientID, ProbeKey, &Result);

        if (Result == DMUI_RESULT_HOST_NOT_READY)
            return false;

        Known = true;

        return true;
    }

    std::string Fill(std::string_view Template, std::initializer_list<std::string_view> Values)
    {
        std::string Result;
        Result.reserve(Template.size());

        auto Next = Values.begin();

        for (std::size_t Position = 0; Position < Template.size(); ++Position)
        {
            if (Template[Position] == '{' && Position + 1 < Template.size() && Template[Position + 1] == '}' && Next != Values.end())
            {
                Result += *Next++;
                ++Position;
                continue;
            }

            Result += Template[Position];
        }

        return Result;
    }
}

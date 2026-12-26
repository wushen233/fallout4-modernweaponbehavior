#include "Fusion.h"
#include <fusionui/Keybindings.h>
#include <Windows.h>
#include <Xinput.h>
#include <delayimp.h>
#include <shellapi.h>
#include <set>

extern "C" IMAGE_DOS_HEADER __ImageBase;

// Use Fusion's own translator and lock. Its inline headers target a different CommonLibF4.
namespace fusionframework::translations
{
    void Load(std::string_view Table, std::string_view Language);
    std::string Text(std::string_view Key, std::string_view English);
}

namespace Panel::Fusion
{
    namespace
    {
        using GenerationFn = std::uint32_t (*)();
        GenerationFn Generation{};
        std::atomic_bool Loaded{};
    }

    bool Compatible()
    {
        const auto Module = GetModuleHandleW(L"FusionFramework.dll");
        if (!Module) return false;
        Generation = reinterpret_cast<GenerationFn>(GetProcAddress(Module, "FusionFramework_TranslationsGeneration"));
        if (!Generation) return false;

        // Validate our complete delay import table before registering anything with an older host.
        const auto Base = reinterpret_cast<const std::byte*>(&__ImageBase);
        const auto Headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(Base + __ImageBase.e_lfanew);
        const auto& Dir = Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
        if (!Dir.VirtualAddress) return false;
        for (auto D = reinterpret_cast<const ImgDelayDescr*>(Base + Dir.VirtualAddress); D->rvaDLLName; ++D)
        {
            if (_stricmp(reinterpret_cast<const char*>(Base + D->rvaDLLName), "FusionFramework.dll")) continue;
            for (auto T = reinterpret_cast<const IMAGE_THUNK_DATA*>(Base + D->rvaINT); T->u1.AddressOfData; ++T)
            {
                if (IMAGE_SNAP_BY_ORDINAL(T->u1.Ordinal)) return false;
                const auto Name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(Base + T->u1.AddressOfData)->Name;
                if (!GetProcAddress(Module, Name))
                {
                    REX::WARN("Fusion settings: missing export {}", Name);
                    return false;
                }
            }
            return true;
        }
        return false;
    }

    bool Held(int Code)
    {
        if (Code < 256) return (GetAsyncKeyState(Code) & 0x8000) != 0;
        if (Code < 266)
        {
            constexpr int Mouse[]{ VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2 };
            return Code < 261 && (GetAsyncKeyState(Mouse[Code - 256]) & 0x8000) != 0;
        }
        XINPUT_STATE State{};
        const auto Mask = fusionui::keys::GamepadButtonCode(Code) & 0xffffu;
        for (DWORD Pad = 0; Pad < XUSER_MAX_COUNT; ++Pad)
        {
            if (XInputGetState(Pad, &State) != ERROR_SUCCESS) continue;
            const auto& Buttons = State.Gamepad;
            if (Mask == 9) return Buttons.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
            if (Mask == 10) return Buttons.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
            return (Buttons.wButtons & Mask) != 0;
        }
        return false;
    }

    void OpenExternal(const std::filesystem::path& Target)
    {
        ShellExecuteW(nullptr, L"open", Target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    void LoadTranslations()
    {
        if (!Active) return;
        fusionframework::translations::Load("MWBSettings", {});
        Loaded = true;
        Update();
    }

    bool RefreshLanguage()
    {
        if (!Loaded) return false;
        static std::atomic_uint32_t Last{ UINT32_MAX };
        const auto Revision = Generation();
        if (Last.exchange(Revision) == Revision) return false;
        REX::INFO("Fusion settings: language generation {}", Revision);
        return true;
    }

    const std::string& Lookup(std::string_view Key, std::string_view English)
    {
        static std::mutex Lock;
        static std::set<std::string, std::less<>> Strings;
        auto Value = Loaded ? fusionframework::translations::Text(std::format("$MWBSettings_{}", Key), English) : std::string{ English };
        const std::scoped_lock Guard{ Lock };
        return *Strings.insert(std::move(Value)).first;
    }
}

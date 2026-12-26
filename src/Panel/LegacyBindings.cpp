#include "Fusion.h"
#include "LegacyBindings.h"

namespace
{
    using namespace Panel::Legacy;

    Bindings ReadLegacy()
    {
        Bindings Result;
        constexpr auto File = "Data/F4SE/Plugins/DearModdingUI.toml";
        std::ifstream Input(File);
        if (!Input) return Result;
        try
        {
            Result = Read(Input);
        }
        catch (const std::exception& Error)
        {
            REX::WARN("Fusion settings: cannot read DMUI hotkeys: {}", Error.what());
        }
        REX::INFO("Fusion settings: {} legacy binding defaults, saved Fusion bindings take precedence", Result.size());
        return Result;
    }
}

std::pair<int, int> Panel::Fusion::InitialBinding(std::string_view ID)
{
    static const auto Defaults = ReadLegacy();
    const auto Found = Defaults.find(ID);
    return Found == Defaults.end() ? Chord{} : Found->second;
}

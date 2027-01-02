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

#include "Papyrus.h"
#include "Core/EquippedWeapon.h"
#include "Core/OModSwitch.h"
#include "HUD/AmmoCheckDisplay.h"
#include "Reload/ExtraRounds.h"
#include "Weapon/WeaponMode.h"
#include "Weapon/WeaponGraphEvent.h"
#include "Config/WeaponConfig.h"
#include "Weapon/LowerWeapon.h"
#include "Settings/Settings.h"

#include <variant>

namespace
{
    constexpr std::string_view ScriptName = "MWB";

    using GlobalFunctionSelf = std::monostate;

    bool Send(std::string_view Event)
    {
        const auto Player = RE::PlayerCharacter::GetSingleton();
        const bool Accepted = Player && Player->NotifyAnimationGraphImpl(RE::BSFixedString{ Event });

        if (Settings::VerboseLog())
            REX::INFO("Papyrus: {} {}", Event, Accepted ? "accepted" : "refused");

        return Accepted;
    }

    bool InspectNative(GlobalFunctionSelf)
    {
        return Papyrus::Inspect();
    }

    bool AmmoCheckNative(GlobalFunctionSelf)
    {
        return Papyrus::AmmoCheck();
    }

    bool SpecialAttack(GlobalFunctionSelf)
    {
        return Send("MWB_SpecialAttack");
    }

    bool StopArmAnimation(GlobalFunctionSelf)
    {
        return Send("MWB_ArmStop");
    }

    bool SwitchWeaponModeNative(GlobalFunctionSelf)
    {
        return Papyrus::SwitchWeaponMode();
    }

    bool SwitchMuzzleOMod(GlobalFunctionSelf)
    {
        return OModSwitch::CycleEquippedOMod(WeaponConfig::OModCategory::Muzzle);
    }

    bool SwitchSightOMod(GlobalFunctionSelf)
    {
        return OModSwitch::CycleEquippedOMod(WeaponConfig::OModCategory::Sight);
    }

    bool SwitchAmmunitionOMod(GlobalFunctionSelf)
    {
        REX::INFO("Papyrus: SwitchAmmunitionOMod invoked");
        return OModSwitch::CycleEquippedOMod(WeaponConfig::OModCategory::Ammunition);
    }

    bool SwitchUnderbarrelOMod(GlobalFunctionSelf)
    {
        return OModSwitch::CycleEquippedOMod(WeaponConfig::OModCategory::Underbarrel);
    }

    bool SwitchOModGroup(GlobalFunctionSelf, RE::BSFixedString a_keyID)
    {
        if (Settings::VerboseLog())
            REX::INFO("Papyrus: SwitchOModGroup received keyID '{}'", a_keyID.c_str());
        const auto weapon = Core::GetEquippedWeapon(RE::PlayerCharacter::GetSingleton());
        const auto Mode = weapon ? WeaponConfig::MatchWeaponMode(weapon->Base, weapon->Instance) : std::nullopt;
        if (Mode && !a_keyID.empty() && Mode->KeyID == a_keyID.c_str())
        {
            if (Settings::VerboseLog())
                REX::INFO("Papyrus: keyID '{}' routed to the fire-mode rule", a_keyID.c_str());
            return Papyrus::SwitchWeaponMode();
        }
        return OModSwitch::CycleEquippedOMod(a_keyID.c_str());
    }

    bool ToggleLowerWeaponNative(GlobalFunctionSelf)
    {
        return Papyrus::ToggleLowerWeapon();
    }

    void LoadRounds(GlobalFunctionSelf, std::int32_t Rounds)
    {
        if (Rounds > 0)
            ExtraRounds::Load(static_cast<std::uint32_t>(Rounds));
    }

    void NotifyWeaponGraph(GlobalFunctionSelf, RE::BSFixedString Event)
    {
        if (!Event.empty())
            WeaponGraphEvent::Send(Event);
    }

    void SetLoadedRounds(GlobalFunctionSelf, std::int32_t Rounds)
    {
        if (Rounds >= 0)
            ExtraRounds::Set(static_cast<std::uint32_t>(Rounds));
    }
}

namespace Papyrus
{
    void Register()
    {
        const auto PapyrusInterface = F4SE::GetPapyrusInterface();

        if (!PapyrusInterface)
        {
            REX::WARN("No F4SE Papyrus interface: MWB and MWBOModSwitch native functions will not be available");
            return;
        }

        PapyrusInterface->Register([](RE::BSScript::IVirtualMachine* VM)
        {
            if (!VM)
                return false;

            VM->BindNativeMethod(ScriptName, "Inspect", InspectNative);
            VM->BindNativeMethod(ScriptName, "AmmoCheck", AmmoCheckNative);
            VM->BindNativeMethod(ScriptName, "SpecialAttack", SpecialAttack);
            VM->BindNativeMethod(ScriptName, "StopArmAnimation", StopArmAnimation);
            VM->BindNativeMethod(ScriptName, "SwitchWeaponMode", SwitchWeaponModeNative);
            VM->BindNativeMethod(ScriptName, "SwitchFireMode", SwitchWeaponModeNative);
            VM->BindNativeMethod(ScriptName, "NotifyWeaponGraph", NotifyWeaponGraph, true);
            VM->BindNativeMethod(ScriptName, "SwitchMuzzleOMod", SwitchMuzzleOMod);
            VM->BindNativeMethod(ScriptName, "SwitchSightOMod", SwitchSightOMod);
            VM->BindNativeMethod(ScriptName, "SwitchAmmunitionOMod", SwitchAmmunitionOMod);
            VM->BindNativeMethod(ScriptName, "SwitchUnderbarrelOMod", SwitchUnderbarrelOMod);
            VM->BindNativeMethod(ScriptName, "SwitchOModGroup", SwitchOModGroup);
            if (!OModSwitch::RegisterPapyrusFunctions(VM))
                return false;
            VM->BindNativeMethod(ScriptName, "ToggleLowerWeapon", ToggleLowerWeaponNative);
            VM->BindNativeMethod(ScriptName, "LoadRounds", LoadRounds, true);
            VM->BindNativeMethod(ScriptName, "SetLoadedRounds", SetLoadedRounds, true);
            REX::INFO("Papyrus functions registered on \"{}\"", ScriptName);

            return true;
        });
    }

    bool Inspect()
    {
        return Send("MWB_Inspect");
    }

    bool AmmoCheck()
    {
        if (const auto Shown = AmmoCheckDisplay::ShowWithoutAnimation())
            return *Shown;

        return Send("MWB_AmmoCheck");
    }

    bool SwitchWeaponMode()
    {
        if (const auto Switched = WeaponMode::SwitchWithoutAnimation())
            return *Switched;

        return Send("MWB_SwitchWeaponModeStart") || WeaponMode::SwitchWithoutTheState();
    }

    bool ToggleLowerWeapon()
    {
        return LowerWeapon::Toggle();
    }
}

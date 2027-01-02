/*
    This file is part of Modern Weapon Behavior.
    Modern Weapon Behavior is free software: you can redistribute it
    and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of
    the License, or (at your option) any later version.
    This file is additionally covered by the Modding Exception and GPL-3.0
    Linking Exception with Corresponding Source described in EXCEPTIONS.
*/

#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include <RE/Fallout.h>
#include <RE/B/BGSMod.h>

#include "Config/WeaponConfig.h"

namespace RE::BSScript
{
    class IVirtualMachine;
}

namespace OModSwitch
{
    struct AmmoSwitchOption
    {
        RE::TESAmmo* Ammo{ nullptr };
        std::string Name;
        std::string Icon;
        std::uint32_t Count{ 0 };
        std::string DamageInfo;
        bool Current{ false };
    };

    bool CycleEquippedOMod(WeaponConfig::OModCategory a_category);
    bool CycleEquippedOMod(std::string_view a_keyID);
    [[nodiscard]] std::vector<AmmoSwitchOption> GetEquippedAmmoSwitchOptions();
    bool SwitchEquippedAmmoTo(RE::TESAmmo* a_targetAmmo);
    bool SwitchEquippedAmmoFromPipboy(RE::TESAmmo* a_targetAmmo);
    void InstallPipboyAmmoMarkerSync();
    void Initialize();

    bool ConsumeEquipGraph(RE::Actor* Actor, bool Equipping);
    void TraceAmmoAfterLoad();
    void ResetPendingSwitches();
    void ResetPendingAmmoReload();
    void TickPendingAmmoReload();
    [[nodiscard]] bool AmmoReloadPending();
    [[nodiscard]] bool HasAvailableAmmoSwitchTarget(
        RE::PlayerCharacter* a_player,
        const RE::BGSObjectInstanceT<RE::TESObjectWEAP>& a_weapon);
    void OnAmmoDepleted(RE::TESObjectWEAP* a_weapon, const RE::TESObjectWEAP::InstanceData* a_instance);

    bool SetItemOMod(
        std::monostate,
        RE::TESObjectREFR* a_owner,
        RE::TESBoundObject* a_item,
        std::int32_t a_stackIndex,
        RE::BGSMod::Attachment::Mod* a_omod,
        bool a_attach);

    bool HasItemOMod(
        std::monostate,
        RE::TESObjectREFR* a_owner,
        RE::TESBoundObject* a_item,
        std::int32_t a_stackIndex,
        RE::BGSMod::Attachment::Mod* a_omod);

    std::int32_t GetEquippedStackIndex(
        std::monostate,
        RE::TESObjectREFR* a_owner,
        RE::TESBoundObject* a_item);

    bool ReplaceItemOMod(
        std::monostate,
        RE::TESObjectREFR* a_owner,
        RE::TESBoundObject* a_item,
        std::int32_t a_stackIndex,
        RE::BGSMod::Attachment::Mod* a_fromOMod,
        RE::BGSMod::Attachment::Mod* a_toOMod);

    bool RegisterPapyrusFunctions(RE::BSScript::IVirtualMachine* a_vm);
}

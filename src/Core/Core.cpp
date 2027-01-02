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

#include "Core.h"
#include "Core/OModSwitch.h"
#include "Actions/FirstPerson.h"
#include "Actions/WeaponActions.h"
#include "Animation/AnimationReplacer.h"
#include "Conditions/Conditions.h"
#include "Magic/MagicAnnotations.h"
#include "Arm/ArmAnimations.h"
#include "Arm/ArmSpace.h"
#include "Behavior/NameInjection.h"
#include "Config/WeaponConfig.h"
#include "Fire/AmmoFire.h"
#include "Fire/ChargeState.h"
#include "Fire/FusionCharge.h"
#include "HUD/AmmoCheckDisplay.h"
#include "HUD/AmmoSwitchWheel.h"
#include "HUD/WeaponHUD.h"
#include "Hooks/AnimationEventHook.h"
#include "Hooks/AttackButtonHook.h"
#include "Hooks/ClipGeneratorHook.h"
#include "Hooks/GraphGenerateHook.h"
#include "Hooks/IdleStartHook.h"
#include "Hooks/InputHandler.h"
#include "Hooks/NotifyAnimationGraphHook.h"
#include "Hooks/PipboyAmmoHook.h"
#include "Hooks/QueuedEventHook.h"
#include "Hooks/SubgraphAnimationHook.h"
#include "Hooks/UpdateAnimationHook.h"
#include "Melee/HoldBlock.h"
#include "Movement/CrouchCollision.h"
#include "Movement/Lean.h"
#include "Panel/Panel.h"
#include "Panel/Fusion.h"
#include "Papyrus/Papyrus.h"
#include "Projectiles/ImpactHooks.h"
#include "Projectiles/Overpenetration.h"
#include "Projectiles/Ricochet.h"
#include "Reload/BoltChargeResync.h"
#include "Reload/BulletInChamber.h"
#include "Reload/DropUnspentAmmo.h"
#include "Reload/LoopReload.h"
#include "Reload/ManualReload.h"
#include "Reload/QuickReload.h"
#include "Reload/SightedBoltCharge.h"
#include "Reload/SightedReload.h"
#include "Reload/TacticalReload.h"
#include "Settings/Settings.h"
#include "Sprint/Slide.h"
#include "Sprint/SprintFire.h"
#include "Sprint/SprintSpeeds.h"
#include "Sprint/TacticalSprint.h"
#include "Weapon/AimAfterLoad.h"
#include "Weapon/AimDownSight.h"
#include "Weapon/EquipCut.h"
#include "Weapon/WeaponGraphWatch.h"
#include "Reload/MagazineMemory.h"
#include "Weapon/WeaponMode.h"
#include "Weapon/WeaponModePose.h"
#include "Weapon/PartSwap.h"
#include "Weapon/ScopeSway.h"
#include "Viewmodel/ViewmodelHits.h"
#include "Weapon/VanillaMovement.h"
#include "Viewmodel/ViewmodelInertia.h"
#include "Viewmodel/ViewmodelMotion.h"
#include "Viewmodel/ViewmodelWalls.h"
#include "Weapon/SlideLock.h"
#include "Weapon/WeaponGraphSights.h"
#include "Weapon/ViewmodelZoom.h"
#include "Weapon/WeaponBones.h"

#include <RE/B/BGSMod.h>
#include <RE/B/BGSKeyword.h>
#include <RE/T/TESObjectWEAP.h>

namespace
{
    constexpr std::array KnownRuntimes
    {
        REL::Version{ 1, 10, 163, 0 },
        REL::Version{ 1, 10, 980, 0 },
        REL::Version{ 1, 10, 984, 0 },
        REL::Version{ 1, 11, 137, 0 },
        REL::Version{ 1, 11, 159, 0 },
        REL::Version{ 1, 11, 169, 0 },
        REL::Version{ 1, 11, 191, 0 },
        REL::Version{ 1, 11, 221, 0 },
        REL::Version{ 1, 11, 240, 0 },
    };

    constexpr auto StandaloneWeaponPerks = L"D2WeaponPerks.dll";

    void InstallProjectileFeatures()
    {
        if (REX::W32::GetModuleHandleW(StandaloneWeaponPerks))
        {
            REX::WARN("D2WeaponPerks.dll is loaded, from an old version of Destiny 2 - Weapon Perks. It does the same as overpenetration, ricochet, instant hit and "
                      "quick reload, which stay off here. Update Destiny 2 - Weapon Perks, or delete the DLL.");
            return;
        }

        QuickReload::Initialize();

        if (!ImpactHooks::Install())
            return;

        Overpenetration::Install();
        Ricochet::Install();
    }
}

namespace Core
{
    bool HasDefaultTemplateAttachPoint(RE::TESObjectWEAP* a_weapon, RE::BGSKeyword* a_attachPoint)
    {
        if (!a_weapon || !a_attachPoint)
            return false;

        const auto* objectTemplate = a_weapon->GetObjectTemplate();
        if (!objectTemplate)
            return false;

        const auto attachPointIndex = RE::BGSKeyword::GetIndexForTypedKeyword(
            a_attachPoint, RE::KeywordType::kAttachPoint);
        for (const auto* item : objectTemplate->items)
        {
            if (!item || !item->isDefault)
                continue;

            RE::BGSMod::Container::Data data{};
            item->GetData(&data);
            if (!data.attachments)
                continue;
            for (std::uint32_t i = 0; i < data.attachmentCount; ++i)
            {
                const auto* mod = data.attachments[i].mod;
                if (mod && mod->attachPoint.keywordIndex == attachPointIndex)
                    return true;
            }
        }
        return false;
    }

    bool RuntimeSupported()
    {
        const auto GameVersion = REX::FModule::GetExecutingModule().GetFileVersion();

        if (std::ranges::find(KnownRuntimes, GameVersion) != KnownRuntimes.end())
            return true;

        REX::WARN("Game version [{}] is not one this build knows. Staying inert.", GameVersion);

        return false;
    }

    void F4SELoaded()
    {
        MagazineMemory::RegisterSave();
        Settings::Load();
        NameInjection::Install();
        Papyrus::Register();
        AmmoFire::InstallEditorIDHook();
        MagicAnnotations::InstallEditorIDHooks();
        Hooks::InstallSubgraphAnimationHook();
        Hooks::FindGraphGenerateCall();
        Overpenetration::FindCalls();
        Ricochet::FindCalls();
        PartSwap::FindCall();
        Lean::FindCall();
    }

    void PostPostLoad()
    {
        Panel::Install();
    }

    void GameDataReady()
    {
        Panel::Fusion::LoadTranslations();
        WeaponConfig::Load();
        Conditions::Initialize();
        AnimationReplacer::Install();
        Reload::Initialize();
        TacticalReload::Initialize();
        BoltChargeResync::Initialize();
        ArmAnimations::Initialize();
        WeaponActions::Initialize();
        FirstPerson::Initialize();
        EquipCut::Initialize();
        AmmoCheckDisplay::Initialize();
        AmmoSwitchWheel::Initialize();
        OModSwitch::Initialize();
        OModSwitch::InstallPipboyAmmoMarkerSync();
        PipboyAmmoHook::Initialize();
        WeaponMode::Initialize();
        PartSwap::Install();
        Hooks::InstallAnimationEventHook();
        Hooks::InstallActorAnimationEventHook();
        Hooks::InstallGraphManagerEventHook();
        Hooks::InstallNotifyAnimationGraphHook();
        Hooks::InstallQueuedEventHook();
        Hooks::InstallIdleStartHook();
        Hooks::InstallClipGeneratorHook();
        Hooks::InstallUpdateAnimationHook();
        Hooks::InstallActorUpdateAnimationHook();
        Hooks::InstallInputHandler();
        Hooks::InstallAttackButtonHook();
        AmmoFire::Install();
        InstallProjectileFeatures();
        ArmSpace::Install();
        Hooks::InstallGraphGenerateHook();
        BulletInChamber::Install();
        ManualReload::Install();
        ScopeSway::Install();
        ViewmodelZoom::Install();
        ViewmodelHits::Install();
        VanillaMovement::Install();
        HoldBlock::Install();
        SprintFire::Install();
        TacticalSprint::Install();
        Slide::Install();
        CrouchCollision::Install();
        Lean::Install();
        SprintSpeeds::Install();
        WeaponHUD::Install();
    }

    void PreLoadGame()
    {
        Hooks::ResetPendingOModHotkey();
        OModSwitch::ResetPendingSwitches();
        OModSwitch::ResetPendingAmmoReload();
        Reload::Abort("loading a save");
        WeaponGraphSights::Reset();
        Hooks::ForgetClips();
        FusionCharge::Reset();
        ChargeState::Reset();
        MagicAnnotations::Reset();
        SightedReload::Reset();
        SightedBoltCharge::Reset();
        AimDownSight::Reset();
        ArmAnimations::Reset();
        ArmSpace::Reset();
        ViewmodelInertia::Reset();
        ViewmodelWalls::Reset();
        ViewmodelHits::Reset();
        ViewmodelMotion::Reset();
        SlideLock::Reset();
        WeaponModePose::Reset();
        WeaponBones::Reset();
        WeaponMode::Reset();
        MagazineMemory::Reset();
        WeaponGraphWatch::Reset();
        BulletInChamber::Reset();
        DropUnspentAmmo::Reset();
        ScopeSway::Reset();
        HoldBlock::Reset();
        SprintFire::Reset();
        TacticalSprint::Reset();
        CrouchCollision::Reset();
        Lean::Reset();
        Slide::Reset();
        AimAfterLoad::Reset();
    }

    void PostLoadGame()
    {
        OModSwitch::TraceAmmoAfterLoad();
        ScopeSway::DisableSeeThroughScopesHoldBreath();
        AmmoCheckDisplay::EnsureOpen();
        AimAfterLoad::Arm();
    }
}

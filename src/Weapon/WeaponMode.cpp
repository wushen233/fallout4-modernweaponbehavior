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

#include "WeaponMode.h"
#include "ModePolicy.h"
#include "Core/OModSwitch.h"
#include "HUD/AmmoSwitchWheel.h"
#include "Conditions/Conditions.h"
#include "Config/WeaponConfig.h"
#include "Core/EquippedWeapon.h"
#include "Core/GunState.h"
#include "Fire/ChargeState.h"
#include "Fire/FusionCharge.h"
#include "Panel/Text.h"
#include "Papyrus/WeaponModeEvent.h"
#include "PartSwap.h"
#include "Hooks/ClipGeneratorHook.h"
#include "Reload/MagazineMemory.h"
#include "Settings/Settings.h"

namespace
{
    std::optional<RE::BSFixedString> StartEvent;
    std::optional<RE::BSFixedString> Annotation;
    std::optional<RE::BSFixedString> DoneEvent;
    std::optional<RE::BSFixedString> ExitEvent;

    std::atomic<bool> Pending{ false };
    std::atomic<bool> Requested{ false };
    std::atomic<bool> RefusedByGraph{ false };

    using Clock = std::chrono::steady_clock;

    constexpr auto LongestShot = std::chrono::milliseconds{ 3000 };
    constexpr auto LongestReload = std::chrono::milliseconds{ 10000 };
    constexpr auto Cooldown = std::chrono::milliseconds{ 1000 };

    constexpr std::int32_t BaseState = 0;
    constexpr std::int32_t GrenadeState = 32;
    constexpr std::int32_t MineState = 38;

    using InstancePointer = RE::BSTSmartPointer<RE::TBO_InstanceData>;

    struct KnownMode
    {
        InstancePointer Instance;
        WeaponConfig::WeaponModeList Modes;
        std::optional<std::size_t> Current;
    };

    struct ModeView
    {
        Core::EquippedWeapon Weapon;
        WeaponConfig::WeaponModeList Modes;
        std::optional<std::size_t> Current;
        bool Animated{ true };
        std::shared_ptr<const WeaponConfig::FireSelector> Selector;
    };

    std::mutex KnownLock;
    KnownMode Known;

    std::atomic<bool> Swapping{ false };
    std::atomic<bool> Leaving{ false };
    Clock::time_point LeavingSince{};
    std::atomic<Clock::time_point> LastSwitch{ Clock::time_point{} };

    [[nodiscard]] std::uint8_t CurrentGraph(RE::PlayerCharacter* Player)
    {
        namespace Graph = WeaponConfig::AnimationGraph;

        const bool Armored = RE::PowerArmor::ActorInPowerArmor(*Player);

        if (Player->Is3rdPersonVisible())
            return Armored ? Graph::PowerArmorThirdPerson : Graph::PlayerThirdPerson;

        return Armored ? Graph::PowerArmorFirstPerson : Graph::PlayerFirstPerson;
    }

    [[nodiscard]] std::optional<std::int32_t> ThirdPersonState(RE::PlayerCharacter* Player)
    {
        static const RE::BSFixedString DrawnStateVariable{ "RifleDrawnCurrentState" };
        std::int32_t State = -1;

        if (!Player->Is3rdPersonVisible() || !Player->GetGraphVariableImplInt(DrawnStateVariable, State))
            return std::nullopt;

        return State;
    }

    [[nodiscard]] std::optional<std::size_t> CurrentMode(RE::PlayerCharacter* Player, const Core::EquippedWeapon& Weapon, const WeaponConfig::WeaponModeList& Modes)
    {
        const std::scoped_lock Lock{ KnownLock };

        if (Known.Instance.get() == Weapon.Instance && Known.Modes == Modes)
            return Known.Current;

        std::optional<std::size_t> Current;

        for (std::size_t i = 0; i < Modes->size(); ++i)
        {
            const auto& Parts = (*Modes)[i].Parts;

            if ((!Current || Parts.size() > (*Modes)[*Current].Parts.size()) && PartSwap::HasAll(Player, Weapon.Base, Parts))
                Current = i;
        }

        Known = { .Instance = InstancePointer{ Weapon.Instance }, .Modes = Modes, .Current = Current };

        return Current;
    }

    [[nodiscard]] std::optional<ModeView> ViewModes(RE::PlayerCharacter* Player, const std::optional<Core::EquippedWeapon>& Weapon)
    {
        if (!Player || !Weapon || !Weapon->Base || !Weapon->Instance)
            return std::nullopt;

        const auto Rule = WeaponConfig::MatchWeaponMode(Weapon->Base, Weapon->Instance);

        if (!Rule || !Rule->Modes)
            return std::nullopt;

        // A receiver can already be automatic before either selector part is installed.
        const auto Current = Rule->Selector ?
            std::optional<std::size_t>{ Weapon->Instance->flags.all(RE::WEAPON_FLAGS::kAutomatic) ? 1u : 0u } :
            CurrentMode(Player, *Weapon, Rule->Modes);
        const bool Animated = (Rule->AnimatedGraphs & CurrentGraph(Player)) != 0;
        return ModeView{ .Weapon = *Weapon, .Modes = Rule->Modes, .Current = Current, .Animated = Animated, .Selector = Rule->Selector };
    }

    [[nodiscard]] std::optional<ModeView> ViewModes(RE::PlayerCharacter* Player)
    {
        auto View = ViewModes(Player, Core::GetEquippedWeapon(Player));
        if (View && View->Selector && View->Selector->LegacyAnimation && View->Animated && !Hooks::HasWeaponModeSwitchAnimation(Player))
        {
            if (!Settings::FireModeAnimationOptional())
                return std::nullopt;
            View->Animated = false;
        }
        return View;
    }

    [[nodiscard]] std::string NameOf(const ModeView& View, std::optional<std::size_t> Mode)
    {
        return Mode ? (*View.Modes)[*Mode].Name : "none"s;
    }

    using ModePolicy::Restriction;
    using ModePolicy::Action;
    using Settings::Option;

    [[nodiscard]] Restriction LimitOf(const ModeView& View)
    {
        if (!View.Selector || View.Selector->RequiresAnyOMods.empty())
            return Restriction::None;

        const auto& Weapon = View.Weapon;
        bool Restricted = false;
        if (Settings::GetToggle(Option::AmmoSemiOnly))
        {
            const auto Ammo = Weapon.Data && Weapon.Data->ammo ? Weapon.Data->ammo : Weapon.Instance->ammo;
            const auto Match = WeaponConfig::MatchAmmoSwitch(Ammo, Weapon.Base->weaponData.ammo);
            Restricted = Match && Match->Profile->Types[Match->CurrentType].SemiAutoOnly;
        }
        const bool Low = Weapon.Data && Settings::GetToggle(Option::LowAmmoSemi);
        return ModePolicy::Check(Restricted, Weapon.Data ? Weapon.Data->ammoCount : 0, Weapon.Instance->ammoCapacity,
            Low ? static_cast<std::uint32_t>(Settings::GetNumber(Option::LowAmmoRounds)) : 0,
            Low ? static_cast<std::uint32_t>(Settings::GetNumber(Option::LowAmmoPercent)) : 0);
    }

    [[nodiscard]] std::optional<std::size_t> NextMode(RE::PlayerCharacter* Player, const ModeView& View, bool FromTheFirst)
    {
        const auto Count = View.Modes->size();
        if (View.Selector && View.Current == 0 && LimitOf(View) != Restriction::None)
            return std::nullopt;
        const auto First = FromTheFirst || !View.Current ? 0 : *View.Current + 1;

        for (std::size_t i = 0; i < Count; ++i)
        {
            const auto Index = (First + i) % Count;

            if (Index != View.Current && Conditions::Holds((*View.Modes)[Index].When, *Player, View.Weapon))
                return Index;
        }

        return std::nullopt;
    }

    [[nodiscard]] std::string WhyNoMode(RE::PlayerCharacter* Player, const ModeView& View)
    {
        std::string Text = "no mode is available";

        for (std::size_t i = 0; i < View.Modes->size(); ++i)
        {
            if (i == View.Current)
                continue;

            std::vector<Conditions::Line> Lines;
            Conditions::Explain((*View.Modes)[i].When, *Player, View.Weapon, Lines);

            for (const auto& Line : Lines)
            {
                if (Line.Depth == 0 && Line.Holds == false)
                    Text += std::format("; '{}' needs {}", (*View.Modes)[i].Name, Line.Label);
            }
        }

        return Text;
    }

    [[nodiscard]] std::optional<std::string> BusyForSwap(RE::PlayerCharacter* Player)
    {
        switch (Core::GetGunState(Player))
        {
            case RE::GUN_STATE::kReloading:
                return "reloading"s;
            case RE::GUN_STATE::kThrowing:
                if (const auto State = ThirdPersonState(Player); !State || *State == GrenadeState || *State == MineState)
                    return "throwing"s;

                break;
            case RE::GUN_STATE::kFire:
            case RE::GUN_STATE::kFireSighted:
                return "firing"s;
            default:
                break;
        }

        if (Player->meleeAttackState != 0)
            return "in a melee attack"s;

        if (ChargeState::Charging())
            return "charging a shot"s;

        return std::nullopt;
    }

    void Hint(Panel::Text Text)
    {
        if (!Settings::GetToggle(Option::ModeHUD))
            return;
        F4SE::GetTaskInterface()->AddTask([Text] {
            RE::SendHUDMessage::ShowHUDMessage(Panel::Tr(Text).c_str(), nullptr, false, false);
        });
    }

    constexpr auto NotAvailable = Panel::Loc("Mode_Unavailable", "No other weapon mode is available.");
    constexpr auto BusyHint = Panel::Loc("Mode_Busy", "Weapon busy. Try switching again in a moment.");
    constexpr auto PartHint = Panel::Loc("Mode_Part", "The current receiver or barrel does not support mode switching.");
    constexpr auto SwapFailed = Panel::Loc("Mode_Failed", "Could not apply the weapon parts.");

    [[nodiscard]] Panel::Text LimitHint(Restriction Limit)
    {
        if (Limit == Restriction::Ammo)
            return Panel::Loc("Mode_Ammo", "This ammunition only supports semi-automatic fire.");
        if (Limit == Restriction::Low)
            return Panel::Loc("Mode_Low", "Low ammo. Reload to select automatic fire.");
        return NotAvailable;
    }

    struct Refusal
    {
        std::string Reason;
        bool        NoMode{ false };
        Panel::Text Message{ BusyHint };
    };

    [[nodiscard]] bool ReceiverMatches(RE::PlayerCharacter* Player, const ModeView& View)
    {
        if (!View.Selector)
            return true;

        if (View.Selector->EnergyBarrel && !Settings::GetToggle(Option::EnergySelectors))
            return false;
        if (View.Weapon.Instance->flags.any(RE::WEAPON_FLAGS::kChargingAttack, RE::WEAPON_FLAGS::kHoldInputToPower))
            return false;

        const auto& Required = View.Selector->RequiresAnyOMods;
        if (Required.empty())
            return true;

        const auto Attached = PartSwap::PartIDs(Player, View.Weapon.Base);
        return std::ranges::any_of(Required, [&](const auto* Part) {
            return std::ranges::find(Attached, Part->GetFormID()) != Attached.end();
        });
    }

    [[nodiscard]] std::optional<Refusal> WhyNot(RE::PlayerCharacter* Player, const ModeView& View)
    {
        if (Swapping)
            return Refusal{ "the parts are still being swapped" };

        if (Leaving)
            return Refusal{ "the weapon is leaving the mode" };

        if (!View.Weapon.Item || !View.Weapon.Item->item.instanceData)
            return Refusal{ std::format("the weapon {:08X} has no instance of its own", View.Weapon.Base->GetFormID()) };

        if (!ReceiverMatches(Player, View))
            return Refusal{ "the current receiver does not support this selector", false, PartHint };

        if (auto Busy = BusyForSwap(Player))
            return Refusal{ std::move(*Busy) };

        if (View.Animated && Core::GetGunState(Player) == RE::GUN_STATE::kSighted)
            return Refusal{ "aiming" };

        const auto Delay = View.Selector ? std::chrono::milliseconds{ 500 } : Cooldown;
        if (!View.Animated && Clock::now() - LastSwitch.load() < Delay)
            return Refusal{ "waiting for the weapon mode cooldown" };

        if (!NextMode(Player, View, false))
            return Refusal{ WhyNoMode(Player, View), true, LimitHint(LimitOf(View)) };

        return std::nullopt;
    }

    [[nodiscard]] bool Refused(RE::PlayerCharacter* Player, const std::optional<ModeView>& View)
    {
        const auto Why = View ? WhyNot(Player, *View) : std::optional{ Refusal{ "no weapon with \"weaponModeSwitch\" in hand" } };

        if (!Why)
            return false;

        Hint(View ? Why->Message : NotAvailable);
        REX::INFO("Weapon mode: not switched, {}", Why->Reason);

        if (Why->NoMode)
            WeaponModeEvent::SendUnavailable({ .Weapon = View->Weapon.Base, .Mode = NameOf(*View, View->Current) });

        return true;
    }

    [[nodiscard]] std::string_view DisplayMode(const std::string& Name)
    {
        if (Name == "Semi-automatic")
            return Panel::Tr("Common_SemiAutomatic", "Semi-automatic");
        if (Name == "Automatic")
            return Panel::Tr("Common_Automatic", "Automatic");
        if (Name == "Charged" || Name == "Charging")
            return Panel::Tr("Mode_Charged", "Charged");
        if (Name == "Burst")
            return Panel::Tr("Mode_Burst", "Burst");
        if (Name == "Suppressed")
            return Panel::Tr("Mode_Suppressed", "Suppressed");
        if (Name == "Standard")
            return Panel::Tr("Mode_Standard", "Standard");
        if (Name == "none")
            return Panel::Tr("Common_None", "None.");
        return Name;
    }

    void SwapParts(bool FromTheFirst, bool Forced)
    {
        const auto Player = RE::PlayerCharacter::GetSingleton();
        const auto View = ViewModes(Player);
        if (View && !ReceiverMatches(Player, *View))
        {
            REX::INFO("Weapon mode: receiver no longer matches, switch cancelled");
            return;
        }
        const auto Next = View ? NextMode(Player, *View, FromTheFirst) : std::nullopt;
        const auto Busy = Player && !Forced ? BusyForSwap(Player) : std::nullopt;

        if (!Next || Busy)
        {
            REX::INFO("Weapon mode: not switched, {}", Busy ? *Busy : View ? WhyNoMode(Player, *View) : "the weapon changed"s);
            return;
        }

        const auto& Mode = (*View->Modes)[*Next];

        std::vector<RE::BGSMod::Attachment::Mod*> Out;

        for (const auto& Other : *View->Modes)
        {
            for (const auto Part : Other.Parts)
            {
                if (std::ranges::find(Mode.Parts, Part) == Mode.Parts.end() && std::ranges::find(Out, Part) == Out.end())
                    Out.push_back(Part);
            }
        }

        const auto Data = View->Weapon.Data;
        const WeaponModeEvent::Switched Done{ .Weapon = View->Weapon.Base, .From = NameOf(*View, View->Current), .To = Mode.Name,
            .RoundsBefore = Data ? static_cast<std::int32_t>(Data->ammoCount) : 0, .CapacityBefore = View->Weapon.Instance->ammoCapacity };

        if (ChargeState::Charging())
        {
            FusionCharge::Abort(Player);
            ChargeState::Reset();
        }

        if (!PartSwap::Change(Player, Mode.Parts, Out))
        {
            if (!FromTheFirst)
                Hint(SwapFailed);
            return;
        }

        LastSwitch = Clock::now();
        MagazineMemory::Forget(Done.Weapon);

        REX::INFO("Weapon mode: weapon {:08X}, {} -> {}{}", Done.Weapon->GetFormID(), Done.From, Done.To, FromTheFirst ? " (by \"leaveWhen\")" : "");

        if (Settings::VerboseLog() && Settings::GetToggle(Option::ModeHUD))
            RE::SendHUDMessage::ShowHUDMessage(std::format("MWB: {} -> {}", DisplayMode(Done.From), DisplayMode(Done.To)).c_str(), nullptr, false, false);

        WeaponModeEvent::SendSwitched(Done);
    }

    void QueueSwap(bool FromTheFirst, bool Forced)
    {
        if (Swapping.exchange(true))
            return;

        F4SE::GetTaskInterface()->AddTask([FromTheFirst, Forced]()
        {
            SwapParts(FromTheFirst, Forced);
            Leaving = false;
            Swapping = false;
        });
    }

    [[nodiscard]] bool MustLeave(RE::PlayerCharacter* Player, const ModeView& View)
    {
        if (!View.Current)
            return false;

        const auto& LeaveWhen = (*View.Modes)[*View.Current].LeaveWhen;

        return LeaveWhen && Conditions::Holds(*LeaveWhen, *Player, View.Weapon) && NextMode(Player, View, true);
    }

    std::atomic<Clock::time_point> NextCheck{};
    std::atomic_uint64_t CheckGeneration{};

    void CheckSelector(const ModeView& View)
    {
        if (!View.Selector || View.Selector->RequiresAnyOMods.empty() || Pending || Requested ||
            Clock::now() < NextCheck.load())
            return;
        const bool Recheck = Settings::GetToggle(Option::RecheckSelector);
        if (!Recheck && (!View.Selector->EnergyBarrel || Settings::GetToggle(Option::EnergySelectors)) &&
            !Settings::GetToggle(Option::AmmoSemiOnly) && !Settings::GetToggle(Option::LowAmmoSemi))
            return;

        // Inventory writes run on the game thread. Recheck the exact instance after a wheel or workbench change.
        NextCheck = Clock::now() + std::chrono::milliseconds{ 250 };
        const auto Generation = CheckGeneration.load();
        F4SE::GetTaskInterface()->AddTask([Instance = InstancePointer{ View.Weapon.Instance }, Generation] {
            if (Generation != CheckGeneration.load() || Swapping || Leaving || Pending || Requested ||
                AmmoSwitchWheel::IsOpen() || OModSwitch::AmmoReloadPending())
                return;
            const auto UI = RE::UI::GetSingleton();
            const auto Player = RE::PlayerCharacter::GetSingleton();
            if (!UI || UI->GameIsPaused() || !Player || !Player->GetWeaponMagicDrawn() || BusyForSwap(Player))
                return;

            const auto Now = ViewModes(Player, Core::GetEquippedWeapon(Player));
            if (!Now || Now->Weapon.Instance != Instance.get() || !Now->Selector || Now->Selector->RequiresAnyOMods.empty())
                return;

            const auto Limit = LimitOf(*Now);
            const bool Enabled = !Now->Selector->EnergyBarrel || Settings::GetToggle(Option::EnergySelectors);
            const bool Compatible = ReceiverMatches(Player, *Now);
            const bool Restore = Settings::GetToggle(Option::RecheckSelector) || !Enabled;
            const auto& Modes = *Now->Modes;
            const bool Installed = !Compatible && Restore && std::ranges::any_of(Modes, [&](const auto& Mode) {
                return PartSwap::HasAll(Player, Now->Weapon.Base, Mode.Parts);
            });
            const auto ActionNow = ModePolicy::Evaluate(Compatible, Restore, Installed, Now->Current == 1, Limit);
            if (ActionNow == Action::None || Swapping.exchange(true))
                return;

            NextCheck = Clock::now() + std::chrono::seconds{ 2 };
            if (ActionNow == Action::Restore)
            {
                const auto Base = Now->Weapon.Base;
                if (PartSwap::Change(Player, {}, { Modes[0].Parts.front(), Modes[1].Parts.front() }))
                {
                    MagazineMemory::Forget(Base);
                    REX::INFO("Weapon mode: restored receiver or barrel on {:08X}", Base->GetFormID());
                }
            }
            else if (Conditions::Holds(Modes[0].When, *Player, Now->Weapon))
            {
                REX::INFO("Weapon mode: selecting semi-automatic due to {}", Limit == Restriction::Ammo ? "ammo type" : "low ammo");
                SwapParts(true, false);
            }
            Swapping = false;
        });
    }

    void WatchLeave(RE::PlayerCharacter* Player)
    {
        if (Swapping)
            return;

        std::optional<Core::EquippedWeapon> Weapon;

        if (!Core::TryGetEquippedWeapon(Player, Weapon))
            return;

        const auto View = ViewModes(Player, Weapon);

        if (View)
            CheckSelector(*View);

        if (!View || !MustLeave(Player, *View))
        {
            Leaving = false;
            return;
        }

        if (!Leaving.exchange(true))
            LeavingSince = Clock::now();

        const auto Waited = Clock::now() - LeavingSince;
        const bool Reloading = Core::GetGunState(Player) == RE::GUN_STATE::kReloading;
        const bool Forced = Waited >= (Reloading ? LongestReload : LongestShot);

        if (Forced || !BusyForSwap(Player))
            QueueSwap(true, Forced);
    }
}

namespace WeaponMode
{
    void Initialize()
    {
        StartEvent.emplace("MWB_SwitchWeaponModeStart");
        Annotation.emplace("MWB_SwitchWeaponMode");
        DoneEvent.emplace("MWB_SwitchWeaponModeDone");
        ExitEvent.emplace("MWB_SwitchWeaponModeExit");
    }

    std::optional<std::size_t> Current(RE::PlayerCharacter* Player, const Core::EquippedWeapon& Weapon, const WeaponConfig::WeaponModeList& Modes)
    {
        return CurrentMode(Player, Weapon, Modes);
    }

    std::string SpecialLabel(const Core::EquippedWeapon& Weapon)
    {
        if (!Settings::GetToggle(Option::ModeHUD))
            return {};
        std::string Name;
        std::size_t Index{};
        {
            const std::unique_lock Lock{ KnownLock, std::try_to_lock };
            if (!Lock || !Known.Current || Known.Instance.get() != Weapon.Instance || !Known.Modes)
                return {};
            Index = *Known.Current;
            Name = (*Known.Modes)[Index].Name;
        }
        if (Name == "Automatic" || Name == "Semi-automatic" || Name == "AUTO" || Name == "SEMI")
            return {};
        const auto Number = std::to_string(Index + 1);
        if (Name == "mode " + Number)
            return Panel::Fill(Panel::Tr("Mode_Number", "Mode {}"), { Number });
        return std::string{ DisplayMode(Name) };
    }

    bool Refuse(const RE::BSFixedString& Event)
    {
        if (!StartEvent)
            return false;

        if ((Leaving || Swapping) && std::string_view{ Event.c_str() }.starts_with("attackStart"sv))
            return true;

        if (Event != *StartEvent)
            return false;

        const auto Player = RE::PlayerCharacter::GetSingleton();
        const auto View = ViewModes(Player);

        if (View && !View->Animated)
        {
            REX::INFO("Weapon mode: {} refused, the weapon has no clip for this camera", Event.c_str());
            return true;
        }

        return Refused(Player, View);
    }

    std::optional<bool> SwitchWithoutAnimation()
    {
        const auto Player = RE::PlayerCharacter::GetSingleton();
        const auto View = ViewModes(Player);

        if (!View || View->Animated)
            return std::nullopt;

        if (Refused(Player, View))
            return false;

        Pending = false;
        Requested = true;

        return true;
    }

    bool SwitchWithoutTheState()
    {
        if (!RefusedByGraph.exchange(false))
            return false;

        const auto Player = RE::PlayerCharacter::GetSingleton();

        if (!Player || ThirdPersonState(Player) != BaseState)
            return false;

        auto View = ViewModes(Player);

        if (View)
            View->Animated = false;

        if (Refused(Player, View))
            return false;

        Requested = true;

        return true;
    }

    void OnEventSent(const RE::BSFixedString& Event, bool Accepted)
    {
        if (!StartEvent || Event != *StartEvent)
            return;

        RefusedByGraph = !Accepted;

        if (Accepted)
            Pending = true;

        if (Settings::VerboseLog())
            REX::INFO("Weapon mode: {} {}", Event.c_str(), Accepted ? "accepted, waiting for the clip" : "refused by the graph");
    }

    void OnAnimationEvent(const RE::BSFixedString& Tag)
    {
        if (!StartEvent)
            return;

        if (Tag == *Annotation || Tag == *DoneEvent)
        {
            if (Pending.exchange(false))
            {
                Requested = true;

                if (Settings::VerboseLog())
                    REX::INFO("Weapon mode: {}, switching", Tag.c_str());
            }
        }
        else if (Tag == *ExitEvent)
        {
            if (Pending.exchange(false))
                REX::INFO("Weapon mode: not switched, the clip was cut short");
        }
    }

    void Tick(RE::PlayerCharacter* Player)
    {
        if (!Player)
            return;

        if (Requested.exchange(false))
            QueueSwap(false, false);
        else
            WatchLeave(Player);
    }

    void Reset()
    {
        ++CheckGeneration;
        NextCheck = Clock::time_point{};
        Pending = false;
        Requested = false;
        RefusedByGraph = false;
        Leaving = false;
        Swapping = false;

        const std::scoped_lock Lock{ KnownLock };
        Known = {};
    }
}

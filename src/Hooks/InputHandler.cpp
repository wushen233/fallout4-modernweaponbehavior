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

#include "InputHandler.h"
#include "Panel/Fusion.h"
#include "Config/WeaponConfig.h"
#include "Core/OModSwitch.h"
#include "HUD/AmmoSwitchWheel.h"
#include "Melee/HoldBlock.h"
#include "Reload/LoopReload.h"
#include "Reload/SightedReload.h"
#include "Settings/Settings.h"
#include "Weapon/EquipCut.h"
#include "Weapon/ScopeSway.h"

#include <RE/U/UI.h>
#include <RE/B/BSInputEventUser.h>
#include <RE/M/MenuControls.h>
#include <RE/T/ThumbstickEvent.h>

#include <chrono>
#include <mutex>

namespace
{
    struct PendingAmmoHotkey
    {
        std::uint64_t Generation{ 0 };
        std::chrono::steady_clock::time_point PressedAt;
        bool WheelAttempted{ false };
        bool WheelOpened{ false };
        bool IgnoreRelease{ false };
        bool KeepWheelOpenOnRelease{ false };
    };

    std::mutex PendingAmmoSwitchLock;
    std::optional<PendingAmmoHotkey> PendingAmmoSwitch;
    std::uint64_t PendingAmmoSwitchGeneration{ 0 };
    constexpr auto AmmoWheelHoldThreshold = std::chrono::milliseconds(350);

    void HandleAmmoSwitchHotkey(bool Pressed)
    {
        if (Pressed)
        {
            const bool wheelAlreadyOpen = AmmoSwitchWheel::IsOpen();
            bool cancelStaleWheel = false;
            {
                const std::scoped_lock lock{ PendingAmmoSwitchLock };
                if (PendingAmmoSwitch)
                {
                    // If the release edge was lost while the wheel was open,
                    // use the next press to close it safely instead of
                    // reusing stale pending state and confirming twice.
                    if (wheelAlreadyOpen)
                    {
                        PendingAmmoSwitch->WheelAttempted = true;
                        PendingAmmoSwitch->WheelOpened = false;
                        PendingAmmoSwitch->IgnoreRelease = true;
                        cancelStaleWheel = true;
                    }
                    else
                        return;
                }
                else
                {
                    PendingAmmoSwitch = PendingAmmoHotkey{ ++PendingAmmoSwitchGeneration, std::chrono::steady_clock::now(), false, false, false,
                        Settings::AmmoSwitchWheelToggleMode() };
                    if (wheelAlreadyOpen)
                    {
                        PendingAmmoSwitch->WheelAttempted = true;
                        PendingAmmoSwitch->IgnoreRelease = true;
                        cancelStaleWheel = true;
                    }
                }
            }
            if (cancelStaleWheel)
                AmmoSwitchWheel::Cancel();
            return;
        }

        std::optional<PendingAmmoHotkey> completed;
        {
            const std::scoped_lock lock{ PendingAmmoSwitchLock };
            if (!PendingAmmoSwitch)
                return;

            completed = *PendingAmmoSwitch;
            PendingAmmoSwitch.reset();
        }

        if (completed->IgnoreRelease)
            return;

        const bool wheelWasOpened = completed->WheelOpened || AmmoSwitchWheel::IsOpen();
        if (wheelWasOpened)
        {
            if (completed->KeepWheelOpenOnRelease)
            {
                REX::INFO("Ammo switch wheel: hold released; keeping wheel open");
                return;
            }
            if (!AmmoSwitchWheel::Confirm())
                AmmoSwitchWheel::Cancel();
        }
        else
            OModSwitch::CycleEquippedOMod(WeaponConfig::OModCategory::Ammunition);
        REX::INFO("Ammo switch wheel: hotkey release handled through {}", Panel::Fusion::Active ? "Fusion" : "Dear Modding UI");
    }

    class StopRequestHandler :
        public RE::PlayerInputHandler
    {
    public:
        explicit StopRequestHandler(RE::PlayerControlsData& Data) :
            PlayerInputHandler(Data)
        {
        }

        bool ShouldHandleEvent(const RE::InputEvent* Event) override
        {
            if (!Event)
                return false;
            return *Event->eventType == RE::INPUT_EVENT_TYPE::kButton ||
                (AmmoSwitchWheel::IsOpen() && *Event->eventType == RE::INPUT_EVENT_TYPE::kThumbstick);
        }

        void PerFrameUpdate() override
        {
            Panel::Fusion::Update();
            AmmoSwitchWheel::TickFusion();
            std::optional<PendingAmmoHotkey> pending;
            bool shouldAttemptWheel = false;
            {
                const std::scoped_lock lock{ PendingAmmoSwitchLock };
                if (!PendingAmmoSwitch)
                    return;
                pending = PendingAmmoSwitch;
                if (!pending->IgnoreRelease && !pending->WheelAttempted &&
                    std::chrono::steady_clock::now() - pending->PressedAt >= AmmoWheelHoldThreshold)
                {
                    PendingAmmoSwitch->WheelAttempted = true;
                    PendingAmmoSwitch->WheelOpened = true;
                    pending = PendingAmmoSwitch;
                    shouldAttemptWheel = true;
                }
            }

            const auto ui = RE::UI::GetSingleton();
            if (ui && ui->GameIsPaused())
            {
                {
                    const std::scoped_lock lock{ PendingAmmoSwitchLock };
                    if (PendingAmmoSwitch && PendingAmmoSwitch->Generation == pending->Generation)
                        PendingAmmoSwitch.reset();
                }
                AmmoSwitchWheel::Cancel();
                return;
            }

            if (!shouldAttemptWheel)
                return;

            if (!AmmoSwitchWheel::Open())
            {
                const std::scoped_lock lock{ PendingAmmoSwitchLock };
                if (PendingAmmoSwitch && PendingAmmoSwitch->Generation == pending->Generation)
                    PendingAmmoSwitch->WheelOpened = false;
            }
        }

        void OnThumbstickEvent(const RE::ThumbstickEvent* Event) override
        {
            if (!Event || Event->idCode != RE::ThumbstickEvent::kRight || !AmmoSwitchWheel::IsOpen())
                return;
            AmmoSwitchWheel::SetStickDirection(Event->xValue, Event->yValue);
        }

        void OnButtonEvent(const RE::ButtonEvent* Event) override
        {
            if (!Event)
                return;

            Panel::Fusion::OnButton(*Event);
            EquipCut::OnButton(*Event);

            const auto& UserEvent = Event->QUserEvent();

            if (UserEvent == "SecondaryAttack"sv)
            {
                SightedReload::SetAimButton(Event->value != 0.0f);
                HoldBlock::SetBlockButton(Event->value != 0.0f);
            }

            ScopeSway::OnButton(*Event);

            if (!Event->QJustPressed())
                return;

            if (UserEvent == "PrimaryAttack"sv || UserEvent == "ReadyWeapon"sv)
                Reload::RequestStop();
        }
    };

    class AmmoSwitchMenuInputHandler :
        public RE::BSInputEventUser
    {
    public:
        bool ShouldHandleEvent(const RE::InputEvent* Event) override
        {
            return !AmmoSwitchWheel::UsingFusion() && AmmoSwitchWheel::IsOpen() && Event &&
                *Event->eventType == RE::INPUT_EVENT_TYPE::kButton;
        }

        void OnButtonEvent(const RE::ButtonEvent* Event) override
        {
            if (!Event)
                return;

            if (Event->QJustPressed() && Event->device.get() == RE::INPUT_DEVICE::kMouse)
            {
                if (Event->QIDCode() == static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kWheelUp))
                {
                    AmmoSwitchWheel::MoveSelection(-1);
                    const_cast<RE::ButtonEvent*>(Event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    return;
                }
                if (Event->QIDCode() == static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kWheelDown))
                {
                    AmmoSwitchWheel::MoveSelection(1);
                    const_cast<RE::ButtonEvent*>(Event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    return;
                }
            }

            if (Event->QJustPressed() && Event->device.get() == RE::INPUT_DEVICE::kKeyboard &&
                Event->QIDCode() == static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kSpace))
            {
                AmmoSwitchWheel::RequestConfirm();
                const_cast<RE::ButtonEvent*>(Event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                return;
            }

            if (Event->QJustPressed() && Event->device.get() == RE::INPUT_DEVICE::kKeyboard &&
                Event->QIDCode() == static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kTab))
            {
                {
                    const std::scoped_lock lock{ PendingAmmoSwitchLock };
                    PendingAmmoSwitch.reset();
                }
                AmmoSwitchWheel::Cancel();
                const_cast<RE::ButtonEvent*>(Event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                return;
            }
        }
    };
}

namespace Hooks
{
    void ResetPendingOModHotkey()
    {
        {
            const std::scoped_lock lock{ PendingAmmoSwitchLock };
            PendingAmmoSwitch.reset();
        }
        AmmoSwitchWheel::Cancel();
    }

    void DispatchOModHotkey(WeaponConfig::OModCategory Category, bool Pressed)
    {
        if (!Pressed)
            return;

        const auto ui = RE::UI::GetSingleton();
        if ((ui && ui->GameIsPaused()) || AmmoSwitchWheel::IsOpen())
            return;

        OModSwitch::CycleEquippedOMod(Category);
    }

    void HandleAmmoSwitchWheelHotkey(bool Pressed)
    {
        const auto ui = RE::UI::GetSingleton();
        if (Pressed && ui && ui->GameIsPaused())
            return;

        HandleAmmoSwitchHotkey(Pressed);
    }

    void InstallInputHandler()
    {
        const auto Controls = RE::PlayerControls::GetSingleton();

        if (!Controls)
        {
            REX::ERROR("PlayerControls not available; stopping a loop early is disabled.");
            return;
        }

        Controls->handlers.insert(Controls->handlers.begin(), new StopRequestHandler(Controls->data));
        REX::INFO("Input handler installed");

        if (const auto menuControls = RE::MenuControls::GetSingleton())
        {
            menuControls->handlers.insert(menuControls->handlers.begin(), new AmmoSwitchMenuInputHandler());
            REX::INFO("Ammo switch wheel: MenuControls input handler installed");
        }
        else
            REX::WARN("Ammo switch wheel: MenuControls unavailable; wheel menu input handler was not installed");
    }
}

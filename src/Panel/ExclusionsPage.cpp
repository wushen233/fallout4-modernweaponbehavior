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

#include "Common.h"
#include "Widgets.h"

#include <DearModdingUI/UI.h>

namespace
{
    using WeaponConfig::Feature;
    using WeaponConfig::FeatureState;

    std::size_t ChosenTarget{ 0 };

    [[nodiscard]] std::string TargetLabel(const RE::TESForm& Form, bool IsWeapon)
    {
        return IsWeapon ? Panel::Tr("Exclusions_ThisWeapon", "This weapon") : Panel::Fill(Panel::Tr("Exclusions_Keyword", "Keyword {}"), { Panel::FormLabel(Form) });
    }

    [[nodiscard]] bool CanToggle(FeatureState State)
    {
        return State == FeatureState::On || State == FeatureState::ExcludedByPlayer || State == FeatureState::OptionOff;
    }

    void DrawWeaponInHand(dmui::Client& Client)
    {
        (void)Panel::ui::DrawSectionHeader(Client, Panel::Tr("Common_WeaponInHand", "Weapon in hand").c_str());

        const auto Weapon = Panel::WeaponInHand();

        if (!Weapon)
        {
            Panel::DrawMuted(Client, Panel::Tr("Exclusions_NoWeapon", "Equip a weapon to see which features it uses."));
            return;
        }

        (void)Panel::ui::DrawLabeledValue(Client, Panel::FormLabel(*Weapon->Base), Panel::FormOrigin(*Weapon->Base), { .valueStyle = { .tone = dmui::TextTone::kMuted } });
        (void)Panel::ui::DrawStyledText(Client,
            Panel::Tr("Exclusions_About",
                "Exclude a feature to remove it from this weapon or from every weapon with the chosen keyword. It takes effect immediately, and you can bring it back with Restore."),
            { .tone = dmui::TextTone::kMuted, .wrapped = true });
        Panel::ui::Spacing();

        std::vector<const RE::TESForm*> Targets{ Weapon->Base };

        for (const auto Keyword : WeaponConfig::TargetKeywords(Weapon->Base, Weapon->Instance))
            Targets.push_back(Keyword);

        ChosenTarget = std::min(ChosenTarget, Targets.size() - 1);

        if (Panel::ui::BeginCombo(std::format("{}###exclude-for", Panel::Tr("Exclusions_ExcludeFor", "Exclude for")).c_str(), TargetLabel(*Targets[ChosenTarget], ChosenTarget == 0).c_str()))
        {
            for (std::size_t Index = 0; Index < Targets.size(); ++Index)
            {
                Panel::ui::PushID(static_cast<std::int32_t>(Index));

                if (Panel::ui::Selectable(TargetLabel(*Targets[Index], Index == 0).c_str(), Index == ChosenTarget))
                    ChosenTarget = Index;

                Panel::ui::PopID();
            }

            Panel::ui::EndCombo();
        }

        Panel::ui::Spacing();

        if (!Panel::ui::BeginTable("weapon-features", 4, Panel::ui::TableFlags::kRowBg | Panel::ui::TableFlags::kBordersInnerH))
            return;

        Panel::ui::TableSetupColumn(Panel::Tr("Column_Feature", "Feature").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.0f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_State", "State").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 0.7f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_From", "From").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.6f);
        Panel::ui::TableSetupColumn("", Panel::ui::TableColumnFlags::kWidthFixed, 90.0f);
        Panel::ui::TableHeadersRow();

        for (const auto& Report : WeaponConfig::Report(Weapon->Base, Weapon->Instance))
        {
            Panel::ui::PushID(static_cast<std::int32_t>(Report.Which));
            Panel::ui::TableNextRow();

            (void)Panel::ui::TableSetColumnIndex(0);
            Panel::ui::TextUnformatted(Panel::FeatureLabel(Report.Which).c_str());

            (void)Panel::ui::TableSetColumnIndex(1);
            (void)Panel::ui::DrawStyledText(Client, Panel::StateLabel(Report.State), { .tone = Panel::StateTone(Report.State) });

            (void)Panel::ui::TableSetColumnIndex(2);
            (void)Panel::ui::DrawStyledText(Client, Panel::SourceLabel(Report), { .tone = dmui::TextTone::kMuted });

            (void)Panel::ui::TableSetColumnIndex(3);

            if (CanToggle(Report.State))
            {
                if (Panel::ui::Button(std::format("{}###toggle", Report.State == FeatureState::ExcludedByPlayer ? Panel::Tr("Exclusions_Restore", "Restore") : Panel::Tr("Exclusions_Exclude", "Exclude")).c_str(), { -1.0f, 0.0f }))
                    WeaponConfig::TogglePlayerExclusion(Targets[ChosenTarget], Report.Which, Weapon->Base, Weapon->Instance);
            }

            Panel::ui::PopID();
        }

        Panel::ui::EndTable();
    }

    void DrawMine(dmui::Client& Client)
    {
        (void)Panel::ui::DrawSectionHeader(Client, Panel::Tr("Exclusions_Mine", "My exclusions").c_str());

        const auto Mine = WeaponConfig::PlayerExclusions();

        if (Mine.empty())
        {
            (void)Panel::ui::DrawStyledText(Client, Panel::Tr("Exclusions_None", "You haven't excluded anything yet."), { .tone = dmui::TextTone::kMuted, .wrapped = true });
            return;
        }

        if (!Panel::ui::BeginTable("my-exclusions", 3, Panel::ui::TableFlags::kRowBg | Panel::ui::TableFlags::kBordersInnerH))
            return;

        Panel::ui::TableSetupColumn(Panel::Tr("Exclusions_ColumnTarget", "Weapon or keyword").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.0f);
        Panel::ui::TableSetupColumn(Panel::Tr("Exclusions_ColumnFeatures", "Excluded features (click to restore one)").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 2.0f);
        Panel::ui::TableSetupColumn("", Panel::ui::TableColumnFlags::kWidthFixed, 90.0f);
        Panel::ui::TableHeadersRow();

        std::optional<std::pair<std::size_t, std::optional<Feature>>> Removal;

        for (std::size_t Index = 0; Index < Mine.size(); ++Index)
        {
            const auto& Entry = Mine[Index];

            Panel::ui::PushID(static_cast<std::int32_t>(Index));
            Panel::ui::TableNextRow();

            (void)Panel::ui::TableSetColumnIndex(0);
            const auto Label = Entry.Form ? Panel::FormLabel(*Entry.Form) : Panel::Fill(Panel::Tr("Exclusions_PluginNotLoaded", "{} (plugin not loaded)"), { std::format("0x{:06X}", Entry.LocalID) });
            Panel::ui::TextUnformatted((Entry.Keyword ? Panel::Fill(Panel::Tr("Exclusions_Keyword", "Keyword {}"), { Label }) : Label).c_str());
            (void)Panel::ui::DrawStyledText(Client, std::format("{} 0x{:06X}", Entry.Plugin, Entry.LocalID), { .tone = dmui::TextTone::kMuted });

            (void)Panel::ui::TableSetColumnIndex(1);

            for (std::size_t Position = 0; Position < Entry.Features.size(); ++Position)
            {
                const auto Which = Entry.Features[Position];

                if (Position > 0)
                    Panel::ui::SameLine();

                Panel::ui::PushID(static_cast<std::int32_t>(Which));

                if (Panel::ui::Button(std::format("{}  x", Panel::FeatureLabel(Which)).c_str()))
                    Removal = { Index, Which };

                Panel::ui::PopID();
            }

            (void)Panel::ui::TableSetColumnIndex(2);

            if (Panel::ui::Button(std::format("{}###remove-all", Panel::Tr("Exclusions_RemoveAll", "Remove all")).c_str(), { -1.0f, 0.0f }))
                Removal = { Index, std::nullopt };

            Panel::ui::PopID();
        }

        Panel::ui::EndTable();

        if (Removal)
            WeaponConfig::RemovePlayerExclusion(Removal->first, Removal->second);
    }
}

namespace Panel
{
    void DrawExclusions(dmui::Client& Client)
    {
        DrawWeaponInHand(Client);
        Panel::ui::Spacing();
        DrawMine(Client);
    }
}

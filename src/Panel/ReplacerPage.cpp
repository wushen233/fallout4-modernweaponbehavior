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

#include "Animation/AnimationReplacer.h"
#include "Common.h"
#include "Widgets.h"

#include <DearModdingUI/UI.h>

namespace
{
    constexpr float IndentStep = 18.0f;

    [[nodiscard]] std::string FilesOf(const WeaponConfig::AnimationRule& Rule)
    {
        std::string Text;

        for (const auto& Variant : Rule.Variants)
        {
            if (!Text.empty())
                Text += ", ";

            Text += Variant.File;

            if (Rule.Variants.size() > 1 && !Rule.Sequential)
                Text += " " + Panel::Fill(Panel::Tr("Replacer_Weight", "(weight {})"), { std::format("{}", Variant.Weight) });
        }

        return Text;
    }

    [[nodiscard]] std::string OptionsOf(const WeaponConfig::AnimationRule& Rule)
    {
        std::vector<std::string> Parts;

        if (Rule.Variants.size() > 1)
            Parts.emplace_back(Rule.Sequential ? Panel::Tr("Replacer_Sequential", "sequential") : Panel::Tr("Replacer_Random", "random"));

        if (Rule.PickAgainEachLoop)
            Parts.emplace_back(Panel::Tr("Replacer_PickAgain", "pick again each loop"));

        if (Rule.RecheckWhilePlaying)
            Parts.emplace_back(Panel::Tr("Replacer_Recheck", "recheck while playing"));

        if (Rule.BlendSeconds)
            Parts.push_back(Panel::Fill(Panel::Tr("Replacer_Blend", "blend {}s"), { std::format("{:g}", *Rule.BlendSeconds) }));

        if (Rule.Chance)
            Parts.push_back(Panel::Fill(Panel::Tr("Replacer_Chance", "chance {}%"), { std::format("{:g}", *Rule.Chance) }));

        if (Rule.Graphs != WeaponConfig::AnimationGraph::All)
        {
            namespace Graph = WeaponConfig::AnimationGraph;

            std::string Graphs;

            for (const auto& [Bit, Name] : { std::pair{ Graph::PlayerFirstPerson, "1st" }, std::pair{ Graph::PlayerThirdPerson, "3rd" },
                     std::pair{ Graph::PowerArmorFirstPerson, "PA 1st" }, std::pair{ Graph::PowerArmorThirdPerson, "PA 3rd" } })
            {
                if ((Rule.Graphs & Bit) != 0)
                    Graphs += (Graphs.empty() ? "" : "/") + std::string{ Name };
            }

            Parts.push_back(Panel::Fill(Panel::Tr("Replacer_Graphs", "graphs {}"), { Graphs }));
        }

        std::string Text;

        for (const auto& Part : Parts)
            Text += (Text.empty() ? "" : ", ") + Part;

        return Text.empty() ? "-"s : Text;
    }

    void DrawStatus(dmui::Client& Client)
    {
        const auto& Rules = WeaponConfig::AnimationRules();

        (void)Panel::ui::DrawSectionHeader(Client, Panel::Tr("Page_AnimationReplacer", "Animation Replacer").c_str());

        if (!AnimationReplacer::Enabled())
        {
            Panel::DrawMuted(Client,
                Panel::Tr("Replacer_Off", "No JSON file has a valid animationReplacements rule, so the module is off (it turns on by itself when a rule is loaded)."));
            return;
        }

        (void)Panel::ui::DrawLabeledValue(Client, Panel::Tr("Replacer_Rules", "Rules"), std::format("{}", Rules.size()));
        (void)Panel::ui::DrawLabeledValue(Client, Panel::Tr("Replacer_Files", "Replacement files"), std::format("{}", AnimationReplacer::FileCount()));

        bool Replacing = !AnimationReplacer::IsPaused();

        if (Panel::ui::Checkbox(std::format("{}###replacing", Panel::Tr("Replacer_Replace", "Replace animations")).c_str(), &Replacing))
            AnimationReplacer::SetPaused(!Replacing);

        Panel::DrawMuted(Client,
            Panel::Tr("Replacer_Replace_Info",
                "Turn off to compare with the original animations. Clips already playing keep their file until they start again. "
                "This switch is not saved: the replacer is on again the next time the game starts."));
    }

    void DrawConditions(dmui::Client& Client, const AnimationReplacer::RuleCheck& Check)
    {
        if (Check.Lines.empty())
        {
            Panel::DrawMuted(Client, Panel::Tr("Replacer_NoConditions", "No conditions: the rule always passes."));
            return;
        }

        for (const auto& Line : Check.Lines)
        {
            const float Width = IndentStep * static_cast<float>(Line.Depth + 1);
            const auto  Mark = !Line.Holds ? "   "sv : *Line.Holds ? "OK "sv : "NO "sv;
            const auto  Tone = !Line.Holds ? dmui::TextTone::kMuted : *Line.Holds ? dmui::TextTone::kSuccess : dmui::TextTone::kError;

            Panel::ui::Indent(Width);
            (void)Panel::ui::DrawStyledText(Client, std::format("{} {}", Mark, Line.Label), { .tone = Tone, .wrapped = true });
            Panel::ui::Unindent(Width);
        }
    }

    void DrawWeaponRules(dmui::Client& Client)
    {
        (void)Panel::ui::DrawSectionHeader(Client, Panel::Tr("Common_WeaponInHand", "Weapon in hand").c_str());

        const auto  Weapon = Panel::WeaponInHand();
        const auto  InHand = Weapon ? *Weapon : Core::EquippedWeapon{};
        const auto  Indices = WeaponConfig::AnimationRulesFor(InHand.Base, InHand.Instance);
        const auto& Rules = WeaponConfig::AnimationRules();

        if (Weapon)
            (void)Panel::ui::DrawLabeledValue(Client, Panel::FormLabel(*Weapon->Base), Panel::FormOrigin(*Weapon->Base), { .valueStyle = { .tone = dmui::TextTone::kMuted } });
        else
            Panel::DrawMuted(Client, Panel::Tr("Replacer_NoWeaponGlobal", "No weapon in hand: only global rules (entries without a weapon, keyword or form list) can play."));

        if (Indices.empty())
        {
            Panel::DrawMuted(Client, Weapon ? Panel::Tr("Replacer_NoRule", "No rule covers this weapon.") : Panel::Tr("Replacer_NoGlobalRule", "There is no global rule."));
            return;
        }

        Panel::DrawMuted(Client,
            Panel::Tr("Replacer_OrderGlobal",
                "In the order the replacer tries them: rules for this weapon, then form lists with it, keywords, form lists with its keywords, and global rules last. "
                "For each clip, the first rule that passes plays (chance aside, and if its file is in the clip's graph)."));

        std::unordered_set<std::string> Chosen;

        for (const auto Index : Indices)
        {
            const auto& Rule = Rules[Index];
            const auto  Check = AnimationReplacer::CheckRule(Index, InHand);
            const bool  First = Check.Holds && Chosen.insert(Rule.Clip).second;
            const auto& Verdict = First ? Panel::Tr("Replacer_PlaysNow", "plays now") :
                                 Check.Holds ? Panel::Tr("Replacer_EarlierWins", "passes, but an earlier rule wins") :
                                               Panel::Tr("Replacer_DoesNotPass", "does not pass");

            Panel::ui::PushID(static_cast<std::int32_t>(Index));

            if (Panel::ui::CollapsingHeader(std::format("{}  ->  {}  [{}]###rule", Rule.Clip, FilesOf(Rule), Verdict).c_str()))
            {
                (void)Panel::ui::DrawLabeledValue(Client, Panel::Tr("Column_From", "From"), std::format("{}  ({})", Rule.Where, WeaponConfig::AnimationRuleTarget(Index)));
                (void)Panel::ui::DrawLabeledValue(Client, Panel::Tr("Replacer_Options", "Options"), OptionsOf(Rule));
                DrawConditions(Client, Check);
                Panel::ui::Spacing();
            }

            Panel::ui::PopID();
        }
    }

    void DrawRecent(dmui::Client& Client)
    {
        (void)Panel::ui::DrawSectionHeader(Client, Panel::Tr("Replacer_LastPlayed", "Last played").c_str());

        const auto Plays = AnimationReplacer::RecentPlays();

        if (Plays.empty())
        {
            Panel::DrawMuted(Client, Panel::Tr("Replacer_NoPlays", "No clip that a rule covers has started yet."));
            return;
        }

        if (!Panel::ui::BeginTable("replacer-recent", 3, Panel::ui::TableFlags::kRowBg | Panel::ui::TableFlags::kBordersInnerH))
            return;

        Panel::ui::TableSetupColumn(Panel::Tr("Column_Clip", "Clip").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.0f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_Played", "Played").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 2.2f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_When", "When").c_str(), Panel::ui::TableColumnFlags::kWidthFixed, 90.0f);
        Panel::ui::TableHeadersRow();

        for (const auto& Play : Plays)
        {
            Panel::ui::TableNextRow();

            (void)Panel::ui::TableSetColumnIndex(0);
            Panel::ui::TextUnformatted(Play.Clip.c_str());

            (void)Panel::ui::TableSetColumnIndex(1);

            if (Play.File.empty())
                Panel::DrawMuted(Client, Panel::Tr("Replacer_Original", "the original (no rule passed)"));
            else
            {
                Panel::ui::TextUnformatted(Play.File.c_str());
                Panel::DrawMuted(Client, Play.Where);
            }

            (void)Panel::ui::TableSetColumnIndex(2);
            Panel::DrawMuted(Client, Panel::Fill(Panel::Tr("Replacer_SecondsAgo", "{}s ago"), { std::format("{:.0f}", Play.SecondsAgo) }));
        }

        Panel::ui::EndTable();
    }

    void DrawAllRules(dmui::Client& Client)
    {
        const auto& Rules = WeaponConfig::AnimationRules();
        const auto& Skipped = WeaponConfig::SkippedAnimationRules();

        const auto Header = Panel::Fill(Panel::Tr("Replacer_AllRules", "All rules ({} loaded, {} skipped)"), { std::to_string(Rules.size()), std::to_string(Skipped.size()) });

        if (!Panel::ui::CollapsingHeader((Header + "###all-rules").c_str()))
            return;

        if (!Skipped.empty())
        {
            (void)Panel::ui::DrawStyledText(Client,
                Panel::Tr("Replacer_Skipped", "Skipped (the reason is in MWB.log, on the line that starts with the same text; search it on the Log page):"),
                { .tone = dmui::TextTone::kWarning, .wrapped = true });

            for (const auto& Where : Skipped)
                (void)Panel::ui::DrawBulletText(Client, Where.c_str());

            Panel::ui::Spacing();
        }

        if (Rules.empty() || !Panel::ui::BeginTable("replacer-all", 4, Panel::ui::TableFlags::kRowBg | Panel::ui::TableFlags::kBordersInnerH))
            return;

        Panel::ui::TableSetupColumn(Panel::Tr("Column_Clip", "Clip").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.0f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_Plays", "Plays").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.8f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_For", "For").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.0f);
        Panel::ui::TableSetupColumn(Panel::Tr("Column_Where", "Where").c_str(), Panel::ui::TableColumnFlags::kWidthStretch, 1.4f);
        Panel::ui::TableHeadersRow();

        Panel::ui::ListClipper Clipper;
        Clipper.Begin(static_cast<std::int32_t>(Rules.size()));

        while (Clipper.Step())
        {
            for (auto Row = Clipper.DisplayStart; Row < Clipper.DisplayEnd; ++Row)
            {
                const auto  Index = static_cast<std::size_t>(Row);
                const auto& Rule = Rules[Index];

                Panel::ui::TableNextRow();

                (void)Panel::ui::TableSetColumnIndex(0);
                Panel::ui::TextUnformatted(Rule.Clip.c_str());

                (void)Panel::ui::TableSetColumnIndex(1);
                (void)Panel::ui::DrawStyledText(Client, FilesOf(Rule), { .wrapped = true });

                (void)Panel::ui::TableSetColumnIndex(2);
                Panel::DrawMuted(Client, WeaponConfig::AnimationRuleTarget(Index));

                (void)Panel::ui::TableSetColumnIndex(3);
                Panel::DrawMuted(Client, Rule.Where);
            }
        }

        Panel::ui::EndTable();
    }
}

namespace Panel
{
    void DrawReplacer(dmui::Client& Client)
    {
        DrawStatus(Client);
        Panel::ui::Spacing();
        DrawWeaponRules(Client);
        Panel::ui::Spacing();
        DrawRecent(Client);
        Panel::ui::Spacing();
        DrawAllRules(Client);
    }
}

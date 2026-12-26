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

#include "ChangelogText.h"
#include "Common.h"
#include "Widgets.h"

#include <DearModdingUI/UI.h>

namespace Panel
{
    void DrawChangelog(dmui::Client& Client)
    {
        (void)Panel::ui::DrawSectionHeader(Client, Tr("Page_Changelog", "Changelog").c_str());

        std::string_view Current;
        bool             Open = false;
        std::int32_t     Index = 0;

        int Change = 0;
        for (const auto& Entry : ChangelogText::Entries)
        {
            if (Entry.Version != Current)
            {
                Current = Entry.Version;
                Change = 0;
                Panel::ui::PushID(Index);
                Open = Panel::ui::CollapsingHeader(std::string{ Current }.c_str(), Index == 0 ? Panel::ui::TreeNodeFlags::kDefaultOpen : Panel::ui::TreeNodeFlags::kNone);
                Panel::ui::PopID();
                ++Index;
            }

            ++Change;
            if (Open)
                (void)Panel::ui::DrawBulletText(Client, Tr(std::format("Change_{}_{}", Entry.Version, Change), Entry.Change).c_str());
        }
    }
}

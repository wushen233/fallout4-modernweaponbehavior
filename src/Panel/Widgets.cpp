#include "Widgets.h"
#include <fusionui/modern/Widgets.h>

namespace Panel::ui
{
    void DrawStyledText(dmui::Client& Client, std::string_view Text, dmui::TextStyle Style)
    {
        if (!Fusion::Active)
            return (void)dmui::DrawStyledText(Client, Text, Style);

        using enum dmui::TextTone;
        auto Color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        switch (Style.tone)
        {
        case kMuted: Color = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled); break;
        case kSuccess: Color = { 0.45f, 0.85f, 0.55f, 1 }; break;
        case kWarning: Color = { 1, 0.74f, 0.3f, 1 }; break;
        case kError: Color = { 1, 0.4f, 0.3f, 1 }; break;
        case kAccent: Color = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark); break;
        default: break;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, Color);
        if (Style.wrapped) ImGui::PushTextWrapPos(0);
        if (!Text.empty()) ImGui::TextUnformatted(Text.data(), Text.data() + Text.size());
        if (Style.wrapped) ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void DrawLabeledValue(dmui::Client& Client, std::string_view Label, std::string_view Value, dmui::LabeledValueOptions Options)
    {
        if (!Fusion::Active)
            return (void)dmui::DrawLabeledValue(Client, Label, Value, Options);
        Panel::ui::DrawStyledText(Client, Label);
        ImGui::SameLine();
        Options.valueStyle.wrapped = true;
        Panel::ui::DrawStyledText(Client, Value, Options.valueStyle);
    }

    void DrawSectionHeader(dmui::Client& Client, const char* Label)
    {
        if (!Fusion::Active) return (void)Client.DrawSectionHeader(Label);
        fusionui::modern::w::Heading(Label);
    }

    void DrawBulletText(dmui::Client& Client, const char* Text)
    {
        if (!Fusion::Active) return (void)Client.DrawBulletText(Text);
        ImGui::Bullet();
        Panel::ui::DrawStyledText(Client, Text, { .wrapped = true });
    }

    bool CollapsingHeader(const char* Label, TreeNodeFlags Flags)
    {
        if (!Fusion::Active) return dmui::ui::CollapsingHeader(Label, Flags);
        return ImGui::CollapsingHeader(Label, Flags == TreeNodeFlags::kDefaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    }

    bool Button(const char* Label, ImVec2 Size)
    {
        if (!Fusion::Active) return dmui::ui::Button(Label, { Size.x, Size.y });
        return fusionui::modern::w::Button(Label, true, Size);
    }

    bool BeginTable(const char* ID, int Columns, TableFlags Flags)
    {
        if (!Fusion::Active) return dmui::ui::BeginTable(ID, Columns, Flags);
        return ImGui::BeginTable(ID, Columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH);
    }

    void TableSetupColumn(const char* Label, TableColumnFlags Flags, float Width)
    {
        if (!Fusion::Active) return (void)dmui::ui::TableSetupColumn(Label, Flags, Width);
        ImGui::TableSetupColumn(Label, Flags == TableColumnFlags::kWidthFixed ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch, Width);
    }

    void ListClipper::Begin(int Count)
    {
        if (Fusion::Active) Modern.emplace().Begin(Count);
        else Original.emplace().Begin(Count);
    }

    bool ListClipper::Step()
    {
        if (!(Modern ? Modern->Step() : Original->Step())) return false;
        DisplayStart = Modern ? Modern->DisplayStart : Original->DisplayStart;
        DisplayEnd = Modern ? Modern->DisplayEnd : Original->DisplayEnd;
        return true;
    }
}

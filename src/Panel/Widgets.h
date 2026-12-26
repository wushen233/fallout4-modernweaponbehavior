#pragma once

#include "Fusion.h"
#include <DearModdingUI/Client.h>
#include <DearModdingUI/UI.h>
#include <imgui.h>

namespace Panel::ui
{
    using dmui::ui::TableFlags;
    using dmui::ui::TableColumnFlags;
    using dmui::ui::TreeNodeFlags;
    void DrawStyledText(dmui::Client&, std::string_view, dmui::TextStyle = {});
    void DrawLabeledValue(dmui::Client&, std::string_view, std::string_view, dmui::LabeledValueOptions = {});
    void DrawSectionHeader(dmui::Client&, const char*);
    void DrawBulletText(dmui::Client&, const char*);
    bool CollapsingHeader(const char*, TreeNodeFlags = TreeNodeFlags::kNone);
    bool Button(const char*, ImVec2 Size = {});
    bool BeginTable(const char*, int, TableFlags);
    void TableSetupColumn(const char*, TableColumnFlags, float);
    class ListClipper
    {
        std::optional<dmui::ui::ListClipper> Original;
        std::optional<ImGuiListClipper> Modern;
    public:
        int DisplayStart{}, DisplayEnd{};
        void Begin(int Count);
        bool Step();
    };
    inline void SameLine() { if (Fusion::Active) return ImGui::SameLine(); (void)dmui::ui::SameLine(); }
    inline void Spacing() { if (Fusion::Active) return ImGui::Spacing(); (void)dmui::ui::Spacing(); }
    inline void PopID() { if (Fusion::Active) return ImGui::PopID(); (void)dmui::ui::PopID(); }
    inline void EndCombo() { if (Fusion::Active) return ImGui::EndCombo(); (void)dmui::ui::EndCombo(); }
    inline void EndTable() { if (Fusion::Active) return ImGui::EndTable(); (void)dmui::ui::EndTable(); }
    inline void TableHeadersRow() { if (Fusion::Active) return ImGui::TableHeadersRow(); (void)dmui::ui::TableHeadersRow(); }
    inline void TableNextRow() { if (Fusion::Active) return ImGui::TableNextRow(); (void)dmui::ui::TableNextRow(); }
    inline void PushID(int ID) { if (Fusion::Active) return ImGui::PushID(ID); (void)dmui::ui::PushID(ID); }
    inline void TextUnformatted(const char* Text) { if (Fusion::Active) return ImGui::TextUnformatted(Text); (void)dmui::ui::TextUnformatted(Text); }
    inline void Indent(float Width) { if (Fusion::Active) return ImGui::Indent(Width); (void)dmui::ui::Indent(Width); }
    inline void Unindent(float Width) { if (Fusion::Active) return ImGui::Unindent(Width); (void)dmui::ui::Unindent(Width); }
    inline bool BeginCombo(const char* Label, const char* Preview) { if (Fusion::Active) return ImGui::BeginCombo(Label, Preview); return dmui::ui::BeginCombo(Label, Preview); }
    inline bool Selectable(const char* Label, bool Selected) { if (Fusion::Active) return ImGui::Selectable(Label, Selected); return dmui::ui::Selectable(Label, Selected); }
    inline bool Checkbox(const char* Label, bool* Checked) { if (Fusion::Active) return ImGui::Checkbox(Label, Checked); return dmui::ui::Checkbox(Label, Checked); }
    inline bool TableSetColumnIndex(int Index) { if (Fusion::Active) return ImGui::TableSetColumnIndex(Index); return dmui::ui::TableSetColumnIndex(Index); }
}

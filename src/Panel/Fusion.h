#pragma once

namespace Panel::Fusion
{
    inline std::atomic_bool Active{ false };
    bool Compatible();
    bool RefreshLanguage();
    void LoadTranslations();
    const std::string& Lookup(std::string_view Key, std::string_view English);
    std::pair<int, int> InitialBinding(std::string_view ID);
    bool Held(int Code);
    void Update();
    void OnButton(const RE::ButtonEvent& Event);
    bool Overlay(bool Show);
    void OpenExternal(const std::filesystem::path& Target);
}

#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace installer_policy {
using Version = std::array<uint32_t, 4>;
inline std::optional<Version> ParseVersion(const std::wstring& in) {
    Version v{};
    size_t i=0;
    if (in.compare(0,1,L"v")==0) ++i;
    for (size_t part=0; part<4; ++part) {
        size_t start=i;
        while (i<in.size() && in[i]>=L'0' && in[i]<=L'9') {
            if (v[part] > 6553 || v[part]*10+in[i]-L'0'>65535) return std::nullopt;
            v[part]=v[part]*10+in[i++]-L'0';
        }
        if (start==i) return std::nullopt;
        if (i==in.size() || in.substr(i)==L"-personal") {
            if (part<2) return std::nullopt;
            return v;
        }
        if (part==3 || in[i++]!=L'.') return std::nullopt;
    }
    return std::nullopt;
}
inline bool IsDowngrade(const Version& candidate, const Version& installed) {
    return candidate < installed;
}
inline bool DefaultAutostart(std::optional<bool> explicitPreference, bool osDisabled) {
    return !osDisabled && explicitPreference.value_or(true);
}
enum class StartupMode { off, run, delayed };
inline StartupMode StartupChoice(bool enabled, bool delay) {
    return !enabled ? StartupMode::off : delay ? StartupMode::delayed : StartupMode::run;
}
inline std::wstring RunCommand(const std::wstring& exe) {
    return L"\"" + exe + L"\" --autostart --minimized";
}

enum class VersionDecision { allowed, downgrade, unknown, opposite };
// Only the personal installer can roll back. Keep IsDowngrade unchanged for updaters.
inline constexpr bool AllowManualRollback = false;
inline VersionDecision CheckVersions(const Version& candidate,
                                     std::optional<Version> registered,
                                     const std::vector<std::optional<Version>>& existing,
                                     bool opposite) {
    if (opposite) return VersionDecision::opposite;
    bool downgrade = registered && IsDowngrade(candidate,*registered);
    for (const auto& v:existing) {
        if (!v) return VersionDecision::unknown;
        if (IsDowngrade(candidate,*v)) downgrade = true;
    }
    if (downgrade && !AllowManualRollback) return VersionDecision::downgrade;
    return VersionDecision::allowed;
}
enum class StartupResult { ok, task, run, disabled, marker };
template<class Backend> StartupResult ApplyStartup(Backend& backend,
        const std::wstring& exe,bool enabled,bool delayed) {
    const auto mode=StartupChoice(enabled,delayed);
    if (mode==StartupMode::delayed ? !backend.CreateDelayed(exe) : !backend.RemoveDelayed())
        return StartupResult::task;
    const std::wstring expected=mode==StartupMode::run?RunCommand(exe):L"";
    if (!backend.SetRun(expected) || backend.GetRun()!=expected) return StartupResult::run;
    if (mode==StartupMode::run && backend.Disabled() && !backend.ResetDisabled())
        return StartupResult::disabled;
    if (!backend.SaveChoice(enabled)) return StartupResult::marker;
    return StartupResult::ok;
}
}

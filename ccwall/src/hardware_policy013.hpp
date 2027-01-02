#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace hardware013 {

// Process-lifetime consent only. The owner (trusted App UI thread) validates
// the installed manifest and authenticates the user action before calling
// grant*. A scene iframe must never be allowed to invoke these methods.
// This class does not read files, persist grants, spawn a sampler or resolve IDs.
struct PreviewGrant { std::string sceneId, token; };
struct Slot {
    int monitor = -1;
    std::string device; // Stable UTF-8 Windows display device identifier, not index.
    std::string sceneId;
    bool active = false; // False when paused, occluded, sleeping, not ready, etc.
};

class AccessPolicy {
    std::optional<PreviewGrant> previewSession_;
    std::optional<PreviewGrant> previewGrant_;
    bool previewActive_ = false;
    std::map<int, Slot> slots_;
    std::map<std::string, std::string> desktopGrants_; // device -> exact scene id

    static bool validKey(const std::string& key, std::size_t min, std::size_t max) {
        if (key.size() < min || key.size() > max) return false;
        for (unsigned char c : key) {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
        }
        return true;
    }
    static bool validScene(const std::string& id) { return validKey(id, 1, 128); }
    static bool validToken(const std::string& token) { return validKey(token, 16, 128); }
    static bool validDevice(const std::string& id) {
        if (id.empty() || id.size() > 512) return false;
        for (unsigned char c : id) if (c < 0x20 || c == 0x7f) return false;
        return true;
    }
    static bool matches(const std::optional<PreviewGrant>& g, const std::string& sceneId,
                        const std::string& token) {
        return g && g->sceneId == sceneId && g->token == token;
    }
    const Slot* slot(int monitor, const std::string& sceneId) const {
        auto it = slots_.find(monitor);
        if (it == slots_.end() || it->second.sceneId != sceneId) return nullptr;
        return &it->second;
    }
    bool allowed(const Slot& s) const {
        auto it = desktopGrants_.find(s.device);
        return it != desktopGrants_.end() && it->second == s.sceneId;
    }

public:
    // Called ONLY for a current, trusted UI preview session (fresh token on
    // frame/work change). Registering a session never grants access. A same
    // scene/same token activity update does not revoke consent.
    bool setPreviewSession(const std::string& sceneId, const std::string& token, bool active) {
        if (!validScene(sceneId) || !validToken(token)) return false;
        if (!matches(previewSession_, sceneId, token)) {
            // The token identifies a frame instance, so never transfer it to a different work.
            if (previewSession_ && previewSession_->token == token) return false;
            clearPreview();
            previewSession_ = PreviewGrant{sceneId, token};
        }
        previewActive_ = active;
        return true;
    }
    // Activity and revoke messages must correlate to the current frame; stale
    // messages cannot affect a newer session even for the same scene id.
    bool setPreviewActive(const std::string& sceneId, const std::string& token, bool active) {
        if (!matches(previewSession_, sceneId, token)) return false;
        previewActive_ = active;
        return true;
    }
    bool grantPreview(const std::string& sceneId, const std::string& token, bool declared) {
        if (!matches(previewSession_, sceneId, token)) return false;
        if (!declared) {
            previewGrant_.reset();
            return false;
        }
        previewGrant_ = PreviewGrant{sceneId, token};
        return true;
    }
    bool revokePreview(const std::string& sceneId, const std::string& token) {
        if (!matches(previewGrant_, sceneId, token)) return false;
        previewGrant_.reset();
        return true;
    }
    void clearPreview() {
        previewSession_.reset();
        previewGrant_.reset();
        previewActive_ = false;
    }
    std::optional<PreviewGrant> previewGrant() const { return previewGrant_; }
    bool previewAllowed(const std::string& sceneId, const std::string& token) const {
        return matches(previewSession_, sceneId, token) && matches(previewGrant_, sceneId, token);
    }
    bool previewSubscribed(const std::string& sceneId, const std::string& token) const {
        return previewActive_ && previewAllowed(sceneId, token);
    }

    // Supply a complete snapshot of host-owned actual desktop slots. Include
    // inactive paused/deep-sleep slots with their original scene id; otherwise
    // the policy correctly treats them as removed. A number re-index on the
    // same physical display preserves consent; disconnect or scene change
    // does not. Ambiguous duplicates and malformed identity fail closed.
    void syncSlots(const std::vector<Slot>& reported) {
        std::map<int, std::size_t> monitorCounts;
        std::map<std::string, std::size_t> deviceCounts;
        for (const auto& s : reported) {
            if (s.monitor >= 0) ++monitorCounts[s.monitor];
            if (validDevice(s.device)) ++deviceCounts[s.device];
        }
        std::map<int, Slot> next;
        for (const auto& s : reported) {
            if (s.monitor < 0 || !validScene(s.sceneId) || !validDevice(s.device) ||
                monitorCounts[s.monitor] != 1 || deviceCounts[s.device] != 1) continue;
            next.emplace(s.monitor, s);
        }
        for (auto it = desktopGrants_.begin(); it != desktopGrants_.end();) {
            bool stillCurrent = false;
            for (const auto& kv : next) {
                const auto& s = kv.second;
                if (s.device == it->first && s.sceneId == it->second) {
                    stillCurrent = true;
                    break;
                }
            }
            if (!stillCurrent) it = desktopGrants_.erase(it);
            else ++it;
        }
        slots_.swap(next);
    }

    // No wildcard grants. For an "all screens" user action, the trusted App
    // must enumerate each actual slot and validate its manifest independently.
    // Prefer overloads with the expected stable device when UI has it.
    bool grantDesktop(int monitor, const std::string& expectedDevice,
                      const std::string& sceneId, bool declared) {
        const auto* s = slot(monitor, sceneId);
        if (!s || s->device != expectedDevice) return false;
        if (!declared) {
            desktopGrants_.erase(s->device);
            return false;
        }
        desktopGrants_[s->device] = s->sceneId;
        return true;
    }
    bool grantDesktop(int monitor, const std::string& sceneId, bool declared) {
        const auto* s = slot(monitor, sceneId);
        return s && grantDesktop(monitor, s->device, sceneId, declared);
    }
    bool revokeDesktop(int monitor, const std::string& expectedDevice, const std::string& sceneId) {
        const auto* s = slot(monitor, sceneId);
        return s && s->device == expectedDevice && allowed(*s) &&
               desktopGrants_.erase(s->device) != 0;
    }
    bool revokeDesktop(int monitor, const std::string& sceneId) {
        const auto* s = slot(monitor, sceneId);
        return s && revokeDesktop(monitor, s->device, sceneId);
    }
    bool desktopAllowed(int monitor, const std::string& sceneId) const {
        const auto* s = slot(monitor, sceneId);
        return s && allowed(*s);
    }
    bool desktopAllowed(int monitor, const std::string& expectedDevice, const std::string& sceneId) const {
        const auto* s = slot(monitor, sceneId);
        return s && s->device == expectedDevice && allowed(*s);
    }
    bool desktopSubscribed(int monitor, const std::string& sceneId) const {
        const auto* s = slot(monitor, sceneId);
        return s && s->active && allowed(*s);
    }
    bool desktopSubscribed(int monitor, const std::string& expectedDevice, const std::string& sceneId) const {
        const auto* s = slot(monitor, sceneId);
        return s && s->device == expectedDevice && s->active && allowed(*s);
    }

    // Same-id application/reload initiated by the user is a new authorization
    // boundary even when syncSlots cannot observe the change. Revoke the
    // target device before applying; save/import overwrite/delete revoke the
    // work on every display AND invalidate its preview session.
    void revokeDevice(const std::string& device) { desktopGrants_.erase(device); }
    void revokeScene(const std::string& sceneId) {
        for (auto it = desktopGrants_.begin(); it != desktopGrants_.end();) {
            if (it->second == sceneId) it = desktopGrants_.erase(it);
            else ++it;
        }
        if (previewSession_ && previewSession_->sceneId == sceneId) clearPreview();
    }
    void clearDesktop() { desktopGrants_.clear(); }
    bool hasAnyGrant() const { return previewGrant_.has_value() || !desktopGrants_.empty(); }
    bool needsSampling() const {
        if (previewActive_ && previewGrant_) return true;
        for (const auto& kv : slots_) if (kv.second.active && allowed(kv.second)) return true;
        return false;
    }
    void clear() {
        clearPreview();
        clearDesktop();
        slots_.clear();
    }
};

} // namespace hardware013

// Wallpaper engine: Win32 desktop attachment (WorkerW) + per-monitor mutually-exclusive dual-mode surface (libmpv Media <-> WebView2 Scene).
#pragma once
#include <windows.h>
#include "scene_health.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "json.hpp"

namespace cc {
class MpvPlayback;

struct DecodedStaticImage {
    int dstW = 0;
    int dstH = 0;
    std::vector<uint8_t> bgra;
    std::string fit;
    double brightness = 0;
    double contrast = 0;
    double saturation = 0;
    double hue = 0;
};

struct Monitor {
    int index = 0;
    HMONITOR hmon = nullptr;
    RECT rect{};
    RECT workRect{};
    bool primary = false;
    std::wstring device;
    std::wstring name;
};

// UI-thread identity snapshot; device and generation are host-only.
struct HardwareSlotInfo {
    int monitor = -1;
    std::string device;
    std::string sceneId;
    uint64_t generation = 0;
    bool ready = false;
    bool active = false;
    int targetFps = 30;
    std::optional<double> drawFps;
};

struct DesktopHost {
    HWND parent = nullptr;
    HWND defView = nullptr;
    HWND workerW = nullptr;
    HWND insertAfter = HWND_BOTTOM;
    std::string mode;
};

class Engine {
public:
    enum class Mode { Static, Media, Scene };

    Engine();
    ~Engine();
    bool Init(HINSTANCE hinst);
    void Shutdown();

    void SetPondSettingsCallback(std::function<void(const std::string&, int, int)> cb) { pondSettingsCb_ = std::move(cb); }
    void SetSceneErrorCallback(std::function<void(const std::string&)> cb) { sceneErrorCb_ = std::move(cb); }
    void SetAttachAlertCallback(std::function<void(const std::string&)> cb) { attachAlertCb_ = std::move(cb); }
    void SetReattachedCallback(std::function<void()> cb) { reattachedCb_ = std::move(cb); }

    void RefreshMonitors();
    bool ReuseDisplaySurfaces();
    std::vector<Monitor> Monitors() const { return monitors_; }
    int MonitorCount() const { return (int)monitors_.size(); }

    bool ApplyLocal(const std::string& path, bool isVideo, int monitor, std::string& err,
                    const DecodedStaticImage* predecoded = nullptr);
    static bool DecodeStaticImageToBuffer(const std::string& path, int dstW, int dstH,
                                          const std::string& fit, double brightness, double contrast,
                                          double saturation, DecodedStaticImage& out, double hue = 0.0);
    bool GetSlotSize(int monitor, int& outW, int& outH) const;
    std::string Fit() const { return fit_; }
    double Brightness() const { return brightness_; }
    double Contrast() const { return contrast_; }
    double Saturation() const { return saturation_; }
    double Hue() const { return hue_; }
    bool ApplyScene(const std::string& sceneId, const std::string& sceneDir, const std::string& entryHtml,
                    const Json& props, int monitor, std::string& err);
    void UpdateSceneProps(const Json& props, int monitor, const std::string& sceneId);
    void BroadcastSceneEvent(const Json& ev, int monitor = -1);
    // UI-thread only. No collection or subscriptions in the engine.
    std::vector<HardwareSlotInfo> HardwareSlots() const;
    bool PublishHardware(const HardwareSlotInfo& expected, const Json& ev, bool statusOnly = false);
    bool PublishAudioSpectrum(const HardwareSlotInfo& expected, const Json& ev, bool statusOnly = false);
    bool DispatchDesktopMouse(POINT pt, const std::string& type);
    bool HasActiveScene() const;
    std::string SceneEngineStatus() const;

    void StopAll();
    void ClearMonitor(int monitor);

    void SetAudio(double volume, bool muted);
    void SetPaused(bool paused);
    void SetMonitorPaused(int monitor, bool paused);
    void SetGlobalOccluded(bool occluded);
    void SetMonitorOccluded(int monitor, bool occluded);
    void SetSceneTargetFps(int fps);
    void SetSceneDeepSleep(bool enabled, int delaySec);
    bool Paused() const { return paused_; }
    void SetFit(const std::string& fit);
    void SetSpeed(double v);
    void SetColor(double brightness, double contrast, double saturation, double hue);
    void SetLastEnv(const Json& env);
    void Reattach();
    void Tick();

    Json State() const;
    Json MonitorsJson() const;
    Json Diagnostics() const;
    HWND WorkerW() const { return host_.workerW ? host_.workerW : host_.parent; }
    DWORD LastAttachError() const { return lastAttachError_; }
    static bool IsProcessElevated();

    // Internal WebView2 scene callbacks (called on UI thread).
    void OnSceneEnvReady(HRESULT hr, void* env);
    void OnSceneControllerReady(int slotIndex, uint64_t gen, HRESULT hr, void* controller);
    void OnSceneNavigationStarting(int slotIndex, uint64_t gen, uint64_t navigationId, bool localDocument);
    void OnSceneNavigationDone(int slotIndex, uint64_t gen, bool navOk, uint64_t navigationId = 0);
    void OnSceneProcessFailed(int slotIndex, uint64_t gen);
    void OnSceneWebMessage(int slotIndex, uint64_t gen, const std::string& raw);
    void OnSceneStillCaptured(int slotIndex, uint64_t gen, HRESULT hr, void* streamPtr);

private:
    struct Slot {
        Monitor mon;
        HWND hwnd = nullptr;
        // A bounded, temporary cover while a bundled scene prepares its first real frame.
        HWND scenePoster = nullptr;
        DecodedStaticImage posterImage;
        ULONGLONG sceneStartedAt = 0;
        HWND stillHwnd = nullptr; // Temporary frozen still-frame window held during deep-sleep wake (zero flash!)
        HWND attached = nullptr;
        bool hwndGpuDirty = false;
        bool hwndLayered = false;
        Mode mode = Mode::Static;
        void* mpv = nullptr;
        HBITMAP staticBmp = nullptr;
        int staticW = 0;
        int staticH = 0;
        std::string path;
        bool isVideo = false;
        bool hasMedia = false;
        bool monitorPaused = false;
        bool monitorOccluded = false;

        // Interactive WebView2 Scene state (lazy created, deep-sleep releasable with still frame).
        void* sceneCtrl = nullptr;
        void* sceneWebView = nullptr;
        bool sceneCreating = false;
        bool sceneReady = false;
        bool sceneSuspended = false;
        bool sceneDeepSleeping = false;
        bool sceneDeepSleepPending = false;
        bool sceneCapturing = false;
        bool sceneAwaitingFirstFrame = false;
        bool sceneFirstFrameReceived = false;
        ULONGLONG sceneCaptureStartedAt = 0;
        ULONGLONG sceneNavDoneAt = 0;
        int sceneCaptureFails = 0;
        ULONGLONG scenePausedSince = 0;
        ULONGLONG sceneResumeReqAt = 0;
        double sceneActualFps = 0.0;
        ULONGLONG sceneFpsAt = 0;
        // Only explicit, fresh __reportFrame windows qualify for hardware draw FPS.
        double sceneDrawFps = 0.0;
        ULONGLONG sceneDrawFpsAt = 0;
        // Hardware epoch is distinct from controller callback generation:
        // it also changes on same-document-controller navigation and pause/resume.
        uint64_t hardwareGeneration = 0;
        uint64_t hardwareNavigationId = 0;
        uint64_t hardwareSequence = 0;
        uint64_t hardwareBarrier = 0;
        uint64_t audioSequence = 0;
        uint64_t audioBarrier = 0;
        bool hardwareNavPending = true;
        bool hardwareLocalDocument = false;
        bool hardwarePaused = false;
        std::string hardwareDocumentToken;
        std::string hardwarePreviousDocumentToken;
        uint64_t sceneGen = 0;
        SceneHealth health;
        std::string sceneId;
        std::string sceneDir;
        std::string sceneEntry;
        uint64_t sceneEntryWriteTime = 0;
        uint64_t sceneEntrySize = 0;
        Json sceneProps = Json::Obj();
        std::vector<std::string> pendingSceneMsgs;
    };

    bool EnsureMpvLoaded();
    bool CreateMpv(Slot& s);
    void DestroySlotMpv(Slot& s);
    void DetachAndDestroySlotMpvAsync(Slot& s);
    bool RecreateSlotHwnd(Slot& s, bool layered);
    HWND ResolveInsertAfter() const;
    bool RenderSlotStatic(Slot& s, const DecodedStaticImage* predecoded = nullptr);
    void DestroySlotStatic(Slot& s);
    void PaintSlotStatic(HWND hwnd, HDC dc);
    void DestroySlot(Slot& s);
    void RetryScene(int slotIndex);
    void ShowScenePoster(Slot& s, const std::string& id, const std::string& dir);
    void ClearScenePoster(Slot& s);
    void DestroySlotScene(Slot& s, bool keepPoster = false);
    void EnterSlotSceneDeepSleep(int slotIndex);
    void FinishSlotSceneDeepSleep(int slotIndex);
    void WakeSlotSceneFromDeepSleep(int slotIndex);
    void RevealSlotSceneReady(int slotIndex, const char* source);
    void DestroySlotStillHwnd(Slot& s);
    void FailSlotScene(Slot& s, const std::string& reason);
    void ReleaseSceneEnvIfUnused();
    void EnsureSceneEnv();
    void StartSlotSceneWebView(int slotIndex);
    void ResizeSlotScene(Slot& s);
    void SendSlotSceneMsg(Slot& s, const Json& msg);
    void ResetHardwareSlot(Slot& s);
    bool RememberHardwareDocument(Slot& s, const Json& msg);
    bool HardwareReady(const Slot& s) const;
    bool HardwareActive(const Slot& s) const;
    HardwareSlotInfo DescribeHardwareSlot(const Slot& s, ULONGLONG now) const;
    void SyncSlotSceneState(Slot& s);
    void SetSlotSceneSuspended(Slot& s, bool suspend);

    bool AttachSlot(Slot& s);
    void ApplySlotOptions(Slot& s);
    void ApplySlotProps(Slot& s);
    MpvPlayback MediaControl(void* ctx) const;
    bool LoadSlot(Slot& s);
    bool FindDesktopHost(DesktopHost& out);
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static bool IsDesktopClass(const std::wstring& cls);

    HINSTANCE hinst_ = nullptr;
    HWND msgWnd_ = nullptr;
    DesktopHost host_{};
    DWORD lastAttachError_ = 0;
    bool uipiAlertSent_ = false;
    std::vector<Slot> slots_;
    std::vector<Monitor> monitors_;
    bool paused_ = false;
    bool globalOccluded_ = false;
    int sceneTargetFps_ = 30;
    bool sceneDeepSleepEnabled_ = true;
    int sceneDeepSleepDelaySec_ = 30;
    double volume_ = 0;
    bool muted_ = true;
    std::string fit_ = "cover";
    double speed_ = 1.0;
    double brightness_ = 0, contrast_ = 0, saturation_ = 0, hue_ = 0;
    ULONGLONG lastCheck_ = 0;
    Json lastEnv_ = Json::Obj();
    std::function<void(const std::string&, int, int)> pondSettingsCb_;
    std::function<void(const std::string&)> sceneErrorCb_;
    std::function<void(const std::string&)> attachAlertCb_;
    std::function<void()> reattachedCb_;

    // Lazy WebView2_Scene environment (released whenever 0 slots use Scene mode)
    HMODULE sceneLoader_ = nullptr;
    void* sceneEnv_ = nullptr;
    bool sceneEnvCreating_ = false;
    uint64_t nextSceneGen_ = 1;
    uint64_t nextHardwareGeneration_ = 1;

    // dynamically loaded libmpv
    std::shared_ptr<std::atomic<int>> pendingMpvDestroys_ = std::make_shared<std::atomic<int>>(0);
    void* mpvMod_ = nullptr;
    void* (*mpv_create_)() = nullptr;
    int (*mpv_initialize_)(void*) = nullptr;
    int (*mpv_set_option_string_)(void*, const char*, const char*) = nullptr;
    int (*mpv_set_option_)(void*, const char*, int, void*) = nullptr;
    int (*mpv_set_property_)(void*, const char*, int, void*) = nullptr;
    int (*mpv_set_property_string_)(void*, const char*, const char*) = nullptr;
    int (*mpv_get_property_)(void*, const char*, int, void*) = nullptr;
    char* (*mpv_get_property_string_)(void*, const char*) = nullptr;
    void (*mpv_free_)(void*) = nullptr;
    int (*mpv_command_)(void*, const char**) = nullptr;
    int (*mpv_command_async_)(void*, unsigned long long, const char**) = nullptr;
    void (*mpv_terminate_destroy_)(void*) = nullptr;
    const char* (*mpv_error_string_)(int) = nullptr;
};

} // namespace cc

#pragma once
#include <windows.h>
#include <shellapi.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "engine.hpp"
#include "desktop_hit.hpp"
#include "visibility.hpp"
#include "json.hpp"
#include "hardware013.hpp"
#include "hardware_policy013.hpp"
#include "audio014_wasapi.hpp"

namespace cc {

constexpr UINT WM_APP_EVENT = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT WM_APP_APPLY = WM_APP + 3;
constexpr UINT WM_APP_QUIT = WM_APP + 4;
constexpr UINT WM_APP_THEME = WM_APP + 6;
constexpr UINT WM_APP_SHOW_MAIN = WM_APP + 7;
constexpr UINT WM_APP_DESKTOP_MOUSE = WM_APP + 8;
constexpr UINT WM_APP_PROXY_READY = WM_APP + 9;
constexpr UINT WM_APP_AUTOSTART = WM_APP + 10;

// Jobs from other monitors stay valid. An all-screens action supersedes
// every pending job, and a single-monitor action supersedes an all-screens job.
class ApplyOrder {
    std::mutex mutex_;
    uint64_t last_ = 0, all_ = 0, failed_ = 0;
    std::map<int, uint64_t> byMonitor_;
public:
    uint64_t begin(int monitor) {
        std::lock_guard<std::mutex> lock(mutex_);
        ++last_;
        if (monitor < 0) {
            byMonitor_.clear();
            all_ = last_;
        } else byMonitor_[monitor] = last_;
        return last_;
    }
    uint64_t latest() {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_;
    }
    void markFailure(uint64_t seq) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (seq == last_) failed_ = seq;
    }
    bool failed(uint64_t seq) {
        std::lock_guard<std::mutex> lock(mutex_);
        return seq && seq == last_ && seq == failed_;
    }
    bool current(int monitor, uint64_t seq) {
        if (!seq) return true; // Download without applying.
        std::lock_guard<std::mutex> lock(mutex_);
        if (monitor < 0) return last_ == seq;
        const auto it = byMonitor_.find(monitor);
        return seq == (it == byMonitor_.end() ? all_ : it->second);
    }
};

struct ApplyReady {
    std::string requestId;
    std::string path;
    int monitor = -1;
    Json item;
    bool isVideo = false;
    bool updateCurrent = true;
    bool libraryOnly = false;
    bool fast = false;
    uint64_t seq = 0;
    std::shared_ptr<DecodedStaticImage> decodedStatic;
};

struct PendingUpdate;
struct UpdateCheck;
class App {
public:
    static App& I();

    bool Init(HINSTANCE hinst, HWND hwnd, bool startHidden, bool safeMode = false);
    void CreateWebView();
    void DestroyWebView();
    void Shutdown();
    void OnTimer();
    void OnAudioTimer();
    void OnMixerSaveTimer();
    void OnAutostartResult(unsigned request, LPARAM result);
    void OnResize(WPARAM sizeType = SIZE_RESTORED);
    bool IsWebReady() const { return webReady_; }
    void OnMainSuspendCompleted(HRESULT hr, BOOL isSuccessful);
    void OnSessionChange(WPARAM wparam, LPARAM lparam);
    void OnDisplayOrPowerResume(bool force = true);
    void CheckFullscreenExit();
    void OnHardwareSuspend();
    void OnHardwareNavigation();
    void OnWebMessage(const std::string& raw, const std::vector<std::string>& droppedPaths = {}, bool trustedHardware = false);
    void OnEventPump();
    void OnApplyReady(ApplyReady* msg);
    void OnProxyReady(void* raw);
    bool IsAllowedLocalMediaPath(const std::string& path);
    void AuthorizeLocalPreviewPath(const std::string& path);
    void EnqueueProxyTask(std::function<void()> fn);
    void OnDropFiles(HDROP drop);
    void OnDesktopMouse(WPARAM ev, POINT pt);
    void OnHotkey(int id = 1);
    void OnTaskbarCreated();
    void ShowTrayMenu();
    void TrayAction(int id);
    void ShowMain(bool spotlight = false);
    void HideMain();
    bool StartHidden() const { return startHidden_; }
    bool CloseToTray() const;
    HWND Hwnd() const { return hwnd_; }
    Engine& Eng() { return eng_; }

    // called by WebView2 handlers
    void OnEnvReady(void* env);
    void OnControllerReady(void* controller);
    void OnNavigationDone();
    void ApplyWindowTheme(bool dark);
    void AddLocalFiles(const std::vector<std::string>& paths);

private:
    App() = default;
    void CreateDefaults();
    bool LoadSettings();
    bool SaveSettings();
    void LoadLibraryData();
    bool SaveLibrary();
    Json DefaultSettings() const;
    void ApplyEngineSettings();
    void RestoreCurrent();
    void ResizeWebView();
    void SaveWindowBounds();
    void RestoreWindowBounds();
    void SetDesktopWallpaperAsync(const std::string& path);
    void ExecuteScript(const std::string& json);
    void PostEvent(const Json& ev);
    void ExecutePending();
    void EmitEngine();
    void EmitSettings();
    Json EngineJson() const;
    bool OnBattery() const;
    void HandleCommand(const Json& msg);
    void HandleBoot();
    void EmitDeferredBootData();
    void HandlePage(const Json& msg);
    void HandleApply(const Json& msg);
    void HandleDownload(const Json& msg);
    void HandleCtl(const Json& msg);
    void HandleSaveSettings(const Json& msg);
    void HandleFav(const Json& msg);
    void HandleLibraryRemove(const Json& msg);
    void HandleLibraryCleanMissing(const Json& msg);
    void HandleApplyLocal(const Json& msg);
    void HandleLocalImport();
    void HandleListProcesses();
    void HandleDiagnostics();
    void HandleFolderPick(const Json& msg);
    void HandleWindow(const Json& msg);
    void HandleClearCache(const Json& msg);
    void HandleDesktopIcons(const Json& msg);
    void HandleWelcome(const Json& msg);
    void SetWallpaperCacheFolder(const std::string& parent);
    std::set<std::string> ActiveWallpaperPaths();
    std::vector<std::string> CacheFolders() const;
    bool IsAppCacheFile(const std::string& path) const;
    bool SaveCachedCopy(const std::string& cached, const std::string& id, const std::string& dir,
                        std::string& path, std::string& err) const;
    void HandleNext();
    void HandlePrev();
    void HandleRandom();
    void HandleDownloadUrl(const Json& msg);
    void HandleRevealFile(const Json& msg);

    Json LoadCustomMascotsJson() const;
    void HandleMascotPick(const Json& msg);
    void HandleMascotDrop(const Json& msg, const std::vector<std::string>& droppedPaths);
    void HandleMascotSetData(const Json& msg);
    void HandleMascotClear(const Json& msg);
    void HandleThemePickMascot(const Json& msg);

    Json LoadCustomThemesJson() const;
    static bool ValidateCustomTheme(const Json& j, std::string& errOut);
    void HandleThemeList();
    void HandleThemeSave(const Json& msg);
    void HandleThemeImport();
    void HandleThemeImportUrl(const Json& msg);
    void HandleThemeExport(const Json& msg);
    void HandleThemeDelete(const Json& msg);
    void HandleThemeOpenDir();

    Json LoadCustomSourcesJson() const;
    bool FindCustomSourceById(const std::string& id, Json& out) const;
    bool ImportSourcePayloadJson(const Json& j, bool fromUrl);
    void HandleSourceList();
    void HandleSourceSave(const Json& msg);
    void HandleSourceImport();
    void HandleSourceImportUrl(const Json& msg);
    // A preview is a single in-memory catalog. It never enters the source directory.
    std::mutex catalogMutex_;
    std::atomic<uint64_t> catalogEpoch_{0};
    Json catalogPreview_, catalogFirstPage_;
    void HandleSourceExport(const Json& msg);
    void HandleSourceTest(const Json& msg);
    void HandleSourceDelete(const Json& msg);
    void HandleSourceOpenDir();
    void HandleSourcePickFolder();
    std::atomic<uint64_t> deviceEpoch_{0};
    std::mutex deviceMutex_;
    std::string deviceId_, deviceTicket_, deviceVerify_;
    std::atomic<uint64_t> sourceStatusSeq_{0};
    void HandleSourceStatus(const Json& msg);
    void HandleSourceDevice(const Json& msg);
    void HandleSourceCredsSave(const Json& msg);
    void HandleSourceCredsClear(const Json& msg);

    // v16: native thumbnail queue, memory trim, desktop mouse hook, interactive scenes
    void StartThumbWorker();
    void StopThumbWorker();
    void EnqueueThumb(const std::string& path);
    void EnqueueMissingLibraryThumbs();
    void HandleTrimMemory();

    void UpdateMouseHook();
    void CancelDesktopPress();
    void RemoveMouseHook();

    Json BuildTimeJson() const;
    Json BuildEnvEvent() const;
    void BroadcastEnvToScenes(bool force = false);
    void HandleSceneEnvSim(const Json& msg);

    Json LoadAllScenesJson() const;
    bool FindSceneById(const std::string& id, Json& out) const;
    void HandleSceneList();
    bool HardwareUiActive() const;
    void SendHardwareUiEvent(const Json& ev);
    bool SceneDeclaresHardware(const std::string& id) const;
    void TickHardware(ULONGLONG now, bool force = false, const Json& previewOverride = Json(), const std::string& notice = "");
    void HandleHardwareAccess(const Json& msg);
    void RevokeHardwareScene(const std::string& id);
    void RevokeHardwareMonitor(int monitor);
    void RevokeAllHardwareAccess();
    bool SceneDeclaresAudioSpectrum(const std::string& id) const;
    void SetAudioTimerActive(bool active);
    void TickAudio(ULONGLONG now, bool force = false, const Json& previewOverride = Json(), const std::string& notice = "");
    void HandleAudioAccess(const Json& msg);
    void RevokeAudioScene(const std::string& id);
    void RevokeAudioMonitor(int monitor);
    void RevokeAllAudioAccess();
    void HandleSceneApply(const Json& msg);
    void HandleSceneUpdateProps(const Json& msg);
    void HandleSceneReadCode(const Json& msg);
    void HandleSceneSave(const Json& msg);
    void HandleSceneImport(bool editAfter = false);
    void HandleSceneImportUrl(const Json& msg);
    void HandleSceneImportResolve(const Json& msg);
    bool ImportScenePath(const std::string& path, std::string& outId, std::string& outName, bool editAfter = false, std::string* outConflictId = nullptr, const std::string& linkTitle = {});
    void HandleSceneExport(const Json& msg);
    void HandleSceneDelete(const Json& msg);
    void HandleSceneOpenDir(const Json& msg);
    void HandleScenePickMedia(const Json& msg);
    void HandleScenePreviewMedia(const Json& msg);

    // v1.0.0: online non-forced update checker & downloader
    void HandleCheckUpdate(bool manual, bool portalOnly = false);
    void PumpUpdateCheck();
    void HandleUpdateDialog(const Json& msg);
    void ApplyUpdateCheck(const UpdateCheck& check);
    void HandleDownloadUpdate(const Json& msg);
    void CancelUpdate(bool notify);
    void InstallVerifiedUpdate();
    void HandleSkipUpdateVersion(const Json& msg);

    void ApplyItemAsync(const Json& item, int monitor, bool updateCurrent, bool addLibraryWhenDone, std::string requestId = {});
    void DownloadItemAsync(const Json& item, bool forCache, int monitor, bool applyAfter, bool updateCurrent, uint64_t seq = 0, std::string requestId = {});
    std::string FindCached(const std::string& id, const std::string& provider) const;
    bool DownloadResolved(const std::string& wt, const std::string& url, bool forCache, Json item,
                          std::string& outPath, std::string& err, uint64_t expectedSeq, int monitor, const std::string& dir, const std::string& requestId);
    void SendToast(const std::string& msg, const std::string& level = "info");
    void SetCurrentForMonitor(int monitor, const Json& item, bool save = true);
    void EvaluatePause();
    bool IsFullscreenForeground(std::string* exeOut = nullptr, bool* maximizedOut = nullptr, int* monitorOut = nullptr) const;
    void TrayModify();
    void StartTray();
    void UpdateTrayTip();
#ifdef PAPA_STORE
    void SyncStoreStartup(int wanted);
    bool confirmedStartup_ = false;
#endif
    bool RegAutostartGet() const;
    void RegAutostartSet(bool on);
    void SetPriority(const std::string& name);
    void OnPlaylistTick();
    const Json* ActivePlaylist() const;
    bool StepPlaylist(const Json& list, int direction);
    void StepCandidates(std::vector<Json> rows, int direction, bool shuffle = false);

    void EmitPerfTick();

    HINSTANCE hinst_ = nullptr;
    HWND hwnd_ = nullptr;
    void* webview_ = nullptr;
    void* controller_ = nullptr;
    void* env_ = nullptr;
    HMODULE webviewLoader_ = nullptr;
    bool startHidden_ = false;
    bool safeMode_ = false;
    std::atomic<bool> shuttingDown_{false};
    bool webReady_ = false;
    int lastWindowState_ = -1;
    HWND fullscreenProbe_ = nullptr;
    RECT fullscreenRect_{};
    bool webViewInitializing_ = false;
    ULONGLONG hiddenSince_ = 0;
    bool themeDark_ = true;
    bool trayAdded_ = false;
    HICON trayIcon_ = nullptr;
    ULONGLONG trayTipAt_ = 0;

    Engine eng_;
    hardware013::Sampler hardwareSampler_;
    hardware013::AccessPolicy hardwareAccess_;
    ULONGLONG lastHardwareTick_ = 0;
    std::string lastHardwareTargets_;
    bool hardwareSamplerActive_ = false;
    bool hardwareSuspended_ = false;
    bool hardwareNavigationPending_ = false;
    uint64_t hardwareUiSequence_ = 0;
    audio014::Sampler audioSpectrumSampler_{audio014::makeWindowsLoopback};
    hardware013::AccessPolicy audioAccess_;
    ULONGLONG lastAudioTick_ = 0;
    std::string lastAudioTargets_;
    bool audioSamplerActive_ = false;
    bool audioTimerActive_ = false;
    bool audioSampleFault_ = false;
    bool audioHadFresh_ = false;
    ULONGLONG audioAwaitSince_ = 0;
    uint64_t audioUiSequence_ = 0;
    std::mutex resolveMu_;
    Json settings_;
    bool settingsLoaded_ = false;
    Json library_;
    std::mutex mu_;
    void RefreshCacheFolders();
    mutable std::mutex cacheMu_;
    std::vector<std::string> cacheFolders_;
    std::atomic<long long> requestCounter_{0};
    std::atomic<long long> pageSeq_{0};
    ApplyOrder applyOrder_;
    std::atomic<bool> taskPresent_{false};
    std::atomic<unsigned> startupRequest_{0};
    std::mutex startupTaskMu_;
    ULONGLONG startupTick_ = 0;
    bool deferredInitDone_ = false;
    bool libraryLoaded_ = false;

    // pause / rule state
    bool userPaused_ = false;
    bool energyPaused_ = false;
    std::map<std::wstring,visibility::Gate> coverGates_;
    std::set<int> coveredMonitors_;
    bool maxPaused_ = false;
    bool batteryPaused_ = false;
    bool rulePaused_ = false;
    bool ruleMute_ = false;
    std::string ruleExe_;
    bool lastPaused_ = false;
    void UpdateMixer();
    std::string lastPauseReason_;
    std::string pauseReasonCode_ = "none";
    std::string pauseExe_;
    int pauseMonitor_ = -1;
    ULONGLONG pauseSince_ = 0;
    std::string nextExeCache_;
    bool sessionLocked_ = false;
    bool autoMuteActive_ = false;
    std::atomic<bool> otherAudioDetected_{false};
    std::atomic<bool> autoMuteEnabled_{true};
    std::thread audioThread_;
    ULONGLONG otherAudioUntil_ = 0;
    std::string lastDesktopWallPath_;

    // playlist
    ULONGLONG lastRotate_ = 0;
    uint64_t playlistAttempt_ = 0;
    int attemptedRow_ = -1;
    std::string attemptedList_;

    // WebView2 delivery queue (worker threads)
    std::mutex qmu_;
    std::vector<std::string> queue_;

    // Filtered browse cache: sourcePage is the last scanned source page.
    struct BrowseCache {
        std::vector<Json> items;
        int sourcePage = 0;
        bool exhausted = false;
    };
    std::map<std::string, BrowseCache> browse_;
    std::deque<std::string> browseOrder_;
    std::mutex browseMu_;

    // v16: background native thumbnail worker
    std::thread thumbThread_;
    std::mutex thumbMu_;
    std::condition_variable thumbCv_;
    std::deque<std::string> thumbQueue_;
    std::set<std::string> thumbPending_;
    std::map<std::string, std::string> readyThumbs_;
    void FlushReadyThumbs();
    std::atomic<bool> thumbStop_{false};

    // v16: desktop low-level mouse hook (installed strictly when a Scene is active & unpaused)
    HHOOK mouseHook_ = nullptr;
    desktop_hit::Event desktopPress_{};

    // v16: local time + optional workbench simulation override
    std::mutex envMu_;
    ULONGLONG lastEnvBroadcast_ = 0;
    bool envSimActive_ = false;
    Json envSimData_ = Json::Obj();
    void TickUsage(ULONGLONG tick);
    std::atomic<bool> usageEnabled_{false}, usagePending_{false};
    std::atomic<unsigned> usageDay_{0};
    ULONGLONG nextUsageTick_ = 0;
    // Version checks are scheduled and delivered on the window thread.
    bool updateUiReady_ = false;
    bool updateDialogOpen_ = false;
    unsigned updateRetriesLeft_ = 2;
    ULONGLONG nextUpdateAt_ = 0;
    std::shared_ptr<UpdateCheck> updateCheck_, deferredCheck_;
    std::string offeredUrl_, offeredVersion_, offeredSha_;
    std::atomic<bool> updateDownloading_{false};
    std::shared_ptr<PendingUpdate> pendingUpdate_;
    ULONGLONG lastPerfTick_ = 0;

    // v26: explicit main window lifecycle state, suspend observability, split-boot & session restore
    enum class MainWinState { Foreground, Minimized, TrayHidden, WebViewSleeping, Restoring };
    MainWinState mainWinState_ = MainWinState::Foreground;
    std::string lastSuspendStatus_ = "未请求";
    ULONGLONG wakeStartTick_ = 0;
    bool uiShownOnce_ = false;
    bool bootExtrasQueued_ = false;
    Json uiSession_ = Json::Obj();
    bool sleepReady_ = false;

    // v22: authorized preview file paths + bounded imgproxy thread pool + bg task counter
    std::mutex allowedPreviewMu_;
    std::set<std::string> allowedPreviewPaths_;
    std::vector<std::thread> proxyWorkers_;
    std::mutex proxyPoolMu_;
    std::condition_variable proxyPoolCv_;
    std::deque<std::function<void()>> proxyQueue_;
    std::atomic<bool> proxyPoolStop_{false};
    std::atomic<int> activeBgTasks_{0};

    // v25: pending same-ID scene import conflicts waiting for user save-as / overwrite choice
    struct PendingSceneImport {
        std::string stagedDir;
        std::string sceneId;
        std::string name;
        std::string suggestedId;
        bool editAfter = false;
    };
    std::mutex pendingImportMu_;
    std::map<std::string, PendingSceneImport> pendingSceneImports_;
};

} // namespace cc

#include "engine.hpp"
#include "util.hpp"
#include "mpv_playback.hpp"
#include <WebView2.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cctype>
#include <cstring>
#include <thread>

namespace cc {

static constexpr UINT WM_ENGINE_DESTROY_OLD_HWND = WM_APP + 77;

#ifdef PAPA_OFFICIAL_BUILD
static const wchar_t* kSlotClass = L"CrawlWallpaperPublicSurface";
#else
static const wchar_t* kSlotClass = L"LocalCanvasPublicSurface";
#endif
static bool g_slotClassReady = false;
static Engine* g_engineInst = nullptr;

static bool VerboseLog() {
    static int cached = -1;
    if (cached < 0) {
        char v[16] = {0};
        const DWORD n = GetEnvironmentVariableA("CCWALL_VERBOSE_LOG", v, (DWORD)sizeof(v));
        cached = (n == 1 && v[0] == '1') ? 1 : 0;
    }
    return cached != 0;
}

static bool IsErrorLog(const std::string& msg) {
    std::string low = msg;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch) { return (char)tolower(ch); });
    if (low.find("error") != std::string::npos || low.find("failed") != std::string::npos ||
        low.find("fail") != std::string::npos || low.find("timeout") != std::string::npos ||
        low.find("异常") != std::string::npos)
        return true;
    size_t pos = 0;
    while ((pos = low.find("err=", pos)) != std::string::npos) {
        size_t i = pos + 4;
        while (i < low.size() && low[i] == ' ') ++i;
        if (i < low.size() && low[i] != '0') return true;
        pos += 4;
    }
    return false;
}

static void LogEngine(const std::string& msg) {
    if (!VerboseLog() && !IsErrorLog(msg)) return;
    WriteNativeLog(msg);
}

// ------------------------------------------------------------------ WebView2_Scene COM helpers

template <class Derived, class Iface>
struct SceneComBase : Iface {
    LONG ref_ = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(Iface)) {
            *ppv = static_cast<Iface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = (ULONG)InterlockedDecrement(&ref_);
        if (n == 0) delete static_cast<Derived*>(this);
        return n;
    }
};

struct SceneEnvHandler : SceneComBase<SceneEnvHandler, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (g_engineInst) g_engineInst->OnSceneEnvReady(hr, SUCCEEDED(hr) ? env : nullptr);
        return S_OK;
    }
};

struct SceneCtrlHandler : SceneComBase<SceneCtrlHandler, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    SceneCtrlHandler(int idx, uint64_t gen) : slotIndex_(idx), gen_(gen) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* ctrl) override {
        if (g_engineInst) g_engineInst->OnSceneControllerReady(slotIndex_, gen_, hr, SUCCEEDED(hr) ? ctrl : nullptr);
        return S_OK;
    }
};

static bool TestHookEnabled(const char* name) {
    char v[16] = {0};
    DWORD n = GetEnvironmentVariableA(name, v, (DWORD)sizeof(v));
    return n == 1 && v[0] == '1';
}

struct SceneNavHandler : SceneComBase<SceneNavHandler, ICoreWebView2NavigationCompletedEventHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    SceneNavHandler(int idx, uint64_t gen) : slotIndex_(idx), gen_(gen) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) override {
        BOOL ok = FALSE;
        UINT64 navigationId = 0;
        if (args) { args->get_IsSuccess(&ok); args->get_NavigationId(&navigationId); }
        if (TestHookEnabled("CCWALL_TEST_FAIL_SCENE_NAV")) ok = FALSE;
        if (g_engineInst) g_engineInst->OnSceneNavigationDone(slotIndex_, gen_, ok != FALSE, navigationId);
        return S_OK;
    }
};

struct SceneSuspendHandler : SceneComBase<SceneSuspendHandler, ICoreWebView2TrySuspendCompletedHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT, BOOL) override { return S_OK; }
};

struct SceneNavStartingHandler : SceneComBase<SceneNavStartingHandler, ICoreWebView2NavigationStartingEventHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    SceneNavStartingHandler(int idx, uint64_t gen) : slotIndex_(idx), gen_(gen) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
            std::string u = Lower(U(uri));
            CoTaskMemFree(uri);
            const bool allowed = StartsWith(u, "https://scene.ccwall.local/") || u == "about:blank";
            if (!allowed) {
                args->put_Cancel(TRUE);
                LogEngine("Scene navigation blocked url=" + u);
            } else if (g_engineInst) {
                UINT64 navigationId = 0;
                args->get_NavigationId(&navigationId);
                g_engineInst->OnSceneNavigationStarting(slotIndex_, gen_, navigationId,
                    StartsWith(u, "https://scene.ccwall.local/"));
            }
        } else if (g_engineInst) {
            // Cannot identify the document: fail closed for hardware.
            g_engineInst->OnSceneNavigationStarting(slotIndex_, gen_, 0, false);
        }
        return S_OK;
    }
};

struct SceneNewWindowHandler : SceneComBase<SceneNewWindowHandler, ICoreWebView2NewWindowRequestedEventHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) override {
        if (args) args->put_Handled(TRUE);
        return S_OK;
    }
};

struct SceneProcessFailedHandler : SceneComBase<SceneProcessFailedHandler, ICoreWebView2ProcessFailedEventHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    SceneProcessFailedHandler(int idx, uint64_t gen) : slotIndex_(idx), gen_(gen) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) override {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED;
        if (args) args->get_ProcessFailedKind(&kind);
        LogEngine("Scene WebView2 ProcessFailed kind=" + std::to_string((int)kind));
        if (g_engineInst && (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED)) g_engineInst->OnSceneProcessFailed(slotIndex_, gen_);
        return S_OK;
    }
};

struct SceneWebMessageHandler : SceneComBase<SceneWebMessageHandler, ICoreWebView2WebMessageReceivedEventHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    SceneWebMessageHandler(int idx, uint64_t gen) : slotIndex_(idx), gen_(gen) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args || !g_engineInst) return S_OK;
        LPWSTR raw = nullptr;
        if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
            g_engineInst->OnSceneWebMessage(slotIndex_, gen_, U(raw));
            CoTaskMemFree(raw);
        }
        return S_OK;
    }
};

struct SceneCaptureHandler : SceneComBase<SceneCaptureHandler, ICoreWebView2CapturePreviewCompletedHandler> {
    int slotIndex_ = 0;
    uint64_t gen_ = 0;
    IStream* stream_ = nullptr;
    SceneCaptureHandler(int idx, uint64_t gen, IStream* s) : slotIndex_(idx), gen_(gen), stream_(s) {
        if (stream_) stream_->AddRef();
    }
    ~SceneCaptureHandler() { if (stream_) { stream_->Release(); stream_ = nullptr; } }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override {
        IStream* st = stream_;
        stream_ = nullptr;
        if (g_engineInst) g_engineInst->OnSceneStillCaptured(slotIndex_, gen_, hr, st);
        if (st) st->Release();
        return S_OK;
    }
};

static Json BuildMonitorSafeAreaJson(const Monitor& m) {
    Json sa = Json::Obj();
    UINT dpiX = 96, dpiY = 96;
    if (m.hmon) {
        using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static auto fn = (GetDpiForMonitorFn)GetProcAddress(LoadLibraryW(L"Shcore.dll"), "GetDpiForMonitor");
        if (fn) {
            UINT x = 96, y = 96;
            if (SUCCEEDED(fn(m.hmon, 0, &x, &y)) && x >= 96 && y >= 96) { dpiX = x; dpiY = y; }
        }
    }
    const double sx = 96.0 / (double)dpiX;
    const double sy = 96.0 / (double)dpiY;
    const RECT wr = (m.workRect.right > m.workRect.left && m.workRect.bottom > m.workRect.top) ? m.workRect : m.rect;
    int top = std::max(0, (int)std::lround((wr.top - m.rect.top) * sy));
    int bottom = std::max(0, (int)std::lround((m.rect.bottom - wr.bottom) * sy));
    int left = std::max(0, (int)std::lround((wr.left - m.rect.left) * sx));
    int right = std::max(0, (int)std::lround((m.rect.right - wr.right) * sx));
    sa.SetN("top", top);
    sa.SetN("right", right);
    sa.SetN("bottom", bottom);
    sa.SetN("left", left);
    return sa;
}

static const wchar_t* kSceneSdkBootstrap = LR"JS(
(function(){
  if (window.ccwall && window.ccwall.__v1) return;
  const _needsVisibleDraw = window.__ccwallWaitForDraw === true;
  const L = { pointer: [], env: [], props: [], state: [], hardware: [], audioSpectrum: [] };
  const S = {
    props: {},
    env: { time: null, weather: null },
    state: { paused: false, muted: true, volume: 0, targetFps: 30 },
    hardware: null,
    audioSpectrum: null
  };
  // Per-document ephemeral guard, not a device identifier. It prevents a
  // script submitted just before navigation from delivering old hardware
  // numbers into a newly loaded document in the same controller.
  const _hardwareDocumentToken = (function() {
    const b = new Uint8Array(16);
    try { window.crypto.getRandomValues(b); }
    catch (_) { for (let i=0;i<b.length;i++) b[i]=Math.floor(Math.random()*256); }
    return Array.from(b, x => x.toString(16).padStart(2, '0')).join('');
  })();
  let _hardwareLatestSequence = 0;
  const _hardwareNumberRanges = {
    cpuPercent:[0,100], gpuPercent:[0,100],
    cpuTemperatureC:[-50,200], gpuTemperatureC:[-50,200], thermalZoneC:[-50,200],
    memoryUsedMiB:[0,67108864], memoryTotalMiB:[0,67108864],
    processTreePrivateMiB:[0,67108864], processTreeWorkingSetMiB:[0,67108864],
    sampleAgeMs:[0,300000]
  };
  function hardwareNum(v, low, high) {
    return typeof v === 'number' && Number.isFinite(v) && v >= low && v <= high ? v : null;
  }
  function cleanHardwareMetrics(m) {
    if (!m || typeof m !== 'object' || Array.isArray(m)) return null;
    const out = {};
    for (const [key, limits] of Object.entries(_hardwareNumberRanges)) out[key] = hardwareNum(m[key], ...limits);
    for (const key of ['processTreePartial','gpuPartial','available'])
      if (typeof m[key] === 'boolean') out[key] = m[key];
    if (m.gpuMethod === 'busiest-physical-engine') out.gpuMethod = m.gpuMethod;
    if (m.thermalZoneMethod === 'ACPI-thermal-zone' || m.thermalZoneMethod === 'unavailable')
      out.thermalZoneMethod = m.thermalZoneMethod;
    return out;
  }
  function copyHardware(v) {
    return v === null ? null : Object.assign({}, v, {metrics: v.metrics === null ? null : Object.assign({}, v.metrics)});
  }
  function cleanHardware(msg) {
    if (!['active','paused','revoked','unavailable'].includes(msg.status)) return null;
    if (msg.scope !== 'desktop' && msg.scope !== 'preview') return null;
    const monitor = msg.scope === 'desktop' ? msg.monitor : null;
    if (msg.scope === 'desktop' && (!Number.isInteger(monitor) || monitor < 0)) return null;
    let status = msg.status;
    if (status === 'active' && (S.state.paused || document.hidden)) status = 'paused';
    const active = status === 'active';
    return {type:'hardware', status, scope:msg.scope, monitor,
      targetFps:active ? hardwareNum(msg.targetFps,1,240) : null,
      drawFps:active ? hardwareNum(msg.drawFps,0,240) : null,
      metrics:active ? cleanHardwareMetrics(msg.metrics) : null};
  }
  function clearHardware(status) {
    if (!S.hardware || S.hardware.status !== 'active') return;
    S.hardware = {type:'hardware', status, scope:S.hardware.scope, monitor:S.hardware.monitor,
      targetFps:null, drawFps:null, metrics:null};
    emit('hardware', S.hardware);
  }
)JS"
LR"JS(
  let _audioLatestSequence = 0;
  function cleanAudioSpectrum(v) {
    if (!v || typeof v !== 'object' || Array.isArray(v) || !Array.isArray(v.bins) || v.bins.length !== 128) return null;
    const valid=n=>typeof n==='number' && Number.isFinite(n) && n>=0 && n<=1;
    const bins=Array.from(v.bins);
    if (!bins.every(valid) || !['low','mid','high','rms'].every(k=>valid(v[k]))) return null;
    return {bins,low:v.low,mid:v.mid,high:v.high,rms:v.rms};
  }
  function copyAudioSpectrum(v) {
    if (v===null) return null;
    return {type:'audioSpectrum',scope:v.scope,status:v.status,monitor:v.monitor,
      spectrum:v.spectrum===null?null:{bins:v.spectrum.bins.slice(),low:v.spectrum.low,
        mid:v.spectrum.mid,high:v.spectrum.high,rms:v.spectrum.rms}};
  }
  function acceptAudioSpectrum(msg, scope, sequence) {
    if (!msg || msg.type!=='audioSpectrum' || msg.scope!==scope ||
        !Number.isSafeInteger(sequence) || sequence<_audioLatestSequence ||
        (sequence===_audioLatestSequence && (scope!=='preview'||msg.status==='active')) ||
        !['active','paused','revoked','unavailable','starting'].includes(msg.status)) return;
    const monitor=scope==='desktop'?msg.monitor:null;
    if (scope==='desktop' && (!Number.isInteger(monitor)||monitor<0)) return;
    let status=msg.status;
    if (status==='active' && (S.state.paused || document.hidden)) status='paused';
    const spectrum=status==='active'?cleanAudioSpectrum(msg.spectrum):null;
    if (status==='active' && spectrum===null) status='unavailable';
    _audioLatestSequence=sequence;
    S.audioSpectrum={type:'audioSpectrum',scope,status,monitor,spectrum};
    emit('audioSpectrum',S.audioSpectrum);
  }
  function clearAudioSpectrum(status) {
    const v=S.audioSpectrum;
    if (!v || (v.status!=='active' && v.status!=='starting')) return;
    S.audioSpectrum={type:'audioSpectrum',scope:v.scope,status,monitor:v.monitor,spectrum:null};
    emit('audioSpectrum',S.audioSpectrum);
  }

)JS"
LR"JS(
  function emit(k, payload) {
    const arr = L[k] || [];
    for (let i = 0; i < arr.length; i++) {
      try { arr[i](k === "hardware" ? copyHardware(payload) : k === "audioSpectrum" ? copyAudioSpectrum(payload) : payload); } catch (e) {}
    }
  }
  let _drawnFrames = 0, _pfLast = performance.now(), _frameReadySent = false, _explicitReporter = false;
  function _postMsg(obj) {
    if (window.chrome && window.chrome.webview) {
      try { window.chrome.webview.postMessage(obj); } catch (e) {}
    }
  }
  function _emitFrameReady() {
    if (_frameReadySent) return;
    _frameReadySent = true;
    let sent = false;
    const ready = () => {
      if (sent) return;
      sent = true;
      _postMsg({ __ccwallFrameReady: true, documentToken: _hardwareDocumentToken });
    };
    if (!_needsVisibleDraw) { requestAnimationFrame(ready); return; }
    // A scene may call __reportFrame in the same task as a GPU submission.
    // Give the compositor a presentation cycle. A hidden host can throttle rAF.
    const fallback = setTimeout(ready, 160);
    requestAnimationFrame(() => requestAnimationFrame(() => {
      clearTimeout(fallback);
      ready();
    }));
  }
  function _flushPerf(now, force) {
    if (S.state.paused || document.hidden) {
      _drawnFrames = 0; _pfLast = now;
      return;
    }
    const dt = now - _pfLast;
    if (dt >= 1500 || (force && dt >= 400)) {
      const fps = Math.round((_drawnFrames * 1000 / Math.max(1, dt)) * 10) / 10;
      _drawnFrames = 0; _pfLast = now;
      _postMsg({ __ccwallPerf: true, fps: fps, drawMeasured: _explicitReporter, documentToken: _hardwareDocumentToken });
    }
  }
  window.ccwall = {
    __v1: true,
    __reportFrame() {
      if (!_frameReadySent) _emitFrameReady();
      if (S.state.paused || document.hidden) return;
      if (!_explicitReporter) {
        // Do not mix the legacy Canvas fallback window with an explicit
        // draw-count sample.
        _explicitReporter = true; _drawnFrames = 0; _pfLast = performance.now();
      }
      _drawnFrames++;
      _flushPerf(performance.now(), false);
    },
    onPointer(fn) { if (typeof fn === 'function') L.pointer.push(fn); },
    onEnv(fn) { if (typeof fn === 'function') { L.env.push(fn); if (S.env.time || S.env.weather || S.env.monitorDevice) try { fn(S.env); } catch (e) {} } },
    onProps(fn) { if (typeof fn === 'function') { L.props.push(fn); if (Object.keys(S.props).length) try { fn(S.props); } catch (e) {} } },
    onState(fn) { if (typeof fn === 'function') { L.state.push(fn); try { fn(S.state); } catch (e) {} } },
    onHardware(fn) { if (typeof fn === 'function') { L.hardware.push(fn); try { fn(copyHardware(S.hardware)); } catch (e) {} } },
    onAudioSpectrum(fn) { if (typeof fn === "function") { L.audioSpectrum.push(fn); try { fn(copyAudioSpectrum(S.audioSpectrum)); } catch (e) {} } },
    getState() { return { props: Object.assign({}, S.props), env: Object.assign({}, S.env), state: Object.assign({}, S.state), hardware: copyHardware(S.hardware), audioSpectrum: copyAudioSpectrum(S.audioSpectrum) }; },
    __dispatchAudioSpectrum(token, sequence, msg) {
      if (token !== _hardwareDocumentToken) return;
      acceptAudioSpectrum(msg,"desktop",sequence);
    },
    __dispatchHardware(token, sequence, msg) {
      if (token !== _hardwareDocumentToken || !Number.isSafeInteger(sequence) ||
          sequence <= _hardwareLatestSequence || !msg || msg.type !== 'hardware') return;
      _hardwareLatestSequence = sequence;
      window.ccwall.__dispatch(msg);
    },
    __dispatch(msg) {
      if (!msg || typeof msg !== 'object') return;
      if (msg.type === 'pointer') {
        if (typeof msg.nx === 'number' && typeof msg.ny === 'number') {
          msg = Object.assign({}, msg, {
            x: msg.nx * window.innerWidth,
            y: msg.ny * window.innerHeight
          });
        }
        emit('pointer', msg);
      } else if (msg.type === 'env') {
        S.env = Object.assign({}, S.env, {
          time: msg.time !== undefined ? msg.time : S.env.time,
          weather: msg.weather !== undefined ? msg.weather : S.env.weather,
          safeArea: msg.safeArea !== undefined ? msg.safeArea : S.env.safeArea,
          monitorDevice: msg.monitorDevice !== undefined ? msg.monitorDevice : S.env.monitorDevice,
          instanceKind: msg.instanceKind !== undefined ? msg.instanceKind : S.env.instanceKind
        });
        emit('env', S.env);
      } else if (msg.type === 'props') {
        S.props = Object.assign({}, S.props, msg.props || {});
        emit('props', S.props);
      } else if (msg.type === 'hardware') {
        const value = cleanHardware(msg);
        if (value !== null) { S.hardware = value; emit('hardware', S.hardware); }
      } else if (msg.type === 'state') {
        const wasPaused = S.state.paused, previousTarget = S.state.targetFps;
        // Barrier is not exposed in public state. It fences scripts that had
        // already been submitted before a pause/resume/target change.
        if (Number.isSafeInteger(msg.__hardwareBarrier) && msg.__hardwareBarrier >= 0)
          _hardwareLatestSequence = Math.max(_hardwareLatestSequence, msg.__hardwareBarrier);
        if (Number.isSafeInteger(msg.__audioBarrier) && msg.__audioBarrier >= 0)
          _audioLatestSequence = Math.max(_audioLatestSequence, msg.__audioBarrier);
        S.state = Object.assign({}, S.state, {
          paused: msg.paused !== undefined ? !!msg.paused : S.state.paused,
          muted: msg.muted !== undefined ? !!msg.muted : S.state.muted,
          volume: msg.volume !== undefined ? Number(msg.volume) : S.state.volume,
          targetFps: msg.targetFps !== undefined ? Number(msg.targetFps) : S.state.targetFps
        });
        if (S.state.paused || wasPaused !== S.state.paused || previousTarget !== S.state.targetFps) {
          _drawnFrames = 0; _pfLast = performance.now();
        }
        // Clear hardware before notifying other state consumers.
        if (S.state.paused) { clearHardware('paused'); clearAudioSpectrum('paused'); }
        emit('state', S.state);
        if (S.state.paused) {
          _postMsg({ __ccwallPerf: true, fps: 0, drawMeasured: false, documentToken: _hardwareDocumentToken });
        }
      }
    }
  };
)JS"
LR"JS(
  window.addEventListener('message', function(e) {
    if (!e || !e.data || !e.data.__ccwallScene) return;
    // Hardware postMessage is only a preview-host path, never an unsolicited
    // message from an arbitrary frame. Desktop uses token-guarded ExecuteScript.
    if (e.data.type === 'audioSpectrum') {
      if (window.parent!==window && e.source===window.parent && e.origin==='https://app.ccwall.local')
        acceptAudioSpectrum(e.data,'preview',e.data.__audioSequence);
      return;
    }
    if (e.data.type === 'hardware' &&
        (window.parent === window || e.source !== window.parent || e.data.scope !== 'preview')) return;
    window.ccwall.__dispatch(e.data);
  });
  document.addEventListener('visibilitychange', function() {
    _drawnFrames = 0; _pfLast = performance.now();
    if (document.hidden) { clearHardware('paused'); clearAudioSpectrum('paused'); }
  });
  window.addEventListener('pagehide', function() { clearHardware('unavailable'); clearAudioSpectrum('unavailable'); });
  // Fallback real-draw detector for custom scenes that do not call __reportFrame() directly:
  // counts at most 1 draw per animation frame when a 2D canvas draw call actually executes.
  let _rafSerial = 0, _lastCanvasRaf = -1;
  function _markCanvasDraw() {
    if (_explicitReporter) return;
    if (!_frameReadySent) _emitFrameReady();
    if (_lastCanvasRaf !== _rafSerial && !S.state.paused && !document.hidden) {
      _lastCanvasRaf = _rafSerial;
      _drawnFrames++;
      _flushPerf(performance.now(), false);
    }
  }
  try {
    const proto = CanvasRenderingContext2D && CanvasRenderingContext2D.prototype;
    if (!_needsVisibleDraw && proto && !proto.__ccwallHooked) {
      proto.__ccwallHooked = true;
      ['drawImage', 'fillRect', 'clearRect'].forEach(function(fnName) {
        const orig = proto[fnName];
        if (typeof orig === 'function') {
          proto[fnName] = function() {
            if (!_explicitReporter) _markCanvasDraw();
            return orig.apply(this, arguments);
          };
        }
      });
    }
  } catch (e) {}
  // Flush 0.0 fps if scene stops drawing while unpaused, and bump fallback frame serial.
  setInterval(function() {
    _rafSerial++;
    if (!S.state.paused && !document.hidden) {
      const now = performance.now();
      if (now - _pfLast >= 2200) _flushPerf(now, true);
    }
  }, 1000);
  // Ensure third-party non-canvas HTML scenes still emit frame-ready after first two paints
  if (!_needsVisibleDraw) window.addEventListener('DOMContentLoaded', function() {
    requestAnimationFrame(function() {
      requestAnimationFrame(function() { _emitFrameReady(); });
    });
  });
})();
)JS";

// ------------------------------------------------------------------ Engine lifecycle

Engine::Engine() { g_engineInst = this; }
Engine::~Engine() {
    Shutdown();
    if (g_engineInst == this) g_engineInst = nullptr;
}

bool Engine::IsProcessElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION elev{};
    DWORD sz = sizeof(elev);
    bool res = false;
    if (GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &sz)) {
        res = (elev.TokenIsElevated != 0);
    }
    CloseHandle(tok);
    return res;
}

bool Engine::IsDesktopClass(const std::wstring& cls) {
    return cls == L"Progman" || cls == L"WorkerW" || cls == L"Shell_TrayWnd" ||
           cls == L"Shell_SecondaryTrayWnd" || cls == L"DV2ControlHost" ||
           cls == L"Windows.UI.Core.CoreWindow" ||
           cls == L"CrawlWallpaperMain" || cls == L"CrawlWallpaperPublicMain" || cls == L"CrawlWallpaperPersonalMain" ||
           cls == L"CrawlWallpaperSurface" || cls == L"CrawlWallpaperPublicSurface" || cls == L"CrawlWallpaperPersonalSurface" ||
           cls == kSlotClass;
}

LRESULT CALLBACK Engine::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATEANDEAT;
    if (msg == WM_ENGINE_DESTROY_OLD_HWND) {
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PRINTCLIENT) {
        if (g_engineInst) g_engineInst->PaintSlotStatic(hwnd, (HDC)wp);
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        if (g_engineInst) g_engineInst->PaintSlotStatic(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool Engine::EnsureMpvLoaded() {
    if (mpvMod_ && mpv_create_) return true;
    std::wstring mpvPath = W(JoinPath(ExeDir(), "libmpv-2.dll"));
    mpvMod_ = LoadLibraryW(mpvPath.c_str());
    if (!mpvMod_) mpvMod_ = LoadLibraryW(L"libmpv-2.dll");
    if (!mpvMod_) return false;
    mpv_create_ = (void* (*)())GetProcAddress((HMODULE)mpvMod_, "mpv_create");
    mpv_initialize_ = (int (*)(void*))GetProcAddress((HMODULE)mpvMod_, "mpv_initialize");
    mpv_set_option_string_ = (int (*)(void*, const char*, const char*))GetProcAddress((HMODULE)mpvMod_, "mpv_set_option_string");
    mpv_set_option_ = (int (*)(void*, const char*, int, void*))GetProcAddress((HMODULE)mpvMod_, "mpv_set_option");
    mpv_set_property_ = (int (*)(void*, const char*, int, void*))GetProcAddress((HMODULE)mpvMod_, "mpv_set_property");
    mpv_set_property_string_ = (int (*)(void*, const char*, const char*))GetProcAddress((HMODULE)mpvMod_, "mpv_set_property_string");
    mpv_get_property_ = (int (*)(void*, const char*, int, void*))GetProcAddress((HMODULE)mpvMod_, "mpv_get_property");
    mpv_get_property_string_ = (char* (*)(void*, const char*))GetProcAddress((HMODULE)mpvMod_, "mpv_get_property_string");
    mpv_free_ = (void (*)(void*))GetProcAddress((HMODULE)mpvMod_, "mpv_free");
    mpv_command_ = (int (*)(void*, const char**))GetProcAddress((HMODULE)mpvMod_, "mpv_command");
    mpv_command_async_ = (int (*)(void*, unsigned long long, const char**))GetProcAddress((HMODULE)mpvMod_, "mpv_command_async");
    mpv_terminate_destroy_ = (void (*)(void*))GetProcAddress((HMODULE)mpvMod_, "mpv_terminate_destroy");
    mpv_error_string_ = (const char* (*)(int))GetProcAddress((HMODULE)mpvMod_, "mpv_error_string");
    if (mpv_create_ && mpv_initialize_ && mpv_set_option_ && mpv_set_option_string_ &&
        mpv_set_property_ && mpv_set_property_string_ && mpv_get_property_ &&
        mpv_get_property_string_ && mpv_free_ && mpv_command_ && mpv_terminate_destroy_) return true;
    FreeLibrary((HMODULE)mpvMod_);
    mpvMod_ = nullptr;
    return false;
}

bool Engine::Init(HINSTANCE hinst) {
    hinst_ = hinst;
    g_engineInst = this;
    LogEngine("Engine::Init start (lazy libmpv + native Mode::Static)");
    if (!g_slotClassReady) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = Engine::WndProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kSlotClass;
        RegisterClassExW(&wc);
        g_slotClassReady = true;
    }
    RefreshMonitors();
    LogEngine("Engine::Init monitors=" + std::to_string(monitors_.size()) + " slots=" + std::to_string(slots_.size()));
    return !slots_.empty();
}

void Engine::Shutdown() {
    hinst_=nullptr;
    for (auto& s : slots_) DestroySlot(s);
    slots_.clear();
    // Wait for any background mpv_terminate_destroy_ cleanup threads while pumping UI messages
    // so VO threads calling SendMessageW on detached old HWNDs never deadlock before FreeLibrary.
    const ULONGLONG deadline = GetTickCount64() + 3000;
    while (pendingMpvDestroys_->load() > 0 && GetTickCount64() < deadline) {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(10);
    }
    if (sceneEnv_) {
        static_cast<ICoreWebView2Environment*>(sceneEnv_)->Release();
        sceneEnv_ = nullptr;
    }
    sceneEnvCreating_ = false;
    if (sceneLoader_) { FreeLibrary(sceneLoader_); sceneLoader_ = nullptr; }
    if (mpvMod_ && pendingMpvDestroys_->load() == 0) { FreeLibrary((HMODULE)mpvMod_); mpvMod_ = nullptr; }
}

bool Engine::FindDesktopHost(DesktopHost& out) {
    out = DesktopHost{};
    HWND progman = FindWindowW(L"Progman", nullptr);

    auto probeOnce = [&]() -> bool {
        progman = FindWindowW(L"Progman", nullptr);
        if (progman) {
            DWORD_PTR res = 0;
            SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &res);
            SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1000, &res);

            // 模式 1：Win11 24H2/25H2 Raised Desktop（Progman 直接子窗口含 SHELLDLL_DefView 与 WorkerW，不要求 WorkerW 初始可见）
            HWND hDefView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
            HWND bestChildWorker = nullptr;
            long long bestArea = -1;
            HWND childW = nullptr;
            while ((childW = FindWindowExW(progman, childW, L"WorkerW", nullptr)) != nullptr) {
                RECT r{};
                GetWindowRect(childW, &r);
                long long area = (long long)std::max<long>(0, r.right - r.left) *
                                 (long long)std::max<long>(0, r.bottom - r.top);
                if (area > bestArea) {
                    bestArea = area;
                    bestChildWorker = childW;
                }
            }
            if (hDefView && bestChildWorker) {
                ShowWindow(bestChildWorker, SW_SHOWNOACTIVATE);
                out.parent = progman;
                out.defView = hDefView;
                out.workerW = bestChildWorker;
                out.insertAfter = hDefView;
                out.mode = "win11-raised-progman";
                return true;
            }
        }

        // 模式 2：经典 Win10 / Win11 22H2-23H2 顶级 WorkerW（包含 SHELLDLL_DefView 的顶级宿主之后的顶级 WorkerW）
        struct ClassicCtx { HWND defView = nullptr; HWND worker = nullptr; } cctx;
        EnumWindows([](HWND h, LPARAM lp) -> BOOL {
            HWND dv = FindWindowExW(h, nullptr, L"SHELLDLL_DefView", nullptr);
            if (dv) {
                auto* c = reinterpret_cast<ClassicCtx*>(lp);
                c->defView = dv;
                HWND w = FindWindowExW(nullptr, h, L"WorkerW", nullptr);
                if (w) {
                    c->worker = w;
                    return FALSE;
                }
            }
            return TRUE;
        }, (LPARAM)&cctx);
        if (cctx.worker) {
            ShowWindow(cctx.worker, SW_SHOWNOACTIVATE);
            out.parent = cctx.worker;
            out.defView = cctx.defView;
            out.workerW = cctx.worker;
            out.insertAfter = HWND_TOP;
            out.mode = "classic-workerw";
            return true;
        }
        return false;
    };

    for (int attempt = 0; attempt < 3; ++attempt) {
        if (probeOnce()) {
            LogEngine("FindDesktopHost matched mode=" + out.mode);
            return true;
        }
        if (attempt < 2) Sleep(60);
    }

    // 模式 3：Progman 直挂兜底（含 SHELLDLL_DefView，直接插在其正下方）
    progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        HWND hDefView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
        if (hDefView) {
            out.parent = progman;
            out.defView = hDefView;
            out.workerW = nullptr;
            out.insertAfter = hDefView;
            out.mode = "progman-under-defview";
            LogEngine("FindDesktopHost fallback mode=" + out.mode);
            return true;
        }
        // 模式 4：终极兜底（仅存在 Progman，挂在 Progman 的 HWND_BOTTOM）
        out.parent = progman;
        out.defView = nullptr;
        out.workerW = nullptr;
        out.insertAfter = HWND_BOTTOM;
        out.mode = "progman-bottom-fallback";
        LogEngine("FindDesktopHost ultimate fallback mode=" + out.mode);
        return true;
    }

    out.mode = "none";
    LogEngine("FindDesktopHost failed: Progman not found");
    return false;
}

// Keep the exact HWND, scene, playback position and in-flight state on redundant
// display notifications. Hotplug, changed bounds or a lost desktop still rebuild.
bool Engine::ReuseDisplaySurfaces() {
    if (!hinst_ || monitors_.empty() || monitors_.size() != slots_.size() ||
        !IsWindow(host_.parent)) return false;
    std::vector<HMONITOR> handles;
    if (!EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hm, HDC, LPRECT, LPARAM lp) -> BOOL {
        reinterpret_cast<std::vector<HMONITOR>*>(lp)->push_back(hm);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&handles)) || handles.size() != monitors_.size()) return false;

    std::vector<RECT> work;
    for (size_t i = 0; i < monitors_.size(); ++i) {
        const auto& m = monitors_[i];
        const auto& s = slots_[i];
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof mi;
        if (std::find(handles.begin(), handles.end(), m.hmon) == handles.end() ||
            !GetMonitorInfoW(m.hmon, &mi) || m.device != mi.szDevice ||
            !EqualRect(&m.rect, &mi.rcMonitor) || m.primary != !!(mi.dwFlags & MONITORINFOF_PRIMARY) ||
            s.mon.device != m.device || !IsWindow(s.hwnd) || !IsWindow(s.attached) ||
            GetParent(s.hwnd) != s.attached) return false;
        work.push_back(mi.rcWork);
    }
    for (size_t i = 0; i < slots_.size(); ++i) {
        auto& s = slots_[i];
        s.mon.workRect = monitors_[i].workRect = work[i];
        if (s.mode == Mode::Scene) {
            Json env = Json::Obj();
            env.SetS("type", "env");
            SendSlotSceneMsg(s, env);
        }
    }
    return true;
}

void Engine::RefreshMonitors() {
    if (!hinst_) return; // Safe startup does not register desktop surface classes.
    struct SavedSlot {
        std::wstring device;
        Mode mode = Mode::Media;
        std::string path;
        bool isVideo = false;
        bool hasMedia = false;
        bool monitorPaused = false;
        bool monitorOccluded = false;
        std::string sceneId, sceneDir, sceneEntry;
        Json sceneProps = Json::Obj();
    };
    std::vector<SavedSlot> saved;
    for (auto& s : slots_) {
        if (s.mode == Mode::Scene && !s.sceneDir.empty()) {
            saved.push_back({s.mon.device, Mode::Scene, "", false, true, s.monitorPaused, s.monitorOccluded,
                             s.sceneId, s.sceneDir, s.sceneEntry, s.sceneProps});
        } else if (s.hasMedia && !s.path.empty()) {
            saved.push_back({s.mon.device, Mode::Media, s.path, s.isVideo, s.hasMedia, s.monitorPaused, s.monitorOccluded,
                             "", "", "", Json::Obj()});
        }
    }
    for (auto& s : slots_) DestroySlot(s);
    slots_.clear();
    monitors_.clear();

    struct Ctx { Engine* e; } ctx{this};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hm, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto* e = reinterpret_cast<Ctx*>(lp)->e;
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoW(hm, &mi)) return TRUE;
        Monitor m;
        m.index = (int)e->monitors_.size();
        m.hmon = hm;
        m.rect = mi.rcMonitor;
        m.workRect = mi.rcWork;
        m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        m.device = mi.szDevice;
        wchar_t name[64];
        swprintf(name, 64, L"显示器 %d", m.index + 1);
        m.name = name;
        e->monitors_.push_back(m);
        return TRUE;
    }, (LPARAM)&ctx);
    std::sort(monitors_.begin(), monitors_.end(), [](const Monitor& a, const Monitor& b) {
        if (a.primary != b.primary) return a.primary;
        if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });
    for (int i = 0; i < (int)monitors_.size(); ++i) monitors_[i].index = i;

    FindDesktopHost(host_);
    for (auto& m : monitors_) {
        Slot s;
        s.mon = m;
        s.hwnd = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kSlotClass, L"",
                                 WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                 m.rect.left, m.rect.top, m.rect.right - m.rect.left, m.rect.bottom - m.rect.top,
                                 nullptr, nullptr, hinst_, nullptr);
        if (!s.hwnd) {
            lastAttachError_ = GetLastError();
            LogEngine("slot CreateWindow failed err=" + std::to_string(lastAttachError_));
            continue;
        }
        if (!AttachSlot(s)) {
            LogEngine("slot AttachSlot failed mode=" + host_.mode + " err=" + std::to_string(lastAttachError_));
            if (s.hwnd && IsWindow(s.hwnd)) DestroyWindow(s.hwnd);
            continue;
        }
        slots_.push_back(std::move(s));
    }
    std::string err;
    for (size_t i = 0; i < slots_.size(); ++i) {
        for (size_t j = 0; j < saved.size(); ++j) {
            if (saved[j].device != slots_[i].mon.device && j != i) continue;
            if (saved[j].device != slots_[i].mon.device && j >= slots_.size()) continue;
            Slot& s = slots_[i];
            s.monitorPaused = saved[j].monitorPaused;
            s.monitorOccluded = saved[j].monitorOccluded;
            if (saved[j].mode == Mode::Scene) {
                ApplyScene(saved[j].sceneId, saved[j].sceneDir, saved[j].sceneEntry, saved[j].sceneProps, s.mon.index, err);
            } else {
                ApplyLocal(saved[j].path, saved[j].isVideo, s.mon.index, err);
            }
            break;
        }
    }
    ReleaseSceneEnvIfUnused();
}

HWND Engine::ResolveInsertAfter() const {
    HWND insertAfter = host_.insertAfter;
    if (insertAfter != HWND_TOP && insertAfter != HWND_BOTTOM && !IsWindow(insertAfter)) {
        insertAfter = HWND_BOTTOM;
    }
    return insertAfter;
}

bool Engine::RecreateSlotHwnd(Slot& s, bool layered) {
    if (s.hwnd && IsWindow(s.hwnd)) {
        ShowWindow(s.hwnd, SW_HIDE);
        DestroyWindow(s.hwnd);
    }
    s.hwnd = nullptr;
    s.attached = nullptr;
    s.hwndGpuDirty = false;
    s.hwndLayered = layered;
    DWORD ex = WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (layered) ex |= WS_EX_LAYERED;
    s.hwnd = CreateWindowExW(ex, kSlotClass, L"",
                             WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                             s.mon.rect.left, s.mon.rect.top,
                             s.mon.rect.right - s.mon.rect.left, s.mon.rect.bottom - s.mon.rect.top,
                             nullptr, nullptr, hinst_, nullptr);
    if (!s.hwnd) {
        lastAttachError_ = GetLastError();
        LogEngine("RecreateSlotHwnd CreateWindow failed err=" + std::to_string(lastAttachError_));
        return false;
    }
    return AttachSlot(s);
}

bool Engine::AttachSlot(Slot& s) {
    if (!s.hwnd) return false;
    if (!host_.parent || !IsWindow(host_.parent) || (host_.defView && !IsWindow(host_.defView))) {
        if (!FindDesktopHost(host_)) {
            lastAttachError_ = ERROR_INVALID_WINDOW_HANDLE;
            return false;
        }
    }
    HWND target = host_.parent;
    if (!target || !IsWindow(target)) {
        lastAttachError_ = ERROR_INVALID_WINDOW_HANDLE;
        return false;
    }

    LONG_PTR st = GetWindowLongPtrW(s.hwnd, GWL_STYLE);
    st &= ~(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    st |= WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    SetWindowLongPtrW(s.hwnd, GWL_STYLE, st);
    LONG_PTR ex = GetWindowLongPtrW(s.hwnd, GWL_EXSTYLE);
    ex &= ~(WS_EX_APPWINDOW | WS_EX_WINDOWEDGE);
    if (s.hwndLayered) ex |= WS_EX_LAYERED;
    else ex &= ~WS_EX_LAYERED;
    ex |= WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    SetWindowLongPtrW(s.hwnd, GWL_EXSTYLE, ex);

    RECT rc = s.mon.rect;
    MapWindowPoints(HWND_DESKTOP, target, (LPPOINT)&rc, 2);
    SetLastError(0);
    SetParent(s.hwnd, target);
    DWORD setParentErr = GetLastError();
    HWND nowParent = GetParent(s.hwnd);
    if (nowParent != target) {
        lastAttachError_ = setParentErr ? setParentErr : ERROR_ACCESS_DENIED;
        LogEngine("AttachSlot SetParent failed mode=" + host_.mode + " err=" + std::to_string(lastAttachError_));
        if (lastAttachError_ == ERROR_ACCESS_DENIED && !uipiAlertSent_) {
            uipiAlertSent_ = true;
            if (attachAlertCb_) {
                attachAlertCb_("检测到进程权限高于资源管理器，请取消“以管理员身份运行”后重启");
            }
        }
        DestroyWindow(s.hwnd);
        s.hwnd = nullptr;
        return false;
    }

    HWND insertAfter = ResolveInsertAfter();
    SetLastError(0);
    if (!SetWindowPos(s.hwnd, insertAfter, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                      SWP_NOACTIVATE | SWP_FRAMECHANGED)) {
        lastAttachError_ = GetLastError();
        LogEngine("AttachSlot SetWindowPos failed err=" + std::to_string(lastAttachError_));
        DestroyWindow(s.hwnd);
        s.hwnd = nullptr;
        return false;
    }
    if (s.hwndLayered) {
        // Win11 24H2/25H2 Raised Desktop Progman carries WS_EX_NOREDIRECTIONBITMAP,
        // so non-layered GDI children are discarded by DWM. WS_EX_LAYERED + LWA_ALPHA(255)
        // gives our static child surface its own DWM-composited bitmap layer just like SHELLDLL_DefView!
        SetLayeredWindowAttributes(s.hwnd, 0, 255, LWA_ALPHA);
    }
    // Disable Win32 input hit-testing on the wallpaper surface and all its child windows
    // (libmpv / WebView2 Chrome_WidgetWin_0) so 100% of left-drag, icon ops, and native
    // Windows right-click context menus pass cleanly to SHELLDLL_DefView / SysListView32.
    EnableWindow(s.hwnd, FALSE);

    lastAttachError_ = 0;
    uipiAlertSent_ = false;
    s.attached = target;
    if (s.mpv) {
        int64_t wid = (int64_t)(intptr_t)s.hwnd;
        if (mpv_set_option_) mpv_set_option_(s.mpv, "wid", MPV_FORMAT_INT64, &wid);
    }
    if (s.sceneCtrl) ResizeSlotScene(s);
    return GetParent(s.hwnd) == target;
}

bool Engine::CreateMpv(Slot& s) {
    if (!s.hwnd || !EnsureMpvLoaded()) return false;
    if (s.mpv) return true;
    const std::string shaderDir = JoinPath(AppDataDir(), "shader_cache");
    EnsureDir(shaderDir);
    struct Tier { const char* name; const char* vo; const char* api; const char* context; const char* hwdec; bool direct3d; };
    const Tier tiers[] = {
        {"d3d11-fast", "gpu", "d3d11", "d3d11", "d3d11va", false},
        {"auto-safe",  "gpu", nullptr, nullptr,  "auto-safe", false},
        {"compat",     "gpu", nullptr, nullptr,  "no", false},
        {"direct3d",   "direct3d", nullptr, nullptr, "no", true},
    };
    for (const auto& tier : tiers) {
        void* ctx = mpv_create_();
        if (!ctx) continue;
        int64_t wid = (int64_t)(intptr_t)s.hwnd;
        mpv_set_option_(ctx, "wid", MPV_FORMAT_INT64, &wid);
        auto opt = [&](const char* k, const char* v) {
            int rc = mpv_set_option_string_(ctx, k, v);
            if (rc < 0) LogEngine("mpv option failed tier=" + std::string(tier.name) +
                                  " key=" + k + " rc=" + std::to_string(rc));
        };
        opt("vo", tier.vo);
        if (tier.api) opt("gpu-api", tier.api);
        if (tier.context) opt("gpu-context", tier.context);
        opt("hwdec", tier.hwdec);
        if (!tier.direct3d) {
            opt("hwdec-codecs", "all");
            opt("hwdec-extra-frames", "4");
            opt("gpu-shader-cache", "yes");
            opt("gpu-shader-cache-dir", shaderDir.c_str());
            opt("scale", "bilinear");
            opt("dscale", "bilinear");
        }
        // v1.0.0: Ultra-lean local streaming memory caps (16MiB forward / 2MiB back / 0.8s readahead).
        opt("cache", "auto");
        opt("demuxer-max-bytes", "16MiB");
        opt("demuxer-max-back-bytes", "2MiB");
        opt("demuxer-readahead-secs", "0.8");
        opt("cache-on-disk", "no");
        opt("hr-seek", "no");
        opt("vd-lavc-dr", "yes");
        opt("vd-lavc-threads", "4");
        opt("sws-fast", "yes");

        opt("keep-open", "yes");
        opt("loop-file", "inf");
        opt("image-display-duration", "inf");
        opt("mute", "yes");
        opt("volume", "0");
        opt("osc", "no");
        opt("osd-level", "0");
        opt("input-default-bindings", "no");
        opt("input-vo-keyboard", "no");
        opt("force-window", "yes");
        opt("terminal", "no");
        opt("config", "no");
        opt("msg-level", "all=no");
        opt("resume-playback", "no");
        opt("save-position-on-quit", "no");
        opt("sub-auto", "no");
        opt("audio-display", "no");
        opt("background-color", "#000000");
        opt("keepaspect", "yes");
        opt("panscan", "1.0");
        int rc = mpv_initialize_(ctx);
        if (rc >= 0) {
            s.mpv = ctx;
            s.hwndGpuDirty = true;
            EnableWindow(s.hwnd, FALSE);
            LogEngine("mpv ready tier=" + std::string(tier.name));
            ApplySlotProps(s);
            return true;
        }
        LogEngine("mpv init failed tier=" + std::string(tier.name) + " rc=" + std::to_string(rc));
        mpv_terminate_destroy_(ctx);
    }
    return false;
}

void Engine::DetachAndDestroySlotMpvAsync(Slot& s) {
    if (!s.mpv) return;
    void* oldMpv = s.mpv;
    s.mpv = nullptr;
    HWND oldHwnd = s.hwnd;
    s.hwnd = nullptr;
    s.attached = nullptr;
    s.hwndGpuDirty = false;
    s.hwndLayered = false;
    if (oldHwnd && IsWindow(oldHwnd)) {
        ShowWindow(oldHwnd, SW_HIDE);
        EnableWindow(oldHwnd, FALSE);
    }
    auto destroyFn = mpv_terminate_destroy_;
    auto counter = pendingMpvDestroys_;
    counter->fetch_add(1);
    std::thread([counter, oldMpv, oldHwnd, destroyFn]() {
        if (destroyFn && oldMpv) {
            try { destroyFn(oldMpv); } catch (...) {}
        }
        if (oldHwnd && IsWindow(oldHwnd)) {
            PostMessageW(oldHwnd, WM_ENGINE_DESTROY_OLD_HWND, 0, 0);
        }
        counter->fetch_sub(1);
    }).detach();
}

void Engine::DestroySlotMpv(Slot& s) {
    if (!s.mpv) return;
    DetachAndDestroySlotMpvAsync(s);
}

void Engine::DestroySlotStatic(Slot& s) {
    if (s.staticBmp) {
        DeleteObject(s.staticBmp);
        s.staticBmp = nullptr;
    }
    s.staticW = 0;
    s.staticH = 0;
}

bool Engine::GetSlotSize(int monitor, int& outW, int& outH) const {
    for (const auto& s : slots_) {
        if (monitor >= 0 && s.mon.index != monitor) continue;
        outW = std::max(1, (int)(s.mon.rect.right - s.mon.rect.left));
        outH = std::max(1, (int)(s.mon.rect.bottom - s.mon.rect.top));
        return true;
    }
    return false;
}

bool Engine::DecodeStaticImageToBuffer(const std::string& path, int dstW, int dstH,
                                       const std::string& fit, double brightness, double contrast,
                                       double saturation, DecodedStaticImage& out, double hue) {
    if (path.empty() || dstW <= 0 || dstH <= 0 || !FileExists(path)) return false;
    HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needUninit = SUCCEEDED(coHr);

    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) {
        if (needUninit) CoUninitialize();
        return false;
    }

    bool ok = false;
    IWICBitmapDecoder* dec = nullptr;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(W(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
        IWICBitmapFrameDecode* frame = nullptr;
        if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
            UINT srcW = 0, srcH = 0;
            if (SUCCEEDED(frame->GetSize(&srcW, &srcH)) && srcW > 0 && srcH > 0) {
                int drawW = dstW, drawH = dstH, offX = 0, offY = 0;
                if (fit == "stretch") {
                    drawW = dstW; drawH = dstH;
                } else if (fit == "contain") {
                    double sc = std::min((double)dstW / (double)srcW, (double)dstH / (double)srcH);
                    drawW = std::max(1, (int)std::lround(srcW * sc));
                    drawH = std::max(1, (int)std::lround(srcH * sc));
                    offX = (dstW - drawW) / 2;
                    offY = (dstH - drawH) / 2;
                } else {
                    double sc = std::max((double)dstW / (double)srcW, (double)dstH / (double)srcH);
                    drawW = std::max(1, (int)std::lround(srcW * sc));
                    drawH = std::max(1, (int)std::lround(srcH * sc));
                    offX = (dstW - drawW) / 2;
                    offY = (dstH - drawH) / 2;
                }

                IWICBitmapScaler* scaler = nullptr;
                IWICFormatConverter* conv = nullptr;
                if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler &&
                    SUCCEEDED(scaler->Initialize(frame, (UINT)drawW, (UINT)drawH, WICBitmapInterpolationModeFant)) &&
                    SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv &&
                    SUCCEEDED(conv->Initialize(scaler, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {

                    std::vector<uint8_t> scaled((size_t)drawW * (size_t)drawH * 4);
                    if (SUCCEEDED(conv->CopyPixels(nullptr, (UINT)(drawW * 4), (UINT)scaled.size(), scaled.data()))) {
                        out.dstW = dstW;
                        out.dstH = dstH;
                        out.fit = fit;
                        out.brightness = brightness;
                        out.contrast = contrast;
                        out.saturation = saturation;
                        out.hue = hue;
                        out.bgra.assign((size_t)dstW * (size_t)dstH * 4, 0);
                        uint8_t* dstBuf = out.bgra.data();
                        const bool hasHue = std::abs(hue) > 0.5;
                        const bool hasColor = (std::abs(brightness) > 0.5 || std::abs(contrast) > 0.5 ||
                                               std::abs(saturation) > 0.5 || hasHue);
                        const double bOff = brightness * 2.55;
                        const double cMul = (contrast >= 0.0) ? (1.0 + contrast / 100.0) : std::max(0.05, 1.0 + contrast / 120.0);
                        const double sMul = std::max(0.0, 1.0 + saturation / 100.0);
                        const double rad = hue * 3.14159265358979323846 / 180.0;
                        const double cosA = std::cos(rad), sinA = std::sin(rad);

                        int yStart = std::max(0, offY);
                        int yEnd = std::min(dstH, offY + drawH);
                        int xStart = std::max(0, offX);
                        int xEnd = std::min(dstW, offX + drawW);
                        for (int y = yStart; y < yEnd; ++y) {
                            int sy = y - offY;
                            const uint8_t* sp = scaled.data() + ((size_t)sy * (size_t)drawW + (size_t)(xStart - offX)) * 4;
                            uint8_t* dp = dstBuf + ((size_t)y * (size_t)dstW + (size_t)xStart) * 4;
                            int count = xEnd - xStart;
                            if (!hasColor) {
                                std::memcpy(dp, sp, (size_t)count * 4);
                            } else {
                                for (int x = 0; x < count; ++x) {
                                    double bb = sp[0], gg = sp[1], rr = sp[2];
                                    rr = (rr - 128.0) * cMul + 128.0 + bOff;
                                    gg = (gg - 128.0) * cMul + 128.0 + bOff;
                                    bb = (bb - 128.0) * cMul + 128.0 + bOff;
                                    if (std::abs(saturation) > 0.5) {
                                        double lum = 0.299 * rr + 0.587 * gg + 0.114 * bb;
                                        rr = lum + (rr - lum) * sMul;
                                        gg = lum + (gg - lum) * sMul;
                                        bb = lum + (bb - lum) * sMul;
                                    }
                                    if (hasHue) {
                                        double Y = 0.299 * rr + 0.587 * gg + 0.114 * bb;
                                        double I = 0.595716 * rr - 0.274453 * gg - 0.321263 * bb;
                                        double Q = 0.211456 * rr - 0.522591 * gg + 0.311135 * bb;
                                        double I2 = I * cosA - Q * sinA;
                                        double Q2 = I * sinA + Q * cosA;
                                        rr = Y + 0.9563 * I2 + 0.6210 * Q2;
                                        gg = Y - 0.2721 * I2 - 0.6474 * Q2;
                                        bb = Y - 1.1070 * I2 + 1.7046 * Q2;
                                    }
                                    dp[0] = (uint8_t)std::clamp((int)std::lround(bb), 0, 255);
                                    dp[1] = (uint8_t)std::clamp((int)std::lround(gg), 0, 255);
                                    dp[2] = (uint8_t)std::clamp((int)std::lround(rr), 0, 255);
                                    dp[3] = 255;
                                    sp += 4;
                                    dp += 4;
                                }
                            }
                        }
                        ok = true;
                    }
                }
                if (conv) conv->Release();
                if (scaler) scaler->Release();
            }
            frame->Release();
        }
        dec->Release();
    }
    wic->Release();
    if (needUninit) CoUninitialize();
    return ok;
}

bool Engine::RenderSlotStatic(Slot& s, const DecodedStaticImage* predecoded) {
    DestroySlotStatic(s);
    if (!s.hwnd || s.path.empty() || !FileExists(s.path)) return false;
    RECT rc{};
    GetClientRect(s.hwnd, &rc);
    int dstW = std::max(1, (int)(rc.right - rc.left));
    int dstH = std::max(1, (int)(rc.bottom - rc.top));
    LogEngine("static render begin " + std::to_string(dstW) + "x" + std::to_string(dstH) + " fit=" + fit_ + " file=" + s.path);

    DecodedStaticImage localDecoded;
    const DecodedStaticImage* src = nullptr;
    if (predecoded && predecoded->dstW == dstW && predecoded->dstH == dstH &&
        predecoded->bgra.size() == (size_t)dstW * (size_t)dstH * 4 &&
        predecoded->fit == fit_ &&
        std::abs(predecoded->brightness - brightness_) < 0.5 &&
        std::abs(predecoded->contrast - contrast_) < 0.5 &&
        std::abs(predecoded->saturation - saturation_) < 0.5 &&
        std::abs(predecoded->hue - hue_) < 0.5) {
        src = predecoded;
    } else if (DecodeStaticImageToBuffer(s.path, dstW, dstH, fit_, brightness_, contrast_, saturation_, localDecoded, hue_)) {
        src = &localDecoded;
    }
    if (!src) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dstW;
    bmi.bmiHeader.biHeight = -dstH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HBITMAP hbmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!hbmp || !bits) {
        if (hbmp) DeleteObject(hbmp);
        return false;
    }
    std::memcpy(bits, src->bgra.data(), src->bgra.size());
    s.staticBmp = hbmp;
    s.staticW = dstW;
    s.staticH = dstH;

    HWND insertAfter = ResolveInsertAfter();
    if (s.hwndLayered) {
        SetLayeredWindowAttributes(s.hwnd, 0, 255, LWA_ALPHA);
    }
    ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(s.hwnd, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    EnableWindow(s.hwnd, FALSE);
    RedrawWindow(s.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    LogEngine("static render ok " + std::to_string(dstW) + "x" + std::to_string(dstH) +
              " visible=" + std::to_string(IsWindowVisible(s.hwnd) ? 1 : 0) +
              " layered=" + std::to_string(s.hwndLayered ? 1 : 0) +
              " parent=" + std::to_string((unsigned long long)(uintptr_t)GetParent(s.hwnd)) +
              " bmp=1");
    return true;
}

void Engine::PaintSlotStatic(HWND hwnd, HDC dc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    for (const auto& s : slots_) {
        if (hwnd == s.scenePoster && !s.posterImage.bgra.empty()) {
            const auto& image = s.posterImage;
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = image.dstW;
            bmi.bmiHeader.biHeight = -image.dstH;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, 0, 0, rc.right, rc.bottom, 0, 0, image.dstW, image.dstH,
                          image.bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            return;
        }
        if (s.hwnd != hwnd && s.stillHwnd != hwnd) continue;
        if (s.staticBmp && (s.mode == Mode::Static || s.sceneDeepSleeping || s.stillHwnd == hwnd)) {
            HDC memDc = CreateCompatibleDC(dc);
            if (memDc) {
                HGDIOBJ old = SelectObject(memDc, s.staticBmp);
                int w = std::max(1, (int)(rc.right - rc.left));
                int h = std::max(1, (int)(rc.bottom - rc.top));
                if (s.staticW == w && s.staticH == h) {
                    BitBlt(dc, 0, 0, s.staticW, s.staticH, memDc, 0, 0, SRCCOPY);
                } else {
                    SetStretchBltMode(dc, HALFTONE);
                    StretchBlt(dc, 0, 0, w, h, memDc, 0, 0, s.staticW, s.staticH, SRCCOPY);
                }
                SelectObject(memDc, old);
                DeleteDC(memDc);
                return;
            }
        }
        break;
    }
    HBRUSH br = CreateSolidBrush(RGB(10, 14, 22));
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

void Engine::DestroySlotStillHwnd(Slot& s) {
    if (s.stillHwnd) {
        if (IsWindow(s.stillHwnd)) DestroyWindow(s.stillHwnd);
        s.stillHwnd = nullptr;
    }
}

// Studio saves replace the entry at the same path. Compare metadata without reading large HTML assets.
static bool ReadSceneEntryStamp(const std::string& path, uint64_t& writeTime, uint64_t& size) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(W(path).c_str(), GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        writeTime = size = 0;
        return false;
    }
    writeTime = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    size = (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    return true;
}

// Only our four local scenes promise an explicit draw notification. Keep the
// canvas/HTML fallback for third-party scenes, including copies with a similar ID.
static bool HasSceneDrawSignal(const std::string& id, const std::string& dir) {
    return (id == "attic-white-cat" || id == "bakery-orange-cat" || id == "koi-pond" || id == "zen-pavilion") &&
           Lower(dir) == Lower(JoinPath(JoinPath(ExeDir(), "scenes"), id));
}

void Engine::ClearScenePoster(Slot& s) {
    if (s.scenePoster && IsWindow(s.scenePoster)) DestroyWindow(s.scenePoster);
    s.scenePoster = nullptr;
    s.posterImage = {};
}

void Engine::ShowScenePoster(Slot& s, const std::string& id, const std::string& dir) {
    // A separate disabled child covers cold startup, with no changes to the
    // system wallpaper, previous still frame, or Explorer's hit-testing.
    if (!HasSceneDrawSignal(id, dir)) {
        ClearScenePoster(s);
        return;
    }
    const int w = std::max(1L, s.mon.rect.right - s.mon.rect.left);
    const int h = std::max(1L, s.mon.rect.bottom - s.mon.rect.top);
    const double scale = std::min(1.0, 960.0 / std::max(w, h));
    DecodedStaticImage img;
    if (!DecodeStaticImageToBuffer(JoinPath(dir, "thumb.jpg"),
        std::max(1, (int)std::lround(w * scale)), std::max(1, (int)std::lround(h * scale)),
        "cover", 0, 0, 0, img)) {
        ClearScenePoster(s);
        return;
    }
    if (!s.scenePoster || !IsWindow(s.scenePoster)) {
        Slot cover;
        cover.mon = s.mon;
        if (!RecreateSlotHwnd(cover, true)) {
            if (cover.hwnd && IsWindow(cover.hwnd)) DestroyWindow(cover.hwnd);
            return;
        }
        s.scenePoster = cover.hwnd;
    }
    s.posterImage = std::move(img);
    SetWindowPos(s.scenePoster, ResolveInsertAfter(), 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(s.scenePoster, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

void Engine::DestroySlotScene(Slot& s, bool keepPoster) {
    if (!keepPoster) ClearScenePoster(s);
    s.sceneStartedAt = 0;
    s.sceneGen = ++nextSceneGen_;
    ResetHardwareSlot(s);
    s.health.retryAt = s.health.loadingAt = 0;
    s.sceneCreating = false;
    s.sceneReady = false;
    s.sceneSuspended = false;
    s.sceneDeepSleeping = false;
    s.sceneDeepSleepPending = false;
    s.sceneCapturing = false;
    s.sceneAwaitingFirstFrame = false;
    s.sceneFirstFrameReceived = false;
    s.sceneCaptureStartedAt = 0;
    s.sceneNavDoneAt = 0;
    s.sceneCaptureFails = 0;
    s.scenePausedSince = 0;
    s.sceneResumeReqAt = 0;
    s.sceneActualFps = 0.0;
    s.sceneFpsAt = 0;
    s.pendingSceneMsgs.clear();
    DestroySlotStillHwnd(s);
    if (s.sceneCtrl) {
        auto* c = static_cast<ICoreWebView2Controller*>(s.sceneCtrl);
        c->put_IsVisible(FALSE);
        c->Close();
        c->Release();
        s.sceneCtrl = nullptr;
    }
    if (s.sceneWebView) {
        static_cast<ICoreWebView2*>(s.sceneWebView)->Release();
        s.sceneWebView = nullptr;
    }
    s.sceneId.clear();
    s.sceneDir.clear();
    s.sceneEntry.clear();
    s.sceneEntryWriteTime = s.sceneEntrySize = 0;
    s.sceneProps = Json::Obj();
}

void Engine::FailSlotScene(Slot& s, const std::string& reason) {
    LogEngine("FailSlotScene monitor=" + std::to_string(s.mon.index) + " reason=" + reason);
    DestroySlotScene(s);
    s.mode = Mode::Media;
    s.hasMedia = false;
    if (s.hwnd && IsWindow(s.hwnd)) ShowWindow(s.hwnd, SW_HIDE);
    ReleaseSceneEnvIfUnused();
    if (sceneErrorCb_) sceneErrorCb_(reason);
}

void Engine::ReleaseSceneEnvIfUnused() {
    for (const auto& s : slots_) {
        // Allow releasing WebView2_Scene env when all Scene slots are deep-sleeping with frozen still frames!
        if (s.sceneCtrl || s.sceneWebView || s.sceneCreating) return;
        if (s.mode == Mode::Scene && !s.sceneDeepSleeping) return;
    }
    if (sceneEnv_) {
        static_cast<ICoreWebView2Environment*>(sceneEnv_)->Release();
        sceneEnv_ = nullptr;
    }
    sceneEnvCreating_ = false;
    TrimProcessMemory();
}

static bool DecodePngStreamToHbitmap(IStream* stm, int dstW, int dstH, HBITMAP& outBmp, int& outW, int& outH) {
    if (!stm || dstW <= 0 || dstH <= 0) return false;
    LARGE_INTEGER zero{};
    stm->Seek(zero, STREAM_SEEK_SET, nullptr);
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic)
        return false;
    bool ok = false;
    IWICBitmapDecoder* dec = nullptr;
    if (SUCCEEDED(wic->CreateDecoderFromStream(stm, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && dec) {
        IWICBitmapFrameDecode* frame = nullptr;
        if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
            UINT iw = 0, ih = 0;
            frame->GetSize(&iw, &ih);
            IWICBitmapSource* src = frame;
            IWICBitmapScaler* scaler = nullptr;
            if ((int)iw != dstW || (int)ih != dstH) {
                if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler &&
                    SUCCEEDED(scaler->Initialize(frame, (UINT)dstW, (UINT)dstH, WICBitmapInterpolationModeFant))) {
                    src = scaler;
                }
            }
            IWICFormatConverter* conv = nullptr;
            if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv &&
                SUCCEEDED(conv->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = dstW;
                bmi.bmiHeader.biHeight = -dstH;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                void* bits = nullptr;
                HDC screenDc = GetDC(nullptr);
                HBITMAP hbmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                ReleaseDC(nullptr, screenDc);
                if (hbmp && bits) {
                    if (SUCCEEDED(conv->CopyPixels(nullptr, (UINT)(dstW * 4), (UINT)(dstW * dstH * 4), (BYTE*)bits))) {
                        outBmp = hbmp; outW = dstW; outH = dstH; ok = true;
                    } else {
                        DeleteObject(hbmp);
                    }
                }
            }
            if (conv) conv->Release();
            if (scaler) scaler->Release();
            frame->Release();
        }
        dec->Release();
    }
    wic->Release();
    return ok;
}

void Engine::EnterSlotSceneDeepSleep(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || !s.sceneReady || !s.sceneWebView || s.sceneDeepSleeping || s.sceneCapturing) return;
    if (s.sceneCaptureFails >= 3) return; // Bounded retries: stay in light pause until user resumes
    s.sceneCapturing = true;
    s.sceneCaptureStartedAt = GetTickCount64();
    if (TestHookEnabled("CCWALL_TEST_FAIL_SCENE_CAPTURE")) {
        OnSceneStillCaptured(slotIndex, s.sceneGen, E_FAIL, nullptr);
        return;
    }
    IStream* stm = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stm)) || !stm) {
        s.sceneCapturing = false;
        s.sceneCaptureStartedAt = 0;
        s.sceneCaptureFails++;
        LogEngine("scene_deep_sleep_capture_failed monitor=" + std::to_string(s.mon.index) +
                  " reason=stream_alloc fails=" + std::to_string(s.sceneCaptureFails));
        return;
    }
    auto* wv = static_cast<ICoreWebView2*>(s.sceneWebView);
    auto* ch = new SceneCaptureHandler(slotIndex, s.sceneGen, stm);
    HRESULT hr = wv->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stm, ch);
    ch->Release();
    stm->Release();
    if (FAILED(hr)) {
        s.sceneCapturing = false;
        s.sceneCaptureStartedAt = 0;
        s.sceneCaptureFails++;
        LogEngine("scene_deep_sleep_capture_failed monitor=" + std::to_string(s.mon.index) +
                  " hr=" + std::to_string((long long)hr) + " fails=" + std::to_string(s.sceneCaptureFails));
    }
}

void Engine::OnSceneStillCaptured(int slotIndex, uint64_t gen, HRESULT hr, void* streamPtr) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen || !s.sceneCapturing) return;
    s.sceneCapturing = false;
    s.sceneCaptureStartedAt = 0;
    const bool stillPaused = paused_ || s.monitorPaused || globalOccluded_ || s.monitorOccluded;
    if (!stillPaused) return; // Resumed while capturing!

    RECT rc{};
    if (s.hwnd) GetClientRect(s.hwnd, &rc);
    int dstW = std::max(1, (int)(rc.right - rc.left));
    int dstH = std::max(1, (int)(rc.bottom - rc.top));
    bool decodedOk = false;
    if (SUCCEEDED(hr) && streamPtr && !TestHookEnabled("CCWALL_TEST_FAIL_SCENE_DECODE")) {
        HBITMAP hbmp = nullptr;
        int bw = 0, bh = 0;
        if (DecodePngStreamToHbitmap(static_cast<IStream*>(streamPtr), dstW, dstH, hbmp, bw, bh) && hbmp) {
            DestroySlotStatic(s);
            s.staticBmp = hbmp;
            s.staticW = bw;
            s.staticH = bh;
            decodedOk = true;
        }
    }
    if (!decodedOk || !s.staticBmp) {
        s.sceneDeepSleepPending = false;
        s.sceneCaptureFails++;
        LogEngine("scene_deep_sleep_capture_failed monitor=" + std::to_string(s.mon.index) +
                  " scene=" + s.sceneId + " hr=" + std::to_string((long long)hr) +
                  " decoded=" + std::to_string(decodedOk ? 1 : 0) +
                  " fails=" + std::to_string(s.sceneCaptureFails) + " action=stay_light_pause");
        return;
    }
    s.sceneCaptureFails = 0;
    // Defer WebView2 Close/Release & HWND swap out of WebView2's COM callback stack to Engine::Tick()!
    s.sceneDeepSleepPending = true;
}

void Engine::FinishSlotSceneDeepSleep(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || !s.sceneDeepSleepPending) return;
    s.sceneDeepSleepPending = false;
    const bool stillPaused = paused_ || s.monitorPaused || globalOccluded_ || s.monitorOccluded;
    if (!stillPaused) return;
    if (!s.staticBmp) {
        LogEngine("scene_deep_sleep_aborted_no_still monitor=" + std::to_string(s.mon.index));
        return;
    }

    // Release Scene WebView2 controller/webview cleanly outside any WebView2 callback frame!
    s.sceneGen = ++nextSceneGen_;
    ResetHardwareSlot(s);
    s.sceneCreating = false;
    s.sceneReady = false;
    s.sceneSuspended = false;
    s.sceneActualFps = 0.0;
    s.sceneFpsAt = GetTickCount64();
    s.pendingSceneMsgs.clear();
    if (s.sceneCtrl) {
        auto* c = static_cast<ICoreWebView2Controller*>(s.sceneCtrl);
        c->put_IsVisible(FALSE);
        c->Close();
        c->Release();
        s.sceneCtrl = nullptr;
    }
    if (s.sceneWebView) {
        static_cast<ICoreWebView2*>(s.sceneWebView)->Release();
        s.sceneWebView = nullptr;
    }
    s.sceneDeepSleeping = true;
    // Paint frozen still frame on a WS_EX_LAYERED HWND so Win11 Raised Progman keeps it 100% visible!
    if (s.staticBmp) {
        RecreateSlotHwnd(s, true);
        HWND insertAfter = ResolveInsertAfter();
        SetLayeredWindowAttributes(s.hwnd, 0, 255, LWA_ALPHA);
        ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(s.hwnd, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        EnableWindow(s.hwnd, FALSE);
        RedrawWindow(s.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
    ReleaseSceneEnvIfUnused();
    LogEngine("scene_deep_sleep monitor=" + std::to_string(s.mon.index) + " scene=" + s.sceneId +
              " hasStill=" + std::to_string(s.staticBmp ? 1 : 0));
}

void Engine::WakeSlotSceneFromDeepSleep(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    s.sceneDeepSleepPending = false;
    if (s.mode != Mode::Scene || !s.sceneDeepSleeping) return;
    s.sceneDeepSleeping = false;
    s.sceneFirstFrameReceived = false;
    s.sceneAwaitingFirstFrame = false;
    s.scenePausedSince = 0;
    s.sceneResumeReqAt = GetTickCount64();
    s.sceneGen = ++nextSceneGen_;
    ResetHardwareSlot(s);

    // Keep the currently visible frozen layered HWND alive as s.stillHwnd while new WebView2 initializes!
    DestroySlotStillHwnd(s);
    if (s.staticBmp && s.hwnd && IsWindow(s.hwnd) && s.hwndLayered) {
        s.stillHwnd = s.hwnd;
        s.hwnd = nullptr;
        s.hwndLayered = false;
        s.hwndGpuDirty = false;
    }
    RecreateSlotHwnd(s, false);
    if (s.hwnd) ShowWindow(s.hwnd, SW_HIDE); // Hidden until OnSceneNavigationDone swaps cleanly!
    StartSlotSceneWebView(slotIndex);
    LogEngine("scene_wake_start monitor=" + std::to_string(s.mon.index) + " scene=" + s.sceneId);
}

void Engine::OnSceneWebMessage(int slotIndex, uint64_t gen, const std::string& raw) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen) return;
    bool ok = false;
    Json j = Json::Parse(raw, &ok);
    if (!ok || !j.isObj()) return;
    if (j.Bool("__ccwallFrameReady", false)) {
        RememberHardwareDocument(s, j);
        s.sceneFirstFrameReceived = true;
        if (s.sceneAwaitingFirstFrame) {
            RevealSlotSceneReady(slotIndex, "frame_ready");
        }
        return;
    }
    if (j.Bool("__pondEdit", false) && pondSettingsCb_ && s.sceneId == "koi-pond"
        && Lower(s.sceneDir) == Lower(JoinPath(JoinPath(ExeDir(), "scenes"), "koi-pond"))) {
        auto value = j.Str("settings", "");
        if (!value.empty() && value.size() < 16384 && Json::Parse(value, &ok).isObj() && ok)
            pondSettingsCb_(value, s.mon.index, j.Num("rate",0)==60 ? 60 : j.Num("rate",0)==30 ? 30 : 0);
        return;
    }
    if (j.Bool("__ccwallPerf", false)) {
        const Json* fps = j.Get("fps");
        if (!fps || fps->type != Json::NUM || !std::isfinite(fps->n)) return;
        // Preserve legacy diagnostic FPS (including Canvas fallback). The
        // hardware API uses only explicit fresh drawing telemetry.
        s.sceneActualFps = std::clamp(fps->n, 0.0, 240.0);
        s.sceneFpsAt = GetTickCount64();
        const Json* measured = j.Get("drawMeasured");
        if (RememberHardwareDocument(s, j)) {
            if (measured && measured->type == Json::BOOL && measured->b &&
                fps->n >= 0.0 && fps->n <= 240.0 && HardwareActive(s)) {
                s.sceneDrawFps = fps->n;
                s.sceneDrawFpsAt = s.sceneFpsAt;
            } else {
                s.sceneDrawFpsAt = 0;
            }
        }
    }
}

void Engine::RevealSlotSceneReady(int slotIndex, const char* source) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || !s.sceneReady) return;
    s.sceneAwaitingFirstFrame = false;
    s.sceneNavDoneAt = 0;
    if (s.hwnd && IsWindow(s.hwnd)) {
        HWND insertAfter = ResolveInsertAfter();
        ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(s.hwnd, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        EnableWindow(s.hwnd, FALSE);
    }
    if (s.sceneCtrl) ResizeSlotScene(s);
    if (s.stillHwnd) {
        DestroySlotStillHwnd(s);
        DestroySlotStatic(s);
    }
    ClearScenePoster(s);
    if (s.sceneStartedAt) {
        LogEngine("scene_visible monitor=" + std::to_string(s.mon.index) + " scene=" + s.sceneId +
                  " elapsed_ms=" + std::to_string(GetTickCount64() - s.sceneStartedAt) +
                  " via=" + std::string(source ? source : "unknown"));
        s.sceneStartedAt = 0;
    }
    if (s.sceneResumeReqAt > 0) {
        LogEngine("scene_resumed monitor=" + std::to_string(s.mon.index) + " scene=" + s.sceneId +
                  " elapsed_ms=" + std::to_string(GetTickCount64() - s.sceneResumeReqAt) +
                  " via=" + std::string(source ? source : "unknown"));
        s.sceneResumeReqAt = 0;
    }
}

void Engine::DestroySlot(Slot& s) {
    DestroySlotScene(s);
    DestroySlotMpv(s);
    DestroySlotStatic(s);
    if (s.hwnd && IsWindow(s.hwnd)) DestroyWindow(s.hwnd);
    s.hwnd = nullptr;
    s.attached = nullptr;
}

void Engine::EnsureSceneEnv() {
    if (sceneEnv_ || sceneEnvCreating_) return;
    sceneEnvCreating_ = true;
    if (!sceneLoader_) {
        std::wstring dll = W(JoinPath(ExeDir(), "WebView2Loader.dll"));
        sceneLoader_ = LoadLibraryW(dll.c_str());
        if (!sceneLoader_) sceneLoader_ = LoadLibraryW(L"WebView2Loader.dll");
    }
    if (!sceneLoader_) {
        sceneEnvCreating_ = false;
        LogEngine("Scene WebView2Loader.dll load failed");
        for (auto& s : slots_) if (s.mode == Mode::Scene) FailSlotScene(s, "未找到 WebView2Loader.dll，无法启动互动壁纸");
        return;
    }
    using Fn = HRESULT (STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                          ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    auto create = (Fn)GetProcAddress(sceneLoader_, "CreateCoreWebView2EnvironmentWithOptions");
    if (!create) {
        sceneEnvCreating_ = false;
        LogEngine("Scene CreateCoreWebView2EnvironmentWithOptions missing");
        for (auto& s : slots_) if (s.mode == Mode::Scene) FailSlotScene(s, "WebView2 Runtime 接口不可用");
        return;
    }
    std::string sceneDataDir = JoinPath(AppDataDir(), "WebView2_Scene");
    EnsureDir(sceneDataDir);

    // P0 fix: never pass a hand-rolled ICoreWebView2EnvironmentOptions with nullptr version (causes E_INVALIDARG)!
    // Save/set/restore WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS identically to main WebView2.
    wchar_t prevArgs[2048] = {0};
    const DWORD prevLen = GetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", prevArgs, 2048);
    const std::wstring sceneArgs =
        L"--js-flags=--max-old-space-size=128 --renderer-process-limit=1 "
        L"--disable-background-networking --disable-extensions "
        L"--disable-features=Translate,BackForwardCache,MediaRouter,OptimizationHints "
        L"--autoplay-policy=no-user-gesture-required";
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", sceneArgs.c_str());
    auto* handler = new SceneEnvHandler();
    HRESULT hr = create(nullptr, W(sceneDataDir).c_str(), nullptr, handler);
    if (prevLen > 0) SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", prevArgs);
    else SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", nullptr);

    if (FAILED(hr)) {
        sceneEnvCreating_ = false;
        LogEngine("Scene CreateCoreWebView2EnvironmentWithOptions failed hr=" + std::to_string((long long)hr));
        for (auto& s : slots_) {
            if (s.mode == Mode::Scene)
                FailSlotScene(s, "互动壁纸引擎创建失败（hr=" + std::to_string((long long)hr) + "），已自动恢复桌面");
        }
    }
}

void Engine::OnSceneEnvReady(HRESULT hr, void* envPtr) {
    sceneEnvCreating_ = false;
    if (FAILED(hr) || !envPtr) {
        LogEngine("OnSceneEnvReady failed hr=" + std::to_string((long long)hr));
        for (auto& s : slots_) {
            if (s.mode == Mode::Scene)
                FailSlotScene(s, "互动壁纸环境初始化失败（hr=" + std::to_string((long long)hr) + "），已自动恢复桌面");
        }
        return;
    }
    auto* env = static_cast<ICoreWebView2Environment*>(envPtr);
    sceneEnv_ = env;
    env->AddRef();
    bool anyScene = false;
    for (int i = 0; i < (int)slots_.size(); ++i) {
        if (slots_[i].mode == Mode::Scene && slots_[i].sceneCreating && !slots_[i].health.retryAt && !slots_[i].sceneCtrl) {
            anyScene = true;
            StartSlotSceneWebView(i);
        }
    }
    if (!anyScene) ReleaseSceneEnvIfUnused();
}

void Engine::StartSlotSceneWebView(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || !s.hwnd || !IsWindow(s.hwnd)) return;
    s.health.loadingAt = GetTickCount64();
    if (!sceneEnv_) {
        s.sceneCreating = true;
        EnsureSceneEnv();
        return;
    }
    s.sceneCreating = true;
    uint64_t gen = s.sceneGen;
    auto* env = static_cast<ICoreWebView2Environment*>(sceneEnv_);
    auto* handler = new SceneCtrlHandler(slotIndex, gen);
    HRESULT hr = env->CreateCoreWebView2Controller(s.hwnd, handler);
    if (FAILED(hr)) {
        LogEngine("Scene CreateCoreWebView2Controller failed hr=" + std::to_string((long long)hr));
        FailSlotScene(s, "创建互动壁纸渲染容器失败（hr=" + std::to_string((long long)hr) + "），已自动恢复桌面");
    }
}

void Engine::ResizeSlotScene(Slot& s) {
    if (!s.sceneCtrl || !s.hwnd) return;
    RECT rc{};
    GetClientRect(s.hwnd, &rc);
    static_cast<ICoreWebView2Controller*>(s.sceneCtrl)->put_Bounds(rc);
}

void Engine::OnSceneControllerReady(int slotIndex, uint64_t gen, HRESULT hr, void* ctrlPtr) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) {
        if (ctrlPtr) static_cast<ICoreWebView2Controller*>(ctrlPtr)->Close();
        return;
    }
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen) {
        if (ctrlPtr) static_cast<ICoreWebView2Controller*>(ctrlPtr)->Close();
        return;
    }
    if (FAILED(hr) || !ctrlPtr) {
        FailSlotScene(s, "互动壁纸渲染器初始化失败（hr=" + std::to_string((long long)hr) + "），已自动恢复桌面");
        return;
    }
    auto* ctrl = static_cast<ICoreWebView2Controller*>(ctrlPtr);
    s.sceneCreating = false;
    s.sceneCtrl = ctrl;
    s.hwndGpuDirty = true;
    ctrl->AddRef();
    if (s.hwnd) EnableWindow(s.hwnd, FALSE);
    ICoreWebView2* wv = nullptr;
    if (FAILED(ctrl->get_CoreWebView2(&wv)) || !wv) {
        FailSlotScene(s, "无法获取互动壁纸 WebView 实例，已自动恢复桌面");
        return;
    }
    s.sceneWebView = wv;

    ICoreWebView2Controller2* c2 = nullptr;
    if (SUCCEEDED(ctrl->QueryInterface(__uuidof(ICoreWebView2Controller2), (void**)&c2)) && c2) {
        COREWEBVIEW2_COLOR bg{255, 16, 42, 48};
        c2->put_DefaultBackgroundColor(bg);
        c2->Release();
    }
    ICoreWebView2Settings* st = nullptr;
    if (SUCCEEDED(wv->get_Settings(&st)) && st) {
        st->put_IsStatusBarEnabled(FALSE);
        st->put_AreDefaultContextMenusEnabled(FALSE);
        st->put_IsZoomControlEnabled(FALSE);
        st->put_AreDevToolsEnabled(FALSE);
        st->put_IsBuiltInErrorPageEnabled(FALSE);
        st->Release();
    }
    ICoreWebView2_3* wv3 = nullptr;
    if (SUCCEEDED(wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
        wv3->SetVirtualHostNameToFolderMapping(L"scene.ccwall.local", W(s.sceneDir).c_str(),
                                               COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->Release();
    }
    const bool explicitDraw = HasSceneDrawSignal(s.sceneId, s.sceneDir);
    std::wstring bootstrap = explicitDraw ? L"window.__ccwallWaitForDraw=true;\n" : L"";
    bootstrap += kSceneSdkBootstrap;
    wv->AddScriptToExecuteOnDocumentCreated(bootstrap.c_str(), nullptr);
    auto* nsh = new SceneNavStartingHandler(slotIndex, gen);
    EventRegistrationToken tok{};
    wv->add_NavigationStarting(nsh, &tok);
    nsh->Release();
    auto* nwh = new SceneNewWindowHandler();
    wv->add_NewWindowRequested(nwh, &tok);
    nwh->Release();
    auto* nh = new SceneNavHandler(slotIndex, gen);
    wv->add_NavigationCompleted(nh, &tok);
    nh->Release();
    auto* pfh = new SceneProcessFailedHandler(slotIndex, gen);
    wv->add_ProcessFailed(pfh, &tok);
    pfh->Release();
    auto* wmh = new SceneWebMessageHandler(slotIndex, gen);
    wv->add_WebMessageReceived(wmh, &tok);
    wmh->Release();

    ResizeSlotScene(s);
    // Keep hidden until NavigationCompleted so user never sees a blank/black flash!
    ctrl->put_IsVisible(TRUE);

    std::string entry = s.sceneEntry.empty() ? "index.html" : s.sceneEntry;
    entry = ReplaceAll(entry, "\\", "/");
    while (!entry.empty() && entry[0] == '/') entry.erase(entry.begin());
    std::string url = "https://scene.ccwall.local/" + entry;
    ReadSceneEntryStamp(JoinPath(s.sceneDir, entry), s.sceneEntryWriteTime, s.sceneEntrySize);
    wv->Navigate(W(url).c_str());
    LogEngine("Scene navigate monitor=" + std::to_string(s.mon.index) + " url=" + url);
}

void Engine::OnSceneNavigationStarting(int slotIndex, uint64_t gen, uint64_t navigationId, bool localDocument) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen) return;
    if (!s.hardwareNavPending || s.hardwareNavigationId != navigationId) {
        s.hardwareGeneration = ++nextHardwareGeneration_;
        s.hardwareNavigationId = navigationId;
        s.hardwareNavPending = true;
        if (!s.hardwareDocumentToken.empty()) s.hardwarePreviousDocumentToken = s.hardwareDocumentToken;
        s.hardwareDocumentToken.clear();
        s.sceneDrawFpsAt = 0;
    }
    s.hardwareLocalDocument = localDocument;
}

void Engine::OnSceneNavigationDone(int slotIndex, uint64_t gen, bool navOk, uint64_t navigationId) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen || !s.sceneWebView) return;
    if (navigationId && s.hardwareNavigationId && navigationId != s.hardwareNavigationId) return;
    s.hardwareNavPending = false;
    s.sceneDrawFpsAt = 0;
    if (!navOk) {
        LogEngine("scene_nav_failed monitor=" + std::to_string(s.mon.index) + " scene=" + s.sceneId +
                  " hasStill=" + std::to_string(s.stillHwnd ? 1 : 0));
        if (s.stillHwnd && IsWindow(s.stillHwnd) && s.staticBmp) {
            // Preserve the frozen still frame cleanly on desktop: NEVER destroy stillHwnd or emit scene_resumed!
            s.sceneGen = ++nextSceneGen_;
            ResetHardwareSlot(s);
            s.sceneCreating = false;
            s.sceneReady = false;
            s.sceneAwaitingFirstFrame = false;
            s.sceneNavDoneAt = 0;
            s.sceneResumeReqAt = 0;
            s.pendingSceneMsgs.clear();
            if (s.sceneCtrl) {
                auto* c = static_cast<ICoreWebView2Controller*>(s.sceneCtrl);
                c->put_IsVisible(FALSE);
                c->Close();
                c->Release();
                s.sceneCtrl = nullptr;
            }
            if (s.sceneWebView) {
                static_cast<ICoreWebView2*>(s.sceneWebView)->Release();
                s.sceneWebView = nullptr;
            }
            if (s.hwnd && IsWindow(s.hwnd)) DestroyWindow(s.hwnd);
            s.hwnd = s.stillHwnd;
            s.stillHwnd = nullptr;
            s.hwndLayered = true;
            s.sceneDeepSleeping = true;
            ReleaseSceneEnvIfUnused();
            LogEngine("scene_nav_failed_still_preserved monitor=" + std::to_string(s.mon.index));
        } else {
            FailSlotScene(s, "互动壁纸页面加载失败，已安全保持桌面状态");
        }
        return;
    }

    s.health.loadingAt = 0;
    s.sceneReady = true;
    s.sceneAwaitingFirstFrame = true;
    s.sceneNavDoneAt = GetTickCount64();
    if (s.sceneCtrl) ResizeSlotScene(s);

    if (s.sceneProps.isObj() && !s.sceneProps.o.empty()) {
        Json pm = Json::Obj();
        pm.SetS("type", "props");
        pm.Set("props", s.sceneProps);
        SendSlotSceneMsg(s, pm);
    }
    if (lastEnv_.isObj() && !lastEnv_.o.empty()) {
        SendSlotSceneMsg(s, lastEnv_);
    } else {
        Json envInit = Json::Obj();
        envInit.SetS("type", "env");
        SendSlotSceneMsg(s, envInit);
    }
    SyncSlotSceneState(s);
    std::vector<std::string> pending;
    pending.swap(s.pendingSceneMsgs);
    auto* wv = static_cast<ICoreWebView2*>(s.sceneWebView);
    for (const auto& raw : pending) {
        std::wstring script = L"window.ccwall && window.ccwall.__dispatch(" + W(raw) + L");";
        wv->ExecuteScript(script.c_str(), nullptr);
    }
    if (s.sceneFirstFrameReceived) {
        RevealSlotSceneReady(slotIndex, "frame_ready");
    }
}

void Engine::OnSceneProcessFailed(int slotIndex, uint64_t gen) {
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    Slot& s = slots_[slotIndex];
    if (s.mode != Mode::Scene || s.sceneGen != gen) return;
    ULONGLONG now = GetTickCount64();
    if (s.health.retryAt || s.sceneDeepSleeping) return;
    if (!s.health.Fail(now)) s.health.retryAt=now;
    // Invalidate stale callbacks immediately. Close the controller outside the COM callback.
    s.sceneGen = ++nextSceneGen_;
    ResetHardwareSlot(s);
    LogEngine("Scene retry queued attempt=" + std::to_string(s.health.attempts));
}

void Engine::RetryScene(int slotIndex) {
    Slot& s = slots_[slotIndex];
    if (s.health.attempts>3) {
        FailSlotScene(s, "屏幕 " + std::to_string(s.mon.index+1) + " 的互动壁纸连续异常，已停止。可在试玩工坊重新应用");
        return;
    }
    std::string sid = s.sceneId, sdir = s.sceneDir, sentry = s.sceneEntry;
    Json sprops = s.sceneProps;
    ShowScenePoster(s, sid, sdir);
    if (s.scenePoster && s.hwnd) ShowWindow(s.hwnd, SW_HIDE);
    DestroySlotScene(s, true);
    s.sceneStartedAt = GetTickCount64();
    s.mode = Mode::Scene;
    s.sceneId = sid; s.sceneDir = sdir; s.sceneEntry = sentry; s.sceneProps = sprops;
    s.sceneGen = ++nextSceneGen_;
    ResetHardwareSlot(s);
    LogEngine("Scene ProcessFailed auto-recovering attempt=" + std::to_string(s.health.attempts));
    StartSlotSceneWebView(slotIndex);
}

void Engine::ResetHardwareSlot(Slot& s) {
    s.hardwareGeneration = ++nextHardwareGeneration_;
    s.hardwareNavigationId = 0;
    s.hardwareSequence = s.hardwareBarrier = 0;
    s.audioSequence = s.audioBarrier = 0;
    s.hardwareNavPending = true;
    s.hardwareLocalDocument = false;
    s.hardwarePaused = paused_ || s.monitorPaused || globalOccluded_ || s.monitorOccluded;
    s.hardwareDocumentToken.clear();
    s.hardwarePreviousDocumentToken.clear();
    s.sceneDrawFpsAt = 0;
}

bool Engine::RememberHardwareDocument(Slot& s, const Json& msg) {
    if (s.mode != Mode::Scene || !s.hardwareLocalDocument || s.sceneDeepSleeping || s.health.retryAt) return false;
    const auto token = msg.Str("documentToken", "");
    if (token.size() != 32 || !std::all_of(token.begin(), token.end(), [](unsigned char ch) {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
        })) return false;
    // Late telemetry from the previous document in this controller cannot
    // bind the new hardware epoch.
    if (token == s.hardwarePreviousDocumentToken) return false;
    if (s.hardwareDocumentToken.empty()) s.hardwareDocumentToken = token;
    return s.hardwareDocumentToken == token;
}

bool Engine::HardwareReady(const Slot& s) const {
    return s.mode == Mode::Scene && !s.sceneId.empty() && !s.mon.device.empty() &&
        s.mon.index >= 0 && s.hardwareGeneration != 0 && s.sceneReady && s.sceneWebView &&
        !s.sceneCreating && !s.sceneDeepSleeping && !s.health.retryAt &&
        !s.hardwareNavPending && s.hardwareLocalDocument && !s.hardwareDocumentToken.empty();
}

bool Engine::HardwareActive(const Slot& s) const {
    return HardwareReady(s) && !s.sceneAwaitingFirstFrame && !s.sceneSuspended &&
        !paused_ && !s.monitorPaused && !globalOccluded_ && !s.monitorOccluded;
}

HardwareSlotInfo Engine::DescribeHardwareSlot(const Slot& s, ULONGLONG now) const {
    HardwareSlotInfo out;
    out.monitor = s.mon.index;
    out.device = U(s.mon.device);
    out.sceneId = s.sceneId;
    out.generation = s.hardwareGeneration;
    out.ready = HardwareReady(s);
    out.active = HardwareActive(s);
    out.targetFps = sceneTargetFps_;
    if (out.active && s.sceneDrawFpsAt && now >= s.sceneDrawFpsAt &&
        now - s.sceneDrawFpsAt <= 6000 && std::isfinite(s.sceneDrawFps) &&
        s.sceneDrawFps >= 0.0 && s.sceneDrawFps <= 240.0) {
        out.drawFps = s.sceneDrawFps;
    }
    return out;
}

std::vector<HardwareSlotInfo> Engine::HardwareSlots() const {
    std::vector<HardwareSlotInfo> out;
    const ULONGLONG now = GetTickCount64();
    for (const auto& s : slots_) {
        if (s.mode == Mode::Scene) out.push_back(DescribeHardwareSlot(s, now));
    }
    return out;
}

static Json CleanHardwareMetrics(const Json* metrics) {
    if (!metrics || !metrics->isObj()) return Json();
    Json out = Json::Obj();
    struct NumberRange { const char* key; double lo, hi; };
    const NumberRange specs[] = {
        {"cpuPercent",0,100},{"gpuPercent",0,100},
        {"cpuTemperatureC",-50,200},{"gpuTemperatureC",-50,200},{"thermalZoneC",-50,200},
        {"memoryUsedMiB",0,67108864},{"memoryTotalMiB",0,67108864},
        {"processTreePrivateMiB",0,67108864},{"processTreeWorkingSetMiB",0,67108864},
        {"sampleAgeMs",0,300000}
    };
    for (const auto& spec : specs) {
        const Json* v = metrics->Get(spec.key);
        out.Set(spec.key, v && v->type == Json::NUM && std::isfinite(v->n) &&
            v->n >= spec.lo && v->n <= spec.hi ? Json::N(v->n) : Json());
    }
    for (const char* key : {"processTreePartial", "gpuPartial", "available"}) {
        const Json* v = metrics->Get(key);
        if (v && v->type == Json::BOOL) out.SetB(key, v->b);
    }
    const auto gpu = metrics->Str("gpuMethod", "");
    if (gpu == "busiest-physical-engine") out.SetS("gpuMethod", gpu);
    const auto thermal = metrics->Str("thermalZoneMethod", "");
    if (thermal == "ACPI-thermal-zone" || thermal == "unavailable") out.SetS("thermalZoneMethod", thermal);
    return out;
}

bool Engine::PublishHardware(const HardwareSlotInfo& expected, const Json& ev, bool statusOnly) {
    if (!ev.isObj() || ev.Str("type", "") != "hardware" || expected.monitor < 0 ||
        expected.device.empty() || expected.sceneId.empty() || !expected.generation) return false;
    if (const Json* scope = ev.Get("scope"); scope && (scope->type != Json::STR || scope->s != "desktop")) return false;
    if (const Json* monitor = ev.Get("monitor"); monitor &&
        (monitor->type != Json::NUM || monitor->n != expected.monitor)) return false;
    const auto status = ev.Str("status", "");
    if (statusOnly ? (status != "paused" && status != "revoked" && status != "unavailable")
                   : status != "active") return false;
    // UI-thread only: never post a queued message or use the generic
    // BroadcastSceneEvent path. All identity and readiness fields are checked
    // again after the App's sampler has produced a snapshot.
    for (auto& s : slots_) {
        if (s.mode != Mode::Scene || s.mon.index != expected.monitor ||
            U(s.mon.device) != expected.device || s.sceneId != expected.sceneId ||
            s.hardwareGeneration != expected.generation) continue;
        if (!HardwareReady(s) || s.sceneSuspended) return false;
        if (!statusOnly && (!expected.ready || !expected.active || !HardwareActive(s))) return false;
        const auto current = DescribeHardwareSlot(s, GetTickCount64());
        Json payload = Json::Obj();
        payload.SetS("type", "hardware");
        payload.SetS("status", status);
        payload.SetS("scope", "desktop");
        payload.SetN("monitor", s.mon.index);
        payload.Set("targetFps", statusOnly ? Json() : Json::N(current.targetFps));
        payload.Set("drawFps", !statusOnly && current.drawFps ? Json::N(*current.drawFps) : Json());
        payload.Set("metrics", statusOnly ? Json() : CleanHardwareMetrics(ev.Get("metrics")));
        // Device, sceneId, generation, PID and arbitrary strings are never
        // part of the dispatched payload. Token is a per-document guard only.
        const uint64_t sequence = ++s.hardwareSequence;
        const std::wstring script = L"window.ccwall && window.ccwall.__dispatchHardware && window.ccwall.__dispatchHardware(" +
            W(Json::S(s.hardwareDocumentToken).Dump()) + L"," + std::to_wstring(sequence) + L"," + W(payload.Dump()) + L");";
        return SUCCEEDED(static_cast<ICoreWebView2*>(s.sceneWebView)->ExecuteScript(script.c_str(), nullptr));
    }
    return false;
}

static Json CleanAudioSpectrum(const Json* sample) {
    if (!sample || !sample->isObj()) return Json();
    const auto* bins=sample->Get("bins");
    if (!bins || !bins->isArr() || bins->a.size()!=128) return Json();
    auto valid=[](const Json* n){ return n && n->type==Json::NUM && std::isfinite(n->n) && n->n>=0 && n->n<=1; };
    Json out=Json::Obj(),clean=Json::Arr();
    for (const auto& x:bins->a) {
        if (!valid(&x)) return Json();
        clean.Push(Json::N(x.n));
    }
    out.Set("bins",std::move(clean));
    for (const char* key:{"low","mid","high","rms"}) {
        const auto* x=sample->Get(key);
        if (!valid(x)) return Json();
        out.SetN(key,x->n);
    }
    return out;
}

bool Engine::PublishAudioSpectrum(const HardwareSlotInfo& expected, const Json& ev, bool statusOnly) {
    if (!ev.isObj()||ev.Str("type","")!="audioSpectrum"||expected.monitor<0||
        expected.device.empty()||expected.sceneId.empty()||!expected.generation) return false;
    const auto* scope=ev.Get("scope");const auto* monitor=ev.Get("monitor");
    if (!scope||scope->type!=Json::STR||scope->s!="desktop"||
        !monitor||monitor->type!=Json::NUM||monitor->n!=expected.monitor) return false;
    const auto status=ev.Str("status","");
    if (statusOnly?(status!="paused"&&status!="revoked"&&status!="unavailable"&&status!="starting"):status!="active")
        return false;
    Json clean=statusOnly?Json():CleanAudioSpectrum(ev.Get("spectrum"));
    if (!statusOnly&&!clean.isObj()) return false;
    // Independent sequence, same host-owned identity/readiness and private
    // document correlation as hardware telemetry. Never queue an audio sample.
    for (auto& s:slots_) {
        if (s.mode!=Mode::Scene||s.mon.index!=expected.monitor||U(s.mon.device)!=expected.device||
            s.sceneId!=expected.sceneId||s.hardwareGeneration!=expected.generation) continue;
        if (!HardwareReady(s)||s.sceneSuspended) return false;
        if (!statusOnly&&(!expected.ready||!expected.active||!HardwareActive(s))) return false;
        Json payload=Json::Obj();payload.SetS("type","audioSpectrum");payload.SetS("scope","desktop");
        payload.SetS("status",status);payload.SetN("monitor",s.mon.index);payload.Set("spectrum",std::move(clean));
        const auto sequence=++s.audioSequence;
        const std::wstring script=L"window.ccwall && window.ccwall.__dispatchAudioSpectrum && window.ccwall.__dispatchAudioSpectrum("+
            W(Json::S(s.hardwareDocumentToken).Dump())+L","+std::to_wstring(sequence)+L","+W(payload.Dump())+L");";
        return SUCCEEDED(static_cast<ICoreWebView2*>(s.sceneWebView)->ExecuteScript(script.c_str(),nullptr));
    }
    return false;
}

void Engine::SendSlotSceneMsg(Slot& s, const Json& msg) {
    if (s.mode != Mode::Scene) return;
    // Hardware must use the generation-checked, non-queueing path below.
    if (msg.Str("type", "") == "hardware" || msg.Str("type", "") == "audioSpectrum") return;
    Json out = msg;
    if (out.Str("type", "") == "env") {
        out.Set("safeArea", BuildMonitorSafeAreaJson(s.mon));
        out.SetS("monitorDevice", U(s.mon.device));
        out.SetS("instanceKind", "desktop");
    }
    std::string raw = out.Dump();
    if (!s.sceneReady || !s.sceneWebView) {
        // The latest configuration and environment are sent on navigation completion.
        if (msg.Str("type","")=="props" || msg.Str("type","")=="env") return;
        if (s.pendingSceneMsgs.size() < 24) s.pendingSceneMsgs.push_back(std::move(raw));
        return;
    }
    if (s.sceneSuspended && msg.Str("type", "") == "pointer") return;
    std::wstring script = L"window.ccwall && window.ccwall.__dispatch(" + W(raw) + L");";
    static_cast<ICoreWebView2*>(s.sceneWebView)->ExecuteScript(script.c_str(), nullptr);
}

void Engine::SetSlotSceneSuspended(Slot& s, bool suspend) {
    if (!s.sceneWebView || !s.sceneReady) return;
    if (s.sceneSuspended == suspend) return;
    ICoreWebView2_3* wv3 = nullptr;
    if (FAILED(static_cast<ICoreWebView2*>(s.sceneWebView)->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) || !wv3)
        return;
    if (suspend) {
        // ONLY called on full occlusion (lock screen or fullscreen app covering 100% of this monitor)!
        if (s.sceneCtrl) static_cast<ICoreWebView2Controller*>(s.sceneCtrl)->put_IsVisible(FALSE);
        auto* sh = new SceneSuspendHandler();
        wv3->TrySuspend(sh);
        s.sceneSuspended = true;
    } else {
        wv3->Resume();
        if (s.sceneCtrl) static_cast<ICoreWebView2Controller*>(s.sceneCtrl)->put_IsVisible(TRUE);
        s.sceneSuspended = false;
    }
    wv3->Release();
}

void Engine::SyncSlotSceneState(Slot& s) {
    if (s.mode != Mode::Scene) return;
    const bool visiblePaused = paused_ || s.monitorPaused || s.monitorOccluded;
    const bool lockOccluded = globalOccluded_;
    const bool anyPaused = visiblePaused || lockOccluded;
    if (s.hardwarePaused != anyPaused) {
        s.hardwarePaused = anyPaused;
        s.hardwareGeneration = ++nextHardwareGeneration_;
        s.hardwareBarrier = ++s.hardwareSequence;
        s.audioBarrier = ++s.audioSequence;
        s.sceneDrawFpsAt = 0;
    }
    if (anyPaused) s.sceneDrawFpsAt = 0;

    if (!anyPaused) {
        s.scenePausedSince = 0;
        s.sceneCaptureFails = 0;
        s.sceneCaptureStartedAt = 0;
        if (s.sceneDeepSleeping) {
            int idx = (int)(&s - slots_.data());
            WakeSlotSceneFromDeepSleep(idx);
            return;
        }
    } else if (s.scenePausedSince == 0) {
        s.scenePausedSince = GetTickCount64();
    }

    if (s.sceneDeepSleeping) return;
    if (!lockOccluded && s.sceneSuspended) SetSlotSceneSuspended(s, false);

    Json st = Json::Obj();
    st.SetS("type", "state");
    st.SetB("paused", anyPaused);
    st.SetB("muted", muted_);
    st.SetN("volume", volume_);
    st.SetN("targetFps", sceneTargetFps_);
    st.SetN("__hardwareBarrier", static_cast<double>(s.hardwareBarrier));
    st.SetN("__audioBarrier", static_cast<double>(s.audioBarrier));
    SendSlotSceneMsg(s, st);

    if (lockOccluded && s.sceneReady && !s.sceneSuspended) {
        SetSlotSceneSuspended(s, true);
    }
}

void Engine::ApplySlotProps(Slot& s) {
    if (s.mode == Mode::Scene) {
        SyncSlotSceneState(s);
        return;
    }
    if (s.mode == Mode::Static) {
        return;
    }
    if (!s.mpv) return;
    MediaControl(s.mpv).Apply({paused_ || s.monitorPaused, muted_, volume_, speed_,
                               brightness_, contrast_, saturation_, hue_, fit_});
}

MpvPlayback Engine::MediaControl(void* ctx) const {
    return MpvPlayback(ctx, {mpv_set_property_, mpv_set_property_string_, mpv_get_property_,
                             mpv_get_property_string_, mpv_free_, mpv_command_, mpv_command_async_});
}

void Engine::ApplySlotOptions(Slot&) {}

bool Engine::LoadSlot(Slot& s) {
    if (!s.mpv || s.path.empty()) return false;
    HWND insertAfter = ResolveInsertAfter();
    ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(s.hwnd, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    EnableWindow(s.hwnd, FALSE);
    if (!MediaControl(s.mpv).Load(s.path)) return false;
    ApplySlotProps(s);
    if (!s.isVideo) TrimProcessMemory();
    return true;
}

bool Engine::ApplyLocal(const std::string& path, bool isVideo, int monitor, std::string& err,
                        const DecodedStaticImage* predecoded) {
    if (slots_.empty()) {
        RefreshMonitors();
        if (slots_.empty()) { err = "没有可用的桌面表面"; return false; }
    }
    if (!FileExists(path)) { err = "文件不存在"; return false; }
    if (!host_.parent || !IsWindow(host_.parent) || (host_.defView && !IsWindow(host_.defView))) {
        FindDesktopHost(host_);
        Reattach();
    }
    bool any = false;
    bool leftScene = false;
    // Detect static images (GIF stays video/animated via libmpv; JPG/PNG/WEBP/BMP use ultra-low-RAM Mode::Static!)
    const std::string lp = Lower(path);
    const bool isAnimatedGif = EndsWith(lp, ".gif");
    const bool useStatic = !isVideo && !isAnimatedGif;
    for (auto& s : slots_) {
        if (monitor >= 0 && s.mon.index != monitor) continue;
        if (s.mode == Mode::Scene || s.sceneCtrl || s.sceneWebView) {
            DestroySlotScene(s);
            leftScene = true;
        }
        if (useStatic) {
            // Native Win32 + WIC static wallpaper: asynchronously detach old libmpv/HWND if active,
            // and ALWAYS ensure a clean WS_EX_LAYERED HWND (required inside Win11 24H2/25H2 WS_EX_NOREDIRECTIONBITMAP Progman!).
            if (s.mpv) DetachAndDestroySlotMpvAsync(s);
            if (!s.hwnd || !IsWindow(s.hwnd) || s.hwndGpuDirty || !s.hwndLayered) {
                if (!RecreateSlotHwnd(s, true)) {
                    err = "重建桌面静态图层窗口失败";
                    continue;
                }
            } else if (GetParent(s.hwnd) != s.attached) {
                AttachSlot(s);
            }
            s.mode = Mode::Static;
            s.path = path;
            s.isVideo = false;
            s.hasMedia = true;
            if (RenderSlotStatic(s, predecoded)) {
                any = true;
                continue;
            }
            // Fallback to libmpv if WIC cannot decode an exotic image format (e.g., AVIF/JXL)
            DestroySlotStatic(s);
            if (s.hwndLayered) {
                if (!RecreateSlotHwnd(s, false)) {
                    err = "重建桌面视频图层窗口失败";
                    continue;
                }
            }
        } else {
            DestroySlotStatic(s);
            if (!s.hwnd || !IsWindow(s.hwnd) || s.hwndLayered) {
                if (!RecreateSlotHwnd(s, false)) {
                    err = "重建桌面视频图层窗口失败";
                    continue;
                }
            } else if (GetParent(s.hwnd) != s.attached) {
                AttachSlot(s);
            }
        }
        if (!s.mpv && !CreateMpv(s)) {
            err = "libmpv 渲染引擎初始化失败";
            continue;
        }
        s.mode = Mode::Media;
        s.path = path;
        s.isVideo = isVideo || isAnimatedGif;
        s.hasMedia = true;
        if (!LoadSlot(s)) { s.hasMedia = false; err = "播放器无法接受加载请求"; continue; }
        any = true;
    }
    if (leftScene) ReleaseSceneEnvIfUnused();
    TrimProcessMemory();
    if (!any && err.empty()) err = "指定的显示器不存在";
    return any;
}

bool Engine::ApplyScene(const std::string& sceneId, const std::string& sceneDir, const std::string& entryHtml,
                        const Json& props, int monitor, std::string& err) {
    if (slots_.empty()) {
        RefreshMonitors();
        if (slots_.empty()) { err = "没有可用的桌面表面"; return false; }
    }
    std::string entry = entryHtml.empty() ? "index.html" : entryHtml;
    uint64_t entryWriteTime = 0, entrySize = 0;
    if (!DirExists(sceneDir) || !ReadSceneEntryStamp(JoinPath(sceneDir, entry), entryWriteTime, entrySize)) {
        err = "互动壁纸目录或入口文件不存在";
        return false;
    }
    if (!host_.parent || !IsWindow(host_.parent) || (host_.defView && !IsWindow(host_.defView))) {
        FindDesktopHost(host_);
        Reattach();
    }
    bool any = false;
    for (int i = 0; i < (int)slots_.size(); ++i) {
        Slot& s = slots_[i];
        if (monitor >= 0 && s.mon.index != monitor) continue;

        const bool sameSceneRunning = (s.mode == Mode::Scene && (s.sceneWebView || s.sceneCreating) && !s.health.retryAt &&
                                       Lower(s.sceneDir) == Lower(sceneDir) &&
                                       Lower(s.sceneEntry) == Lower(entry) &&
                                       s.sceneId == sceneId && entryWriteTime != 0 &&
                                       s.sceneEntryWriteTime == entryWriteTime && s.sceneEntrySize == entrySize);
        if (sameSceneRunning) {
            s.sceneProps = props.isObj() ? props : Json::Obj();
            // Navigation completion will deliver the latest props and state.
            if (!s.sceneReady) { any = true; continue; }
            Json pm = Json::Obj();
            pm.SetS("type", "props");
            pm.Set("props", s.sceneProps);
            SendSlotSceneMsg(s, pm);
            SyncSlotSceneState(s);
            if (s.hwnd && s.sceneReady && !s.sceneAwaitingFirstFrame) ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
            any = true;
            continue;
        }

        const auto requestedAt = GetTickCount64();
        ShowScenePoster(s, sceneId, sceneDir);
        // Dual-engine mutual exclusion: completely detach/destroy libmpv & static bitmap when entering Scene mode!
        if (s.mpv) DetachAndDestroySlotMpvAsync(s);
        DestroySlotStatic(s);
        if (!s.hwnd || !IsWindow(s.hwnd) || s.hwndLayered) {
            if (!RecreateSlotHwnd(s, false)) {
                ClearScenePoster(s);
                err = "重建桌面互动图层窗口失败";
                continue;
            }
        } else if (GetParent(s.hwnd) != s.attached && !AttachSlot(s)) {
            ClearScenePoster(s);
            err = "重新连接桌面互动图层失败";
            continue;
        }
        s.path.clear();
        s.isVideo = false;
        s.hasMedia = true;

        DestroySlotScene(s, true);
        s.sceneStartedAt = requestedAt;
        // Hide slot window until WebView2_Scene finishes loading so failure or init never leaves a black box!
        if (s.hwnd) ShowWindow(s.hwnd, SW_HIDE);
        s.mode = Mode::Scene;
        s.health = {};
        s.sceneId = sceneId;
        s.sceneDir = sceneDir;
        s.sceneEntry = entry;
        s.sceneEntryWriteTime = entryWriteTime;
        s.sceneEntrySize = entrySize;
        s.sceneProps = props.isObj() ? props : Json::Obj();
        s.sceneGen = ++nextSceneGen_;
        ResetHardwareSlot(s);
        StartSlotSceneWebView(i);
        any = true;
    }
    // Keep the host's hot pages resident while WebView2 is starting a scene.
    if (!any) err = "指定的显示器不存在";
    return any;
}

void Engine::UpdateSceneProps(const Json& props, int monitor, const std::string& sceneId) {
    if (!props.isObj()) return;
    Json pm = Json::Obj();
    pm.SetS("type", "props");
    pm.Set("props", props);
    for (auto& s : slots_) {
        if (monitor >= 0 && s.mon.index != monitor) continue;
        if (s.mode != Mode::Scene) continue;
        if (!sceneId.empty() && s.sceneId != sceneId) continue;
        s.sceneProps = props;
        SendSlotSceneMsg(s, pm);
    }
}

void Engine::BroadcastSceneEvent(const Json& ev, int monitor) {
    if (ev.Str("type", "") == "env") lastEnv_ = ev;
    for (auto& s : slots_) {
        if (monitor >= 0 && s.mon.index != monitor) continue;
        if (s.mode != Mode::Scene) continue;
        SendSlotSceneMsg(s, ev);
    }
}

void Engine::SetLastEnv(const Json& env) {
    lastEnv_ = env;
    BroadcastSceneEvent(env, -1);
}

bool Engine::DispatchDesktopMouse(POINT pt, const std::string& type) {
    if (paused_) return false;
    bool sent = false;
    for (auto& s : slots_) {
        if (s.mode != Mode::Scene || !s.sceneReady || s.sceneAwaitingFirstFrame || s.monitorPaused || s.sceneSuspended) continue;
        RECT wr{};
        if (!s.hwnd || !GetWindowRect(s.hwnd, &wr)) wr = s.mon.rect;
        if (pt.x < wr.left || pt.x >= wr.right || pt.y < wr.top || pt.y >= wr.bottom) continue;
        const double w = (double)std::max<long>(1, wr.right - wr.left);
        const double h = (double)std::max<long>(1, wr.bottom - wr.top);
        const double lx = (double)(pt.x - wr.left);
        const double ly = (double)(pt.y - wr.top);
        Json ev = Json::Obj();
        ev.SetS("type", "pointer");
        ev.SetS("event", type);
        ev.SetN("x", lx);
        ev.SetN("y", ly);
        ev.SetN("nx", std::clamp(lx / w, 0.0, 1.0));
        ev.SetN("ny", std::clamp(ly / h, 0.0, 1.0));
        SendSlotSceneMsg(s, ev);
        sent = true;
    }
    return sent;
}

bool Engine::HasActiveScene() const {
    for (const auto& s : slots_) {
        if (s.mode == Mode::Scene && !s.sceneDir.empty()) return true;
    }
    return false;
}

std::string Engine::SceneEngineStatus() const {
    bool any = false, anyRunning = false, anySuspended = false, anyDeepSleep = false;
    for (const auto& s : slots_) {
        if (s.mode == Mode::Scene) {
            any = true;
            if (s.sceneDeepSleeping) anyDeepSleep = true;
            else if (s.sceneSuspended) anySuspended = true;
            else if (s.sceneReady || s.sceneCreating) anyRunning = true;
        }
    }
    if (!any && !sceneEnv_) return "未启动";
    if (anyRunning) return "运行中";
    if (anyDeepSleep) return "静帧深度休眠";
    if (anySuspended) return "已挂起";
    return "已就绪";
}

void Engine::ClearMonitor(int monitor) {
    bool leftScene = false;
    for (auto& s : slots_) {
        if (monitor >= 0 && s.mon.index != monitor) continue;
        if (s.mode == Mode::Scene || s.sceneCtrl || s.sceneWebView) {
            DestroySlotScene(s);
            leftScene = true;
        }
        s.mode = Mode::Static;
        DestroySlotMpv(s);
        DestroySlotStatic(s);
        if (s.hwnd) ShowWindow(s.hwnd, SW_HIDE);
        s.path.clear();
        s.hasMedia = false;
    }
    if (leftScene) ReleaseSceneEnvIfUnused();
    TrimProcessMemory();
}

void Engine::StopAll() {
    bool leftScene = false;
    for (auto& s : slots_) {
        if (s.mode == Mode::Scene || s.sceneCtrl || s.sceneWebView) {
            DestroySlotScene(s);
            leftScene = true;
        }
        s.mode = Mode::Static;
        DestroySlotMpv(s);
        DestroySlotStatic(s);
        if (s.hwnd) ShowWindow(s.hwnd, SW_HIDE);
        s.path.clear();
        s.hasMedia = false;
    }
    if (leftScene) ReleaseSceneEnvIfUnused();
    TrimProcessMemory();
}

void Engine::SetAudio(double volume, bool muted) {
    volume = std::clamp(volume, 0.0, 100.0);
    const bool levelChanged = volume_ != volume, muteChanged = muted_ != muted;
    if (!levelChanged && !muteChanged) return;
    volume_ = volume;
    muted_ = muted;
    for (auto& s : slots_) {
        if (s.mode == Mode::Scene) SyncSlotSceneState(s);
        else if (s.mode == Mode::Media && s.mpv)
            MediaControl(s.mpv).SetAudio(volume_, muted_, levelChanged, muteChanged);
    }
}
void Engine::SetPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    for (auto& s : slots_) ApplySlotProps(s);
}
void Engine::SetMonitorPaused(int monitor, bool paused) {
    bool changed = false;
    for (auto& s : slots_) {
        if (s.mon.index != monitor) continue;
        if (s.monitorPaused == paused) continue;
        s.monitorPaused = paused;
        ApplySlotProps(s);
        changed = true;
    }
    if (changed) LogEngine("monitor pause monitor=" + std::to_string(monitor) +
                           " paused=" + std::to_string(paused ? 1 : 0));
}
void Engine::SetGlobalOccluded(bool occluded) {
    if (globalOccluded_ == occluded) return;
    globalOccluded_ = occluded;
    for (auto& s : slots_) if (s.mode == Mode::Scene) SyncSlotSceneState(s);
}
void Engine::SetMonitorOccluded(int monitor, bool occluded) {
    for (auto& s : slots_) {
        if (s.mon.index != monitor) continue;
        if (s.monitorOccluded == occluded) continue;
        s.monitorOccluded = occluded;
        if (s.mode == Mode::Scene) SyncSlotSceneState(s);
    }
}
void Engine::SetSceneTargetFps(int fps) {
    int clamped = (fps >= 50) ? 60 : 30;
    if (sceneTargetFps_ == clamped) return;
    sceneTargetFps_ = clamped;
    for (auto& s : slots_) if (s.mode == Mode::Scene) {
        s.sceneDrawFpsAt = 0;
        s.hardwareBarrier = ++s.hardwareSequence;
        SyncSlotSceneState(s);
    }
}
void Engine::SetSceneDeepSleep(bool enabled, int delaySec) {
    sceneDeepSleepEnabled_ = enabled;
    sceneDeepSleepDelaySec_ = std::clamp(delaySec, 10, 600);
}
void Engine::SetFit(const std::string& fit) {
    if (fit_ == fit) return;
    fit_ = fit;
    for (auto& s : slots_) {
        if (s.mode == Mode::Static && s.hasMedia && !s.path.empty()) RenderSlotStatic(s);
        else ApplySlotProps(s);
    }
}
void Engine::SetSpeed(double v) {
    v = std::clamp(v, 0.25, 4.0);
    if (speed_ == v) return;
    speed_ = v;
    for (auto& s : slots_) if (s.mode == Mode::Media) ApplySlotProps(s);
}
void Engine::SetColor(double brightness, double contrast, double saturation, double hue) {
    const double nb = std::clamp(brightness, -100.0, 100.0);
    const double nc = std::clamp(contrast, -100.0, 100.0);
    const double ns = std::clamp(saturation, -100.0, 100.0);
    const double nh = std::clamp(hue, -360.0, 360.0);
    const bool changed = (nb != brightness_ || nc != contrast_ || ns != saturation_ || nh != hue_);
    brightness_ = nb; contrast_ = nc; saturation_ = ns; hue_ = nh;
    if (!changed) return;
    for (auto& s : slots_) {
        if (s.mode == Mode::Static && s.hasMedia && !s.path.empty()) RenderSlotStatic(s);
        else ApplySlotProps(s);
    }
}

void Engine::Reattach() {
    RefreshMonitors();
}

void Engine::Tick() {
    if (!hinst_) return; // Safe startup does not register desktop surface classes.
    ULONGLONG now = GetTickCount64();
    if (now - lastCheck_ < 1500) return;
    lastCheck_ = now;
    const bool hadNoSlots = slots_.empty();
    if (slots_.empty() || !host_.parent || !IsWindow(host_.parent) ||
        (host_.defView && !IsWindow(host_.defView)) ||
        (host_.workerW && !IsWindow(host_.workerW))) {
        FindDesktopHost(host_);
        RefreshMonitors();
        if (hadNoSlots && !slots_.empty() && reattachedCb_) {
            reattachedCb_();
        }
        return;
    }
    for (int si = 0; si < (int)slots_.size(); ++si) {
        auto& s = slots_[si];
        // Per-monitor deep-sleep check & lifecycle timeouts for interactive scenes
        if (s.mode == Mode::Scene) {
            if (s.health.retryAt) {
                if (s.health.Due(now)) RetryScene(si);
                continue;
            }
            if (s.health.TimedOut(now) && !s.sceneDeepSleeping) {
                OnSceneProcessFailed(si,s.sceneGen);
                continue;
            }
            if (s.sceneAwaitingFirstFrame && s.sceneNavDoneAt && now >= s.sceneNavDoneAt) {
                if (!HasSceneDrawSignal(s.sceneId, s.sceneDir)) {
                    if (now - s.sceneNavDoneAt >= 1500ULL) RevealSlotSceneReady(si, "timeout_fallback");
                } else if (s.sceneSuspended || globalOccluded_ || s.monitorOccluded) {
                    s.sceneNavDoneAt = now; // Don't charge time while the renderer is suspended.
                } else if (now - s.sceneNavDoneAt >= 15000ULL) {
                    LogEngine("scene_frame_timeout scene=" + s.sceneId);
                    OnSceneProcessFailed(si, s.sceneGen);
                    continue;
                }
            }
            if (s.sceneCapturing && s.sceneCaptureStartedAt > 0 && (now - s.sceneCaptureStartedAt >= 4000ULL)) {
                s.sceneCapturing = false;
                s.sceneCaptureStartedAt = 0;
                s.sceneCaptureFails++;
                LogEngine("scene_deep_sleep_capture_timeout monitor=" + std::to_string(s.mon.index) +
                          " scene=" + s.sceneId + " fails=" + std::to_string(s.sceneCaptureFails));
            }
            const bool slotPaused = paused_ || s.monitorPaused || globalOccluded_ || s.monitorOccluded;
            if (slotPaused) {
                if (s.sceneDeepSleepPending) {
                    FinishSlotSceneDeepSleep(si);
                } else {
                    if (s.scenePausedSince == 0) s.scenePausedSince = now;
                    if (sceneDeepSleepEnabled_ && s.sceneReady && !s.sceneAwaitingFirstFrame && !s.sceneDeepSleeping && !s.sceneCapturing &&
                        s.sceneCaptureFails < 3 &&
                        (now - s.scenePausedSince >= (ULONGLONG)sceneDeepSleepDelaySec_ * 1000ULL)) {
                        EnterSlotSceneDeepSleep(si);
                    }
                }
            } else {
                s.sceneDeepSleepPending = false;
                s.sceneCaptureFails = 0;
                if (s.sceneDeepSleeping) WakeSlotSceneFromDeepSleep(si);
            }
        }
        if (!IsWindow(s.hwnd)) {
            if (s.hasMedia) { RefreshMonitors(); return; }
            continue;
        }
        HWND p = GetParent(s.hwnd);
        if (p != s.attached || !p) {
            if (!AttachSlot(s)) {
                RefreshMonitors();
                return;
            }
        }
        if (s.hasMedia && IsWindowVisible(s.hwnd) && host_.defView && IsWindow(host_.defView) &&
            GetParent(s.hwnd) == host_.parent) {
            // Ensure s.hwnd never sneaks ABOVE SHELLDLL_DefView in Progman's child Z-order.
            bool aboveDefView = false;
            for (HWND cur = GetWindow(host_.defView, GW_HWNDPREV); cur; cur = GetWindow(cur, GW_HWNDPREV)) {
                if (cur == s.hwnd) { aboveDefView = true; break; }
            }
            if (aboveDefView) {
                SetWindowPos(s.hwnd, host_.defView, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                EnableWindow(s.hwnd, FALSE);
            }
        }
    }
}

Json Engine::State() const {
    Json j = Json::Obj();
    j.SetN("volume", volume_);
    j.SetB("muted", muted_);
    j.SetB("paused", paused_);
    j.SetB("userPaused", paused_);
    j.SetS("fit", fit_);
    j.SetN("speed", speed_);
    j.SetB("playing", !paused_);
    j.SetB("hasScene", HasActiveScene());
    j.SetS("sceneStatus", SceneEngineStatus());
    j.SetN("sceneFps", sceneTargetFps_);
    Json arr = Json::Arr();
    for (auto& s : slots_) {
        Json o = Json::Obj();
        o.SetN("monitor", s.mon.index);
        o.SetS("mode", s.mode == Mode::Scene ? "scene" : (s.mode == Mode::Static ? "static" : "media"));
        o.SetS("path", s.path);
        o.SetS("sceneId", s.sceneId);
        o.SetB("isVideo", s.isVideo);
        o.SetB("hasMedia", s.hasMedia);
        o.SetB("paused", paused_ || s.monitorPaused);
        o.SetB("attached", s.attached != nullptr && IsWindow(s.attached));
        arr.Push(o);
    }
    j.Set("slots", arr);
    HWND hw = host_.workerW ? host_.workerW : host_.parent;
    j.SetS("workerw", std::to_string((unsigned long long)(uintptr_t)hw));
    j.SetS("mountMode", host_.mode);
    j.SetB("ready", !slots_.empty());
    return j;
}

Json Engine::MonitorsJson() const {
    Json arr = Json::Arr();
    for (auto& m : monitors_) {
        Json o = Json::Obj();
        o.SetN("index", m.index);
        o.SetN("x", m.rect.left);
        o.SetN("y", m.rect.top);
        o.SetN("w", m.rect.right - m.rect.left);
        o.SetN("h", m.rect.bottom - m.rect.top);
        o.SetB("primary", m.primary);
        o.SetS("device", U(m.device));
        o.SetS("name", U(m.name));
        arr.Push(o);
    }
    return arr;
}

Json Engine::Diagnostics() const {
    Json j = Json::Obj();
    HWND hw = host_.workerW ? host_.workerW : host_.parent;
    j.SetS("workerw", std::to_string((unsigned long long)(uintptr_t)hw));
    j.SetS("workerW", std::to_string((unsigned long long)(uintptr_t)host_.workerW));
    j.SetS("defView", std::to_string((unsigned long long)(uintptr_t)host_.defView));
    j.SetS("mountMode", host_.mode.empty() ? "none" : host_.mode);
    j.SetN("lastAttachError", (double)lastAttachError_);
    j.SetB("isElevated", IsProcessElevated());
    wchar_t cls[64] = {0};
    if (host_.parent) GetClassNameW(host_.parent, cls, 63);
    j.SetS("workerClass", U(cls));
    HWND pm = FindWindowW(L"Progman", nullptr);
    j.SetS("progman", std::to_string((unsigned long long)(uintptr_t)pm));
    j.SetN("monitorCount", (double)monitors_.size());
    j.SetN("slotCount", (double)slots_.size());
    j.SetS("sceneStatus", SceneEngineStatus());
    Json arr = Json::Arr();
    for (auto& s : slots_) {
        Json o = Json::Obj();
        o.SetN("monitor", s.mon.index);
        o.SetS("mode", s.mode == Mode::Scene ? "scene" : (s.mode == Mode::Static ? "static" : "media"));
        o.SetS("class", s.mode == Mode::Scene ? "webview2-scene" : (s.mode == Mode::Static ? "native-wic" : (s.mpv ? "mpv" : "idle")));
        o.SetB("attached", s.attached != nullptr && IsWindow(s.attached));
        std::string codec = "-", hw = "-";
        double fps = 0;
        unsigned long long bytes = 0;
        if (s.mode == Mode::Scene) {
            codec = "HTML5 / Canvas (" + s.sceneId + ")";
            const bool slotPaused = paused_ || s.monitorPaused || globalOccluded_ || s.monitorOccluded;
            if (s.sceneDeepSleeping) {
                hw = "静帧深度休眠（WebView2 已释放）";
                fps = 0.0;
            } else if (s.sceneSuspended) {
                hw = "已挂起 (TrySuspend)";
                fps = 0.0;
            } else if (slotPaused) {
                hw = "已暂停保温 · 目标 " + std::to_string(sceneTargetFps_) + "fps";
                fps = 0.0;
            } else {
                const bool freshFps = s.sceneFpsAt > 0 && (GetTickCount64() - s.sceneFpsAt <= 6000);
                fps = freshFps ? s.sceneActualFps : 0.0;
                hw = "WebView2 GPU · 目标 " + std::to_string(sceneTargetFps_) + "fps / 实测 " +
                     (freshFps ? (std::to_string((int)std::lround(fps)) + "fps") : "采样中");
            }
            o.SetN("targetFps", sceneTargetFps_);
            o.SetN("actualFps", fps);
            o.SetS("scenePhase", s.sceneDeepSleeping ? "静帧深度休眠" : (s.sceneSuspended ? "已挂起" : (slotPaused ? "已暂停保温" : "活跃运行")));
            o.SetN("fpsSampleAgeMs", s.sceneFpsAt > 0 ? (double)(GetTickCount64() - s.sceneFpsAt) : -1.0);
        } else if (s.mode == Mode::Static && s.hasMedia) {
            codec = "原生静态位图 (WIC)";
            hw = "Win32 GDI 零解码常驻";
            fps = 0.0;
            if (!s.path.empty()) bytes = FileSizeBytes(s.path);
        } else if (s.mpv) {
            const auto info = MediaControl(s.mpv).Stats();
            if (!info.codec.empty()) codec = info.codec;
            if (!info.decoder.empty()) hw = info.decoder;
            fps = info.fps;
            if (!s.path.empty()) bytes = FileSizeBytes(s.path);
        }
        o.SetS("videoCodec", codec);
        o.SetS("hwdec", hw);
        o.SetN("fps", fps);
        o.SetS("path", s.mode == Mode::Scene ? s.sceneDir : s.path);
        o.SetS("sceneId", s.sceneId);
        o.SetN("fileBytes", (double)bytes);
        o.SetB("isVideo", s.isVideo);
        arr.Push(o);
    }
    j.Set("slots", arr);
    return j;
}

} // namespace cc

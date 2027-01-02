// The packaged desktop application owns only its manifest startup entry.
// Call on a worker thread. No registry entries or scheduled tasks.
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>

namespace cc {
int StoreStartup(int wanted) noexcept {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Guard { ~Guard() { winrt::uninit_apartment(); } } guard;
        using namespace winrt::Windows::ApplicationModel;
        auto task = StartupTask::GetAsync(L"PapaWallpaperStartup").get();
        if (!task) return -1;
        auto state = task.State();
        if (wanted == 1 && state == StartupTaskState::Disabled)
            state = task.RequestEnableAsync().get();
        else if (wanted == 0 && state == StartupTaskState::Enabled) {
            task.Disable();
            state = task.State();
        }
        if (state == StartupTaskState::Enabled || state == StartupTaskState::EnabledByPolicy)
            return 1;
        if (wanted == 1 && (state == StartupTaskState::DisabledByUser ||
                            state == StartupTaskState::DisabledByPolicy)) return -2;
        return 0;
    } catch (...) {
        return -1;
    }
}
}

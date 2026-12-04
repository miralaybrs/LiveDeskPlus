#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/ConfigManager.h"
#include "core/ControlPanel.h"
#include "core/DesktopWindow.h"
#include "core/PerformanceGuard.h"
#include "core/TrayIcon.h"
#include "graphics/ClockOverlay.h"
#include "graphics/DX11Renderer.h"
#include "graphics/ShaderManager.h"
#include "graphics/TextureLoader.h"
#include "input/AudioAnalyzer.h"
#include "input/MouseTracker.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

void EnablePerMonitorDpiAwareness() {
    using SetDpiContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto proc = reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        auto fn = reinterpret_cast<SetDpiContextFn>(proc);
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
            return;
        }
    }
    SetProcessDPIAware();
}

std::filesystem::path ResolveShaderDirectory() {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        auto dir = std::filesystem::path(exePath).parent_path() / L"shaders";
        std::error_code ec;
        if (std::filesystem::exists(dir, ec)) {
            return dir;
        }
    }
    return std::filesystem::current_path() / L"shaders";
}

std::filesystem::path ResolveWallpaperDirectory() {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        auto dir = std::filesystem::path(exePath).parent_path() / L"wallpapers";
        std::error_code ec;
        if (std::filesystem::exists(dir, ec)) {
            return dir;
        }
    }
    return std::filesystem::current_path() / L"wallpapers";
}

std::vector<std::filesystem::path> EnumeratePresetWallpapers(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> list;
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return list;

    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::wstring ext = entry.path().extension().wstring();
        for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
        if (ext == L".jpg" || ext == L".jpeg" || ext == L".png" || ext == L".webp" || ext == L".bmp") {
            list.push_back(entry.path());
        }
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        return a.filename().wstring() < b.filename().wstring();
    });
    return list;
}

constexpr const wchar_t* kRunRegSubKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kRunRegValueName = L"LiveDeskPlus";
constexpr const wchar_t* kAppPrefsRegSubKey = L"Software\\LiveDeskPlus";

bool IsAutoStartEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    const bool exists = (RegQueryValueExW(key, kRunRegValueName, nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
    RegCloseKey(key);
    return exists;
}

bool SetAutoStartEnabled(bool enable) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            const std::wstring quoted = std::wstring(L"\"") + exePath + L"\"";
            const DWORD bytes = static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t));
            ok = (RegSetValueExW(key, kRunRegValueName, 0, REG_SZ,
                                 reinterpret_cast<const BYTE*>(quoted.c_str()), bytes) == ERROR_SUCCESS);
            // Clean up legacy key if present
            RegDeleteValueW(key, L"LiveShaderEngine");
        }
    } else {
        const LSTATUS st = RegDeleteValueW(key, kRunRegValueName);
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok;
}

void EnsureAutoStartDefaultOnFirstRun() {
    HKEY key = nullptr;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kAppPrefsRegSubKey, 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &key, &disp) != ERROR_SUCCESS) {
        return;
    }
    DWORD initialized = 0;
    DWORD size = sizeof(initialized);
    if (RegQueryValueExW(key, L"AutoStartInitialized", nullptr, nullptr,
                         reinterpret_cast<BYTE*>(&initialized), &size) != ERROR_SUCCESS || initialized == 0) {
        SetAutoStartEnabled(true);
        initialized = 1;
        RegSetValueExW(key, L"AutoStartInitialized", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&initialized), sizeof(initialized));
    }
    RegCloseKey(key);
}

std::filesystem::path GetCurrentWindowsWallpaperPath() {
    wchar_t path[MAX_PATH] = {};
    if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0] != L'\0') {
        return std::filesystem::path(path);
    }
    return {};
}

std::filesystem::path OpenPhotoFileDialog() {
    wchar_t fileBuf[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Select Wallpaper Photo";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        return std::filesystem::path(fileBuf);
    }
    return {};
}

std::filesystem::path CreateNewCustomShader(const std::filesystem::path& shaderDir) {
    std::error_code ec;
    std::filesystem::create_directories(shaderDir, ec);

    std::filesystem::path targetPath;
    for (int i = 1; i <= 99; ++i) {
        wchar_t name[64] = {};
        swprintf(name, ARRAYSIZE(name), L"custom_effect_%02d.hlsl", i);
        auto candidate = shaderDir / name;
        if (!std::filesystem::exists(candidate, ec)) {
            targetPath = candidate;
            break;
        }
    }
    if (targetPath.empty()) {
        return {};
    }

    const char* templateCode = R"(#include "common.hlsli"

// Custom LiveShaderEngine Effect (Edit & Save -> Auto Hot-Reloads in ~500ms!)
// Available live sliders:
//   iParams0.x = Speed       | iParams0.y = Intensity
//   iParams0.z = Scale       | iParams0.w = Mouse React
//   iParams1.x = Audio React | iParams1.y = Blur / Glow
//   iParams1.z = Color Shift | iParams1.w = Vignette

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 aspectUV = (input.pos.xy - 0.5f * res) / res.y;
    float2 mouseUV = (iMouse.xy - 0.5f * res) / res.y;

    float speed = iParams0.x;
    float intensity = iParams0.y;
    float scale = iParams0.z;
    float mouseReact = iParams0.w;
    float audio = iAudioEnergy.x * iParams1.x;

    float t = iTime * speed;
    float2 wave = float2(
        sin(aspectUV.y * 8.0f * scale + t * 2.0f),
        cos(aspectUV.x * 8.0f * scale - t * 1.6f)
    ) * 0.008f * intensity;

    float2 toMouse = aspectUV - mouseUV;
    float mDist = length(toMouse);
    float ripple = sin(mDist * 28.0f - t * 6.0f) * exp(-mDist * 5.0f) * 0.018f * mouseReact;

    float2 bgUV = CoverUV(uv) + wave + normalize(toMouse + 1e-4f) * ripple;
    float3 col = iBackground.SampleLevel(iSampler, saturate(bgUV), iParams1.y * 0.6f).rgb;

    // Audio glow ring around cursor
    float ring = exp(-abs(mDist - (0.14f + audio * 0.12f)) * 45.0f) * (0.4f + audio * 0.9f) * mouseReact;
    float3 neon = CosinePalette(t * 0.15f + iParams1.z, float3(0.5f, 0.5f, 0.5f), float3(0.5f, 0.5f, 0.5f), float3(1.0f, 1.0f, 1.0f), float3(0.0f, 0.33f, 0.67f));
    col += neon * ring * intensity;

    col = HueShift(col, iParams1.z);
    col *= saturate(1.0f - 0.45f * iParams1.w * dot(aspectUV, aspectUV));
    return float4(saturate(col), 1.0f);
}
)";

    std::ofstream ofs(targetPath, std::ios::binary);
    if (!ofs) {
        return {};
    }
    ofs << templateCode;
    ofs.close();
    return targetPath;
}

void OpenFileInEditor(const std::filesystem::path& filePath) {
    if (filePath.empty()) return;
    HINSTANCE res = ShellExecuteW(nullptr, L"edit", filePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) <= 32) {
        ShellExecuteW(nullptr, L"open", L"notepad.exe", filePath.c_str(), nullptr, SW_SHOWNORMAL);
    }
}

class HighPrecisionFrameLimiter {
public:
    HighPrecisionFrameLimiter() {
        QueryPerformanceFrequency(&freq_);
        timer_ = CreateWaitableTimerExW(
            nullptr,
            nullptr,
            CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
            TIMER_ALL_ACCESS
        );
        if (!timer_) {
            timer_ = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        }
        Reset();
    }

    ~HighPrecisionFrameLimiter() {
        if (timer_) {
            CloseHandle(timer_);
        }
    }

    void Reset() {
        QueryPerformanceCounter(&lastFrame_);
    }

    // Returns delta time in seconds since previous frame (clamped for stability)
    float BeginFrame() {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double dt = static_cast<double>(now.QuadPart - lastFrame_.QuadPart) /
                          static_cast<double>(freq_.QuadPart);
        lastFrame_ = now;
        return static_cast<float>(std::clamp(dt, 0.0001, 0.1));
    }

    void WaitForTargetFps(double targetFps) const {
        if (targetFps <= 0.0) {
            return;
        }

        const double targetSec = 1.0 / targetFps;
        const LONGLONG targetTicks = static_cast<LONGLONG>(targetSec * static_cast<double>(freq_.QuadPart));
        const LONGLONG deadline = lastFrame_.QuadPart + targetTicks;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        LONGLONG remainingTicks = deadline - now.QuadPart;
        if (remainingTicks <= 0) {
            return;
        }

        // Sleep via high-resolution waitable timer for the bulk of the remaining time
        const double remainingSec = static_cast<double>(remainingTicks) / static_cast<double>(freq_.QuadPart);
        if (timer_ && remainingSec > 0.0015) {
            LARGE_INTEGER dueTime{};
            // Negative value = relative time in 100-nanosecond intervals; leave ~1ms for final spin
            dueTime.QuadPart = -static_cast<LONGLONG>((remainingSec - 0.001) * 1e7);
            if (dueTime.QuadPart < 0 && SetWaitableTimer(timer_, &dueTime, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer_, INFINITE);
            }
        } else if (remainingSec > 0.002) {
            Sleep(static_cast<DWORD>((remainingSec - 0.0015) * 1000.0));
        }

        // Short spin for sub-millisecond frame pacing accuracy
        for (;;) {
            QueryPerformanceCounter(&now);
            if (now.QuadPart >= deadline) {
                break;
            }
            YieldProcessor();
        }
    }

private:
    LARGE_INTEGER freq_{};
    LARGE_INTEGER lastFrame_{};
    HANDLE timer_ = nullptr;
};

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    EnablePerMonitorDpiAwareness();

    // Prevent accidental duplicate instances
    HANDLE singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\LiveDeskPlus_SingleInstance");
    if (singleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(singleInstanceMutex);
        return 0;
    }

    // Automatically register in Windows Startup on first launch (user can still toggle OFF in Studio)
    EnsureAutoStartDefaultOnFirstRun();

    lse::DesktopWindow desktopWindow;
    if (!desktopWindow.Create(hInstance)) {
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 1;
    }

    lse::DX11Renderer renderer;
    if (!renderer.Initialize(
            desktopWindow.GetHandle(),
            static_cast<UINT>(desktopWindow.GetWidth()),
            static_cast<UINT>(desktopWindow.GetHeight()))) {
        desktopWindow.Destroy();
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 1;
    }

    desktopWindow.SetResizeCallback([&](int newW, int newH) {
        renderer.Resize(static_cast<UINT>(newW), static_cast<UINT>(newH));
    });

    const std::filesystem::path shaderDir = ResolveShaderDirectory();
    const std::filesystem::path wallpaperDir = ResolveWallpaperDirectory();
    lse::ShaderManager shaderManager;
    shaderManager.Initialize(renderer.GetDevice(), shaderDir);

    // Load persisted configuration (global state + per-shader saved parameters)
    lse::ConfigManager configManager;
    lse::AppConfig appConfig;
    configManager.Load(appConfig);
    bool configDirty = false;
    float configSaveCooldown = 0.0f;

    // Initialize Direct2D -> DX11 desktop Clock & Date overlay
    lse::ClockOverlay clockOverlay;
    clockOverlay.Initialize(renderer.GetDevice());

    // Load background photo + previous photo slot for silky 1.5s GPU crossfade slideshow
    lse::LoadedTexture backgroundTexture;
    lse::LoadedTexture prevBackgroundTexture;
    float photoBlend = 1.0f;
    float slideshowElapsedSec = 0.0f;
    size_t slideshowIndex = 0;

    lse::TextureLoader::CreateFallbackTexture(renderer.GetDevice(), renderer.GetContext(), backgroundTexture);
    auto loadPhoto = [&](const std::filesystem::path& photoPath, bool withCrossfade = true) {
        lse::LoadedTexture loaded;
        if (lse::TextureLoader::LoadFromFile(renderer.GetDevice(), renderer.GetContext(), photoPath, loaded)) {
            if (withCrossfade && backgroundTexture.srv) {
                prevBackgroundTexture = std::move(backgroundTexture);
                photoBlend = 0.0f;
            } else {
                prevBackgroundTexture = {};
                photoBlend = 1.0f;
            }
            backgroundTexture = std::move(loaded);
            appConfig.activePhotoPath = photoPath.wstring();
            configDirty = true;
            return true;
        }
        return false;
    };

    const auto presetWallpapers = EnumeratePresetWallpapers(wallpaperDir);
    bool photoLoaded = false;
    if (!appConfig.activePhotoPath.empty()) {
        photoLoaded = loadPhoto(appConfig.activePhotoPath, false);
    }
    if (!photoLoaded && !presetWallpapers.empty()) {
        photoLoaded = loadPhoto(presetWallpapers.front(), false);
    }
    if (!photoLoaded) {
        const auto currentWallpaper = GetCurrentWindowsWallpaperPath();
        if (!currentWallpaper.empty()) {
            loadPhoto(currentWallpaper, false);
        }
    }

    // Load saved active shader (or default 06_photo_water_ripples.hlsl)
    const auto initialShaders = shaderManager.EnumerateShaders();
    std::wstring activeShaderKey;
    if (!initialShaders.empty()) {
        std::filesystem::path targetShader = initialShaders.front();
        const std::wstring desired = appConfig.activeShaderName.empty()
            ? L"06_photo_water_ripples.hlsl"
            : appConfig.activeShaderName;
        for (const auto& s : initialShaders) {
            if (s.filename().wstring() == desired) {
                targetShader = s;
                break;
            }
        }
        if (shaderManager.LoadShader(targetShader)) {
            activeShaderKey = targetShader.filename().wstring();
            appConfig.activeShaderName = activeShaderKey;
        }
    }

    lse::MouseTracker mouseTracker;
    lse::AudioAnalyzer audioAnalyzer;
    audioAnalyzer.Start();

    lse::PerformanceGuard perfGuard;
    perfGuard.SetOwnWindow(desktopWindow.GetHandle());

    bool running = true;
    bool manualPaused = false;
    bool wasPaused = false;
    lse::FpsMode fpsMode = appConfig.fpsMode;
    lse::EffectParams effectParams = appConfig.shaderParams[activeShaderKey];

    auto selectShaderWithPerEffectSettings = [&](const std::filesystem::path& path) {
        if (!activeShaderKey.empty()) {
            appConfig.shaderParams[activeShaderKey] = effectParams;
        }
        if (shaderManager.LoadShader(path)) {
            renderer.ClearHistory();
            activeShaderKey = path.filename().wstring();
            appConfig.activeShaderName = activeShaderKey;
            effectParams = appConfig.shaderParams[activeShaderKey];
            configManager.Save(appConfig);
            configDirty = false;
        }
    };

    lse::ControlPanel controlPanel;

    lse::ControlPanelCallbacks panelCallbacks{};
    panelCallbacks.getShaderList = [&]() {
        return shaderManager.EnumerateShaders();
    };
    panelCallbacks.getActiveShader = [&]() {
        return shaderManager.GetActiveShaderPath();
    };
    panelCallbacks.onSelectShader = [&](const std::filesystem::path& path) {
        selectShaderWithPerEffectSettings(path);
    };
    panelCallbacks.renderShaderThumbnail = [&](const std::filesystem::path& shaderPath,
                                               UINT thumbW, UINT thumbH,
                                               std::vector<uint8_t>& outBgra) -> bool {
        Microsoft::WRL::ComPtr<ID3D11PixelShader> tempPs;
        if (!shaderManager.CompilePixelShader(shaderPath, tempPs)) {
            return false;
        }
        const std::wstring key = shaderPath.filename().wstring();
        const auto it = appConfig.shaderParams.find(key);
        const lse::EffectParams p = (it != appConfig.shaderParams.end()) ? it->second : lse::EffectParams{};

        lse::ShaderConstants sc{};
        const float bgW = static_cast<float>(backgroundTexture.width > 0 ? backgroundTexture.width : 1);
        const float bgH = static_cast<float>(backgroundTexture.height > 0 ? backgroundTexture.height : 1);
        sc.iBackgroundInfo[0] = bgW;
        sc.iBackgroundInfo[1] = bgH;
        sc.iBackgroundInfo[2] = backgroundTexture.isCustomPhoto ? 1.0f : 0.0f;
        sc.iBackgroundInfo[3] = bgW / bgH;
        sc.iParams0[0] = p.speed;
        sc.iParams0[1] = p.intensity;
        sc.iParams0[2] = p.scale;
        sc.iParams0[3] = p.mouseReact;
        sc.iParams1[0] = p.audioReact;
        sc.iParams1[1] = p.blurGlow;
        sc.iParams1[2] = p.colorShiftEnabled ? p.colorShift : 0.0f;
        sc.iParams1[3] = p.vignette;
        sc.iBgColorA[0] = static_cast<float>(GetRValue(p.bgColorA)) / 255.0f;
        sc.iBgColorA[1] = static_cast<float>(GetGValue(p.bgColorA)) / 255.0f;
        sc.iBgColorA[2] = static_cast<float>(GetBValue(p.bgColorA)) / 255.0f;
        sc.iBgColorA[3] = p.colorShiftEnabled ? 1.0f : 0.0f;
        sc.iBgColorB[0] = static_cast<float>(GetRValue(p.bgColorB)) / 255.0f;
        sc.iBgColorB[1] = static_cast<float>(GetGValue(p.bgColorB)) / 255.0f;
        sc.iBgColorB[2] = static_cast<float>(GetBValue(p.bgColorB)) / 255.0f;
        sc.iBgColorB[3] = 1.0f;

        return renderer.RenderShaderThumbnail(tempPs.Get(), backgroundTexture.srv.Get(), sc, thumbW, thumbH, outBgra);
    };
    panelCallbacks.onCreateCustomShader = [&]() {
        const auto created = CreateNewCustomShader(shaderDir);
        if (!created.empty()) {
            selectShaderWithPerEffectSettings(created);
            OpenFileInEditor(created);
        }
    };
    panelCallbacks.onEditActiveShader = [&]() {
        OpenFileInEditor(shaderManager.GetActiveShaderPath());
    };
    panelCallbacks.onSelectPhoto = [&]() {
        const auto picked = OpenPhotoFileDialog();
        if (!picked.empty()) {
            loadPhoto(picked, true);
            slideshowElapsedSec = 0.0f;
            configManager.Save(appConfig);
            configDirty = false;
        }
    };
    panelCallbacks.onUseDesktopWallpaper = [&]() {
        const auto wp = GetCurrentWindowsWallpaperPath();
        if (!wp.empty()) {
            loadPhoto(wp, true);
            slideshowElapsedSec = 0.0f;
            configManager.Save(appConfig);
            configDirty = false;
        }
    };
    panelCallbacks.getPresetWallpapers = [&]() {
        return EnumeratePresetWallpapers(wallpaperDir);
    };
    panelCallbacks.onSelectPresetWallpaper = [&](const std::filesystem::path& path) {
        loadPhoto(path, true);
        slideshowElapsedSec = 0.0f;
        configManager.Save(appConfig);
        configDirty = false;
    };
    panelCallbacks.isAutoStartEnabled = []() {
        return IsAutoStartEnabled();
    };
    panelCallbacks.onToggleAutoStart = []() {
        SetAutoStartEnabled(!IsAutoStartEnabled());
    };
    panelCallbacks.isClockEnabled = [&]() {
        return appConfig.clockEnabled;
    };
    panelCallbacks.onToggleClock = [&]() {
        appConfig.clockEnabled = !appConfig.clockEnabled;
        configManager.Save(appConfig);
    };
    panelCallbacks.getClockPosition = [&]() {
        return appConfig.clockPosition;
    };
    panelCallbacks.onCycleClockPosition = [&]() {
        appConfig.clockPosition = (appConfig.clockPosition + 1) % 4;
        configManager.Save(appConfig);
    };
    panelCallbacks.getSlideshowMinutes = [&]() {
        return appConfig.slideshowMinutes;
    };
    panelCallbacks.onCycleSlideshow = [&]() {
        if (appConfig.slideshowMinutes <= 0) appConfig.slideshowMinutes = 1;
        else if (appConfig.slideshowMinutes == 1) appConfig.slideshowMinutes = 5;
        else if (appConfig.slideshowMinutes == 5) appConfig.slideshowMinutes = 15;
        else appConfig.slideshowMinutes = 0;
        slideshowElapsedSec = 0.0f;
        configManager.Save(appConfig);
    };
    panelCallbacks.isTurkishLanguage = [&]() {
        return appConfig.langTurkish;
    };
    panelCallbacks.onLanguageChanged = [&](bool isTr) {
        appConfig.langTurkish = isTr;
        configManager.Save(appConfig);
    };
    panelCallbacks.isLightTheme = [&]() {
        return appConfig.lightTheme;
    };
    panelCallbacks.onThemeChanged = [&](bool isLight) {
        appConfig.lightTheme = isLight;
        configManager.Save(appConfig);
    };
    panelCallbacks.getActivePhotoName = [&]() -> std::wstring {
        if (backgroundTexture.isCustomPhoto && !backgroundTexture.sourcePath.empty()) {
            return backgroundTexture.sourcePath.filename().wstring();
        }
        return L"(Default Gradient)";
    };
    panelCallbacks.getActivePhotoPath = [&]() -> std::filesystem::path {
        return backgroundTexture.isCustomPhoto ? backgroundTexture.sourcePath : std::filesystem::path{};
    };
    panelCallbacks.getActivePhotoSize = [&]() -> std::pair<UINT, UINT> {
        return { backgroundTexture.width, backgroundTexture.height };
    };
    panelCallbacks.getFpsMode = [&]() {
        return fpsMode;
    };
    panelCallbacks.onSelectFpsMode = [&](lse::FpsMode mode) {
        fpsMode = mode;
        appConfig.fpsMode = mode;
        configManager.Save(appConfig);
    };
    panelCallbacks.isManualPaused = [&]() {
        return manualPaused;
    };
    panelCallbacks.onTogglePause = [&]() {
        manualPaused = !manualPaused;
    };
    panelCallbacks.onReloadShaders = [&]() {
        if (shaderManager.ForceReload()) {
            renderer.ClearHistory();
        }
    };
    panelCallbacks.getParams = [&]() {
        return effectParams;
    };
    panelCallbacks.onParamsChanged = [&](const lse::EffectParams& updated) {
        effectParams = updated;
        if (!activeShaderKey.empty()) {
            appConfig.shaderParams[activeShaderKey] = updated;
        }
        configDirty = true;
        configSaveCooldown = 0.8f; // Debounced save so dragging sliders never stutters
    };
    panelCallbacks.onExit = [&]() {
        running = false;
        PostQuitMessage(0);
    };
    controlPanel.Create(hInstance, std::move(panelCallbacks));

    lse::TrayIcon trayIcon;
    lse::TrayCallbacks trayCallbacks{};
    trayCallbacks.onOpenStudio = [&]() {
        controlPanel.Toggle();
    };
    trayCallbacks.onExit = [&]() {
        running = false;
        PostQuitMessage(0);
    };

    trayIcon.Create(hInstance, std::move(trayCallbacks));

    HighPrecisionFrameLimiter frameLimiter;
    float elapsedTime = 0.0f;

    MSG msg{};
    while (running) {
        // Pump all pending Win32 messages (tray menu, display change, quit)
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (!running) {
            break;
        }

        const bool autoPaused = perfGuard.ShouldPause();
        const bool isPaused = manualPaused || autoPaused;

        if (isPaused != wasPaused) {
            audioAnalyzer.SetPaused(isPaused);
            if (!isPaused) {
                frameLimiter.Reset();
            }
            wasPaused = isPaused;
        }

        if (isPaused) {
            // Sleep with ~0% CPU/GPU while remaining immediately responsive to tray input
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
            continue;
        }

        const float dt = frameLimiter.BeginFrame();
        elapsedTime += dt;

        // Debounced config save after slider drags
        if (configDirty) {
            configSaveCooldown -= dt;
            if (configSaveCooldown <= 0.0f) {
                configManager.Save(appConfig);
                configDirty = false;
            }
        }

        // Smooth 1.5-second photo crossfade advance
        if (photoBlend < 1.0f) {
            photoBlend = std::min(1.0f, photoBlend + dt / 1.5f);
        }

        // Automatic wallpaper slideshow timer
        if (appConfig.slideshowMinutes > 0) {
            slideshowElapsedSec += dt;
            if (slideshowElapsedSec >= static_cast<float>(appConfig.slideshowMinutes * 60)) {
                slideshowElapsedSec = 0.0f;
                const auto slides = EnumeratePresetWallpapers(wallpaperDir);
                if (slides.size() > 1) {
                    slideshowIndex = (slideshowIndex + 1) % slides.size();
                    if (slides[slideshowIndex] == backgroundTexture.sourcePath) {
                        slideshowIndex = (slideshowIndex + 1) % slides.size();
                    }
                    if (loadPhoto(slides[slideshowIndex], true) && controlPanel.IsVisible()) {
                        controlPanel.RefreshState();
                    }
                }
            }
        }

        // Update desktop Clock & Date GPU texture (only redraws once per minute)
        if (appConfig.clockEnabled) {
            clockOverlay.UpdateIfNeeded(renderer.GetContext(), appConfig.langTurkish);
        }

        // Hot-reload active .hlsl / common.hlsli if modified on disk (~500ms poll interval)
        shaderManager.CheckHotReload();

        // Poll anti-cheat safe mouse state
        const lse::MouseState mouse = mouseTracker.Poll(
            desktopWindow.GetOriginX(),
            desktopWindow.GetOriginY(),
            desktopWindow.GetWidth(),
            desktopWindow.GetHeight()
        );

        // Fetch smoothed WASAPI FFT spectrum & energy
        const lse::AudioData audio = audioAnalyzer.GetAudioData();

        lse::ShaderConstants constants{};
        constants.iTime = elapsedTime;
        constants.iDeltaTime = dt;
        constants.iResolution[0] = static_cast<float>(renderer.GetWidth());
        constants.iResolution[1] = static_cast<float>(renderer.GetHeight());
        constants.iMouse[0] = mouse.x;
        constants.iMouse[1] = mouse.y;
        constants.iMouse[2] = mouse.leftDown;
        constants.iMouse[3] = mouse.rightDown;
        std::memcpy(constants.iAudioBands, audio.bands.data(), sizeof(constants.iAudioBands));
        std::memcpy(constants.iAudioEnergy, audio.energy.data(), sizeof(constants.iAudioEnergy));
        const float bgW = static_cast<float>(backgroundTexture.width > 0 ? backgroundTexture.width : 1);
        const float bgH = static_cast<float>(backgroundTexture.height > 0 ? backgroundTexture.height : 1);
        constants.iBackgroundInfo[0] = bgW;
        constants.iBackgroundInfo[1] = bgH;
        constants.iBackgroundInfo[2] = backgroundTexture.isCustomPhoto ? 1.0f : 0.0f;
        constants.iBackgroundInfo[3] = bgW / bgH;
        constants.iParams0[0] = effectParams.speed;
        constants.iParams0[1] = effectParams.intensity;
        constants.iParams0[2] = effectParams.scale;
        constants.iParams0[3] = effectParams.mouseReact;
        constants.iParams1[0] = effectParams.audioReact;
        constants.iParams1[1] = effectParams.blurGlow;
        constants.iParams1[2] = effectParams.colorShiftEnabled ? effectParams.colorShift : 0.0f;
        constants.iParams1[3] = effectParams.vignette;
        constants.iBgColorA[0] = static_cast<float>(GetRValue(effectParams.bgColorA)) / 255.0f;
        constants.iBgColorA[1] = static_cast<float>(GetGValue(effectParams.bgColorA)) / 255.0f;
        constants.iBgColorA[2] = static_cast<float>(GetBValue(effectParams.bgColorA)) / 255.0f;
        constants.iBgColorA[3] = effectParams.colorShiftEnabled ? 1.0f : 0.0f;
        constants.iBgColorB[0] = static_cast<float>(GetRValue(effectParams.bgColorB)) / 255.0f;
        constants.iBgColorB[1] = static_cast<float>(GetGValue(effectParams.bgColorB)) / 255.0f;
        constants.iBgColorB[2] = static_cast<float>(GetBValue(effectParams.bgColorB)) / 255.0f;
        constants.iBgColorB[3] = photoBlend;

        // Compute desktop Clock UV rect based on user's chosen corner/center position
        float clockUvRect[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        ID3D11ShaderResourceView* clockSrv = nullptr;
        if (appConfig.clockEnabled && clockOverlay.GetSRV()) {
            const float rw = static_cast<float>(std::max<UINT>(1, renderer.GetWidth()));
            const float rh = static_cast<float>(std::max<UINT>(1, renderer.GetHeight()));
            const float cw = static_cast<float>(clockOverlay.GetWidth()) / rw;
            const float ch = static_cast<float>(clockOverlay.GetHeight()) / rh;
            const float mx = 42.0f / rw;
            const float my = 42.0f / rh;
            const float botMargin = 86.0f / rh; // Clear Windows taskbar

            float x0 = 1.0f - mx - cw;
            float y0 = my;
            if (appConfig.clockPosition == 1) {        // Center
                x0 = 0.5f - cw * 0.5f;
                y0 = 0.16f;
            } else if (appConfig.clockPosition == 2) { // Bottom-Left
                x0 = mx;
                y0 = 1.0f - botMargin - ch;
            } else if (appConfig.clockPosition == 3) { // Bottom-Right
                x0 = 1.0f - mx - cw;
                y0 = 1.0f - botMargin - ch;
            }
            clockUvRect[0] = x0;
            clockUvRect[1] = y0;
            clockUvRect[2] = x0 + cw;
            clockUvRect[3] = y0 + ch;
            clockSrv = clockOverlay.GetSRV();
        }

        const bool useVSync = (fpsMode == lse::FpsMode::VSync);
        renderer.RenderFrame(
            shaderManager.GetActivePixelShader(),
            constants,
            useVSync,
            backgroundTexture.srv.Get(),
            prevBackgroundTexture.srv.Get(),
            clockSrv,
            clockUvRect
        );

        if (fpsMode == lse::FpsMode::Fps30) {
            frameLimiter.WaitForTargetFps(30.0);
        } else if (fpsMode == lse::FpsMode::Fps60) {
            frameLimiter.WaitForTargetFps(60.0);
        }
    }

    // Save latest per-shader settings before clean shutdown
    if (!activeShaderKey.empty()) {
        appConfig.shaderParams[activeShaderKey] = effectParams;
    }
    configManager.Save(appConfig);

    // Clean shutdown in reverse dependency order
    audioAnalyzer.Stop();
    clockOverlay.Shutdown();
    controlPanel.Destroy();
    trayIcon.Destroy();
    renderer.Shutdown();
    desktopWindow.Destroy();

    if (singleInstanceMutex) {
        CloseHandle(singleInstanceMutex);
    }

    return 0;
}

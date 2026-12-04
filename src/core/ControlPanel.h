#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/TrayIcon.h"

namespace lse {

struct EffectParams {
    float speed      = 1.0f; // 0.0 .. 3.0
    float intensity  = 1.0f; // 0.0 .. 2.5
    float scale      = 1.0f; // 0.3 .. 2.5
    float mouseReact = 1.0f; // 0.0 .. 2.5
    float audioReact = 1.0f; // 0.0 .. 2.5
    float blurGlow   = 1.0f; // 0.0 .. 2.5
    float colorShift = 0.0f; // 0.0 .. 1.0
    float vignette   = 0.5f; // 0.0 .. 1.5
    bool  colorShiftEnabled = false;
    COLORREF bgColorA = RGB(29, 46, 94);
    COLORREF bgColorB = RGB(76, 45, 140);
};

struct ControlPanelCallbacks {
    std::function<std::vector<std::filesystem::path>()> getShaderList;
    std::function<std::filesystem::path()> getActiveShader;
    std::function<void(const std::filesystem::path&)> onSelectShader;
    std::function<bool(const std::filesystem::path&, UINT, UINT, std::vector<uint8_t>&)> renderShaderThumbnail;
    std::function<void()> onCreateCustomShader;
    std::function<void()> onEditActiveShader;
    std::function<void()> onSelectPhoto;
    std::function<void()> onUseDesktopWallpaper;
    std::function<std::vector<std::filesystem::path>()> getPresetWallpapers;
    std::function<void(const std::filesystem::path&)> onSelectPresetWallpaper;
    std::function<std::wstring()> getActivePhotoName;
    std::function<std::filesystem::path()> getActivePhotoPath;
    std::function<std::pair<UINT, UINT>()> getActivePhotoSize;
    std::function<bool()> isAutoStartEnabled;
    std::function<void()> onToggleAutoStart;
    std::function<bool()> isClockEnabled;
    std::function<void()> onToggleClock;
    std::function<int()> getClockPosition;
    std::function<void()> onCycleClockPosition;
    std::function<int()> getSlideshowMinutes;
    std::function<void()> onCycleSlideshow;
    std::function<bool()> isTurkishLanguage;
    std::function<void(bool)> onLanguageChanged;
    std::function<bool()> isLightTheme;
    std::function<void(bool)> onThemeChanged;
    std::function<FpsMode()> getFpsMode;
    std::function<void(FpsMode)> onSelectFpsMode;
    std::function<bool()> isManualPaused;
    std::function<void()> onTogglePause;
    std::function<void()> onReloadShaders;
    std::function<EffectParams()> getParams;
    std::function<void(const EffectParams&)> onParamsChanged;
    std::function<void()> onExit;
};

class ControlPanel {
public:
    ControlPanel() = default;
    ~ControlPanel();

    ControlPanel(const ControlPanel&) = delete;
    ControlPanel& operator=(const ControlPanel&) = delete;

    bool Create(HINSTANCE hInstance, ControlPanelCallbacks callbacks);
    void Destroy();

    void Show();
    void Hide();
    void Toggle();
    bool IsVisible() const;

    void RefreshState();
    void InvalidatePhotoShaderThumbnails();

private:
    enum class Language { TR = 0, EN = 1 };
    enum class FilterTab { All = 0, Photo = 1, Shaders = 2 };

    enum class ButtonId {
        None = 0,
        ThemeToggle,
        LangToggle,
        AutoStartToggle,
        TabAll,
        TabPhoto,
        TabShaders,
        NewShader,
        EditShader,
        SelectPhoto,
        DesktopWallpaper,
        SlideshowCycle,
        ClockToggle,
        ClockPosCycle,
        PresetDefault,
        PresetCalm,
        PresetNeon,
        ColorShiftToggle,
        PickBgColorA,
        PickBgColorB,
        Fps30,
        Fps60,
        FpsVSync,
        PauseResume,
        Reload,
        ExitApp
    };

    struct UiButton {
        ButtonId id = ButtonId::None;
        D2D1_RECT_F rect{};
        bool primary = false;
        bool subtle = false;
        bool smallFont = false;
    };

    struct GalleryThumb {
        std::filesystem::path path;
        D2D1_RECT_F rect{};
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    };

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool InitDirect2D();
    bool EnsureRenderTarget();
    void DiscardRenderTarget();
    Microsoft::WRL::ComPtr<ID2D1Bitmap> LoadD2DBitmapFromFile(const std::filesystem::path& path, UINT maxWidth) const;
    ID2D1Bitmap* GetOrCreateShaderThumb(const std::filesystem::path& shaderPath);
    void ReloadGalleryThumbnails();
    void RebuildFilteredShaders();
    void BuildLayout();
    void Paint();

    D2D1_RECT_F GetShaderCardRect(int index) const;
    int HitTestShaderCard(float x, float y) const;

    const wchar_t* ButtonLabel(ButtonId id, bool paused, bool autoStart) const;
    const wchar_t* SliderLabel(int idx) const;

    void HandleMouseMove(float x, float y);
    void HandleMouseDown(float x, float y);
    void HandleMouseUp();
    void HandleMouseWheel(int delta);
    void UpdateSliderFromMouseX(int sliderIdx, float mouseX);
    void TriggerButton(ButtonId id);
    float GetParamByIndex(int idx) const;
    void SetParamByIndex(int idx, float value);

    static constexpr const wchar_t* kWindowClassName = L"LiveDeskPlus_ProGraphiteStudioClass";
    static constexpr int kClientW = 1240;
    static constexpr int kClientH = 790;
    static constexpr int kNumSliders = 8;
    static constexpr int kNumBgSwatches = 10;
    static constexpr int kGridCols = 3;

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    HICON appIcon_ = nullptr;
    bool classRegistered_ = false;
    bool trackingMouse_ = false;

    // Direct2D / DirectWrite resources
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> solidBrush_;

    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> shaderThumbCache_;
    std::filesystem::path lastThumbPhotoPath_;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBrand_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSection_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtCardTitle_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtRegular_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBtn_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSmall_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBadge_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtValue_;

    // Layout regions
    D2D1_RECT_F photoStripRect_{};
    D2D1_RECT_F gridViewport_{};
    D2D1_RECT_F inspectorRect_{};
    D2D1_RECT_F sliderTracks_[kNumSliders] = {};
    D2D1_RECT_F sliderHitRects_[kNumSliders] = {};
    D2D1_RECT_F bgSwatchRects_[kNumBgSwatches] = {};
    D2D1_RECT_F websiteLinkRect_{};
    std::vector<UiButton> buttons_;
    std::vector<GalleryThumb> galleryThumbs_;

    // State
    ControlPanelCallbacks callbacks_{};
    Language lang_ = Language::TR;
    bool lightTheme_ = false;
    FilterTab activeTab_ = FilterTab::All;
    std::vector<std::filesystem::path> allShaders_;
    std::vector<std::filesystem::path> filteredShaders_;
    std::filesystem::path activeShaderPath_;
    int hoveredShaderIdx_ = -1;
    int hoveredGalleryIdx_ = -1;
    int hoveredSwatchIdx_ = -1;
    bool hoveredWebsite_ = false;
    float scrollOffset_ = 0.0f;
    float maxScroll_ = 0.0f;

    ButtonId hoveredButton_ = ButtonId::None;
    ButtonId pressedButton_ = ButtonId::None;
    int hoveredSlider_ = -1;
    int draggingSlider_ = -1;

    EffectParams params_{};
};

} // namespace lse

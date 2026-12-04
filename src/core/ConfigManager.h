#pragma once

#include <windows.h>
#include <filesystem>
#include <string>
#include <unordered_map>

#include "core/ControlPanel.h"
#include "core/TrayIcon.h"

namespace lse {

struct AppConfig {
    std::wstring activeShaderName = L"06_photo_water_ripples.hlsl";
    std::wstring activePhotoPath;
    FpsMode fpsMode = FpsMode::Fps60;
    bool langTurkish = true;
    bool lightTheme = false;
    bool clockEnabled = true;
    int clockPosition = 0;       // 0=TopRight, 1=Center, 2=BottomLeft, 3=BottomRight
    int slideshowMinutes = 0;    // 0=Off, 1, 5, 15
    std::unordered_map<std::wstring, EffectParams> shaderParams;
};

class ConfigManager {
public:
    ConfigManager();

    bool Load(AppConfig& outConfig) const;
    bool Save(const AppConfig& config) const;

    const std::filesystem::path& GetConfigPath() const { return configPath_; }

private:
    std::filesystem::path configPath_;
};

} // namespace lse

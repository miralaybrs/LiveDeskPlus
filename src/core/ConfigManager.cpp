#include "core/ConfigManager.h"

#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace lse {

namespace {

std::wstring Trim(const std::wstring& s) {
    const size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return {};
    const size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

float ParseFloat(const std::wstring& v, float fallback) {
    try { return std::stof(v); } catch (...) { return fallback; }
}

int ParseInt(const std::wstring& v, int fallback) {
    try { return std::stoi(v); } catch (...) { return fallback; }
}

COLORREF ParseColor(const std::wstring& v, COLORREF fallback) {
    unsigned int rgb = 0;
    if (swscanf(v.c_str(), L"%x", &rgb) == 1) {
        return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }
    return fallback;
}

std::wstring FormatColor(COLORREF c) {
    wchar_t buf[16] = {};
    swprintf(buf, ARRAYSIZE(buf), L"%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
    return buf;
}

} // namespace

ConfigManager::ConfigManager() {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
        std::filesystem::path dir = std::filesystem::path(appData) / L"LiveDeskPlus";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        configPath_ = dir / L"config.ini";
    } else {
        configPath_ = std::filesystem::current_path() / L"config.ini";
    }
}

bool ConfigManager::Load(AppConfig& outConfig) const {
    std::ifstream ifs(configPath_, std::ios::binary);
    if (!ifs) {
        return false;
    }

    std::string rawLine;
    std::wstring currentSection;

    while (std::getline(ifs, rawLine)) {
        std::wstring line = Trim(Utf8ToWide(rawLine));
        if (line.empty() || line[0] == L'#' || line[0] == L';') continue;

        if (line.front() == L'[' && line.back() == L']') {
            currentSection = Trim(line.substr(1, line.size() - 2));
            continue;
        }

        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;

        const std::wstring key = Trim(line.substr(0, eq));
        const std::wstring val = Trim(line.substr(eq + 1));

        if (currentSection == L"General") {
            if (key == L"ActiveShader")         outConfig.activeShaderName = val;
            else if (key == L"ActivePhoto")     outConfig.activePhotoPath = val;
            else if (key == L"FpsMode")         outConfig.fpsMode = static_cast<FpsMode>(std::clamp(ParseInt(val, 1), 0, 2));
            else if (key == L"LangTurkish")     outConfig.langTurkish = (ParseInt(val, 1) != 0);
            else if (key == L"LightTheme")      outConfig.lightTheme = (ParseInt(val, 0) != 0);
            else if (key == L"ClockEnabled")    outConfig.clockEnabled = (ParseInt(val, 1) != 0);
            else if (key == L"ClockPosition")   outConfig.clockPosition = std::clamp(ParseInt(val, 0), 0, 3);
            else if (key == L"SlideshowMinutes") outConfig.slideshowMinutes = ParseInt(val, 0);
        } else if (currentSection.rfind(L"Shader:", 0) == 0) {
            const std::wstring shaderName = currentSection.substr(7);
            auto& p = outConfig.shaderParams[shaderName];
            if (key == L"Speed")             p.speed = ParseFloat(val, p.speed);
            else if (key == L"Intensity")    p.intensity = ParseFloat(val, p.intensity);
            else if (key == L"Scale")        p.scale = ParseFloat(val, p.scale);
            else if (key == L"MouseReact")   p.mouseReact = ParseFloat(val, p.mouseReact);
            else if (key == L"AudioReact")   p.audioReact = ParseFloat(val, p.audioReact);
            else if (key == L"BlurGlow")     p.blurGlow = ParseFloat(val, p.blurGlow);
            else if (key == L"ColorShift")   p.colorShift = ParseFloat(val, p.colorShift);
            else if (key == L"Vignette")     p.vignette = ParseFloat(val, p.vignette);
            else if (key == L"ColorShiftOn") p.colorShiftEnabled = (ParseInt(val, 0) != 0);
            else if (key == L"BgColorA")     p.bgColorA = ParseColor(val, p.bgColorA);
            else if (key == L"BgColorB")     p.bgColorB = ParseColor(val, p.bgColorB);
        }
    }

    return true;
}

bool ConfigManager::Save(const AppConfig& config) const {
    std::error_code ec;
    std::filesystem::create_directories(configPath_.parent_path(), ec);

    std::ofstream ofs(configPath_, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return false;
    }

    auto writeLine = [&](const std::wstring& w) {
        ofs << WideToUtf8(w) << "\n";
    };

    writeLine(L"# LIVEDESK PLUS v1.1 Configuration");
    writeLine(L"[General]");
    writeLine(L"ActiveShader=" + config.activeShaderName);
    writeLine(L"ActivePhoto=" + config.activePhotoPath);
    writeLine(L"FpsMode=" + std::to_wstring(static_cast<int>(config.fpsMode)));
    writeLine(L"LangTurkish=" + std::wstring(config.langTurkish ? L"1" : L"0"));
    writeLine(L"LightTheme=" + std::wstring(config.lightTheme ? L"1" : L"0"));
    writeLine(L"ClockEnabled=" + std::wstring(config.clockEnabled ? L"1" : L"0"));
    writeLine(L"ClockPosition=" + std::to_wstring(config.clockPosition));
    writeLine(L"SlideshowMinutes=" + std::to_wstring(config.slideshowMinutes));
    writeLine(L"");

    for (const auto& [name, p] : config.shaderParams) {
        if (name.empty()) continue;
        writeLine(L"[Shader:" + name + L"]");
        wchar_t buf[64] = {};
        auto wf = [&](const wchar_t* k, float v) {
            swprintf(buf, ARRAYSIZE(buf), L"%ls=%.3f", k, v);
            writeLine(buf);
        };
        wf(L"Speed", p.speed);
        wf(L"Intensity", p.intensity);
        wf(L"Scale", p.scale);
        wf(L"MouseReact", p.mouseReact);
        wf(L"AudioReact", p.audioReact);
        wf(L"BlurGlow", p.blurGlow);
        wf(L"ColorShift", p.colorShift);
        wf(L"Vignette", p.vignette);
        writeLine(std::wstring(L"ColorShiftOn=") + (p.colorShiftEnabled ? L"1" : L"0"));
        writeLine(L"BgColorA=" + FormatColor(p.bgColorA));
        writeLine(L"BgColorB=" + FormatColor(p.bgColorB));
        writeLine(L"");
    }

    return true;
}

} // namespace lse

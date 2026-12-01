#include "graphics/ShaderManager.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cwctype>
#include <string>

namespace lse {

void ShaderManager::Initialize(ID3D11Device* device, const std::filesystem::path& shaderDir) {
    device_ = device;
    shaderDir_ = shaderDir;
    lastPollTime_ = std::chrono::steady_clock::now();
}

std::vector<std::filesystem::path> ShaderManager::EnumerateShaders() const {
    std::vector<std::filesystem::path> result;
    std::error_code ec;
    if (!std::filesystem::exists(shaderDir_, ec)) {
        return result;
    }

    for (const auto& entry : std::filesystem::directory_iterator(shaderDir_, ec)) {
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        std::wstring ext = entry.path().extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (ext == L".hlsl") {
            result.push_back(entry.path());
        }
    }

    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.filename().wstring() < b.filename().wstring();
    });

    return result;
}

std::filesystem::file_time_type ShaderManager::SafeLastWriteTime(const std::filesystem::path& path) const {
    std::error_code ec;
    auto t = std::filesystem::last_write_time(path, ec);
    if (ec) {
        return std::filesystem::file_time_type{};
    }
    return t;
}

bool ShaderManager::CompilePixelShader(
    const std::filesystem::path& shaderPath,
    Microsoft::WRL::ComPtr<ID3D11PixelShader>& outShader) const {
    if (!device_) {
        return false;
    }

    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
#ifdef _DEBUG
    flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

    Microsoft::WRL::ComPtr<ID3DBlob> shaderBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3DCompileFromFile(
        shaderPath.c_str(),
        nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        "main",
        "ps_5_0",
        flags,
        0,
        &shaderBlob,
        &errorBlob
    );

    if (FAILED(hr)) {
        std::string msg = "[LiveShaderEngine] Shader compile failed: " + shaderPath.string() + "\n";
        if (errorBlob && errorBlob->GetBufferPointer()) {
            msg.append(static_cast<const char*>(errorBlob->GetBufferPointer()), errorBlob->GetBufferSize());
            msg.push_back('\n');
        }
        OutputDebugStringA(msg.c_str());
        return false;
    }

    Microsoft::WRL::ComPtr<ID3D11PixelShader> newShader;
    hr = device_->CreatePixelShader(
        shaderBlob->GetBufferPointer(),
        shaderBlob->GetBufferSize(),
        nullptr,
        &newShader
    );

    if (FAILED(hr)) {
        std::string msg = "[LiveShaderEngine] CreatePixelShader failed for: " + shaderPath.string() + "\n";
        OutputDebugStringA(msg.c_str());
        return false;
    }

    outShader = std::move(newShader);
    return true;
}

bool ShaderManager::LoadShader(const std::filesystem::path& shaderPath) {
    Microsoft::WRL::ComPtr<ID3D11PixelShader> compiled;
    if (!CompilePixelShader(shaderPath, compiled)) {
        // Keep previous working shader active
        return false;
    }

    activePixelShader_ = std::move(compiled);
    activeShaderPath_ = shaderPath;
    lastShaderWriteTime_ = SafeLastWriteTime(activeShaderPath_);
    lastCommonWriteTime_ = SafeLastWriteTime(shaderDir_ / L"common.hlsli");
    lastPollTime_ = std::chrono::steady_clock::now();

    std::string okMsg = "[LiveShaderEngine] Loaded shader: " + shaderPath.string() + "\n";
    OutputDebugStringA(okMsg.c_str());
    return true;
}

bool ShaderManager::ForceReload() {
    if (activeShaderPath_.empty()) {
        return false;
    }
    return LoadShader(activeShaderPath_);
}

bool ShaderManager::CheckHotReload() {
    if (activeShaderPath_.empty()) {
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastPollTime_);
    if (elapsed.count() < 500) {
        return false;
    }
    lastPollTime_ = now;

    const auto currentShaderTime = SafeLastWriteTime(activeShaderPath_);
    const auto currentCommonTime = SafeLastWriteTime(shaderDir_ / L"common.hlsli");

    const bool shaderChanged = (currentShaderTime != std::filesystem::file_time_type{} &&
                                currentShaderTime != lastShaderWriteTime_);
    const bool commonChanged = (currentCommonTime != std::filesystem::file_time_type{} &&
                                currentCommonTime != lastCommonWriteTime_);

    if (!shaderChanged && !commonChanged) {
        return false;
    }

    // Update recorded timestamps immediately so a broken edit doesn't spam recompiles every 500ms
    lastShaderWriteTime_ = currentShaderTime;
    lastCommonWriteTime_ = currentCommonTime;

    Microsoft::WRL::ComPtr<ID3D11PixelShader> compiled;
    if (CompilePixelShader(activeShaderPath_, compiled)) {
        activePixelShader_ = std::move(compiled);
        std::string msg = "[LiveShaderEngine] Hot-reloaded shader: " + activeShaderPath_.string() + "\n";
        OutputDebugStringA(msg.c_str());
        return true;
    }

    // Keep previous working shader active on compile error
    return false;
}

} // namespace lse

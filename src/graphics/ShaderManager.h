#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <chrono>
#include <filesystem>
#include <vector>

namespace lse {

class ShaderManager {
public:
    ShaderManager() = default;
    ~ShaderManager() = default;

    ShaderManager(const ShaderManager&) = delete;
    ShaderManager& operator=(const ShaderManager&) = delete;

    void Initialize(ID3D11Device* device, const std::filesystem::path& shaderDir);

    // Scans shaders/ directory and returns all .hlsl files sorted alphabetically.
    std::vector<std::filesystem::path> EnumerateShaders() const;

    // Compiles and activates the given .hlsl pixel shader.
    // On failure, keeps the previous working shader active and logs errors to OutputDebugStringA.
    bool LoadShader(const std::filesystem::path& shaderPath);

    // Forces an immediate recompile of the active shader.
    bool ForceReload();

    // Polls file timestamps every ~500ms and hot-reloads if modified.
    // Returns true if a hot-reload succeeded.
    bool CheckHotReload();

    ID3D11PixelShader* GetActivePixelShader() const { return activePixelShader_.Get(); }
    const std::filesystem::path& GetActiveShaderPath() const { return activeShaderPath_; }

    // Compiles a pixel shader into outShader without changing the active shader (used for GPU thumbnails).
    bool CompilePixelShader(const std::filesystem::path& shaderPath,
                            Microsoft::WRL::ComPtr<ID3D11PixelShader>& outShader) const;

private:
    std::filesystem::file_time_type SafeLastWriteTime(const std::filesystem::path& path) const;

    ID3D11Device* device_ = nullptr;
    std::filesystem::path shaderDir_;
    std::filesystem::path activeShaderPath_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> activePixelShader_;

    std::filesystem::file_time_type lastShaderWriteTime_{};
    std::filesystem::file_time_type lastCommonWriteTime_{};
    std::chrono::steady_clock::time_point lastPollTime_{};
};

} // namespace lse

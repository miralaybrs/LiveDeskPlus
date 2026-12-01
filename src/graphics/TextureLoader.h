#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>

namespace lse {

struct LoadedTexture {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    UINT width = 0;
    UINT height = 0;
    bool isCustomPhoto = false;
    std::filesystem::path sourcePath;
};

// Native Windows Imaging Component (WIC) image loader (PNG, JPG, BMP, WEBP, GIF, TIF).
// Generates full mip chains on the GPU so shaders can use SampleLevel for fast hardware blur.
class TextureLoader {
public:
    static bool LoadFromFile(
        ID3D11Device* device,
        ID3D11DeviceContext* context,
        const std::filesystem::path& filePath,
        LoadedTexture& outTexture
    );

    static bool CreateFallbackTexture(
        ID3D11Device* device,
        ID3D11DeviceContext* context,
        LoadedTexture& outTexture
    );
};

} // namespace lse

#include "course/RailSceneryImpact.h"
#include "course/RailVehicleBreakawayGeometry.h"
#include "AppSceneResources.h"
#include "course/RailRouteHazards.h"
#include "course/RailFangModel.h"
#include "course/RailVeilModel.h"
#include "course/RailCavernLightning.h"

#include <cassert>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "AppLogFile.h"
#include "CaveSubjectMaterial.h"
#include "AppRenderResources.h"
#include "AppRuntimeConfig.h"
#include "AppRuntimeUtils.h"
#include "ModelLoaderAssimp.h"
#include "course/RailVehicleOccupantActor.h"
#include "course/RailVehicleRenderer.h"
#include "course/RailBoostPresentation.h"

using Microsoft::WRL::ComPtr;

namespace {

    std::string NormalizeResourcePathKey(const std::string& pathText) {
        if (pathText.empty()) {
            return {};
        }
        std::string key = std::filesystem::path(pathText)
            .lexically_normal()
            .generic_string();
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char value) {
            return static_cast<char>(std::tolower(value));
        });
        return key;
    }

    struct SphereVertex {
        float position[4];
        float texcoord[2];
        float normal[3];
    };

    struct SkyboxVertex {
        ge3::Vector4 position;
    };

    struct RingVertex {
        ge3::Vector4 position;
        ge3::Vector2 texcoord;
        ge3::Vector3 normal;
    };

    struct CylinderVertex {
        ge3::Vector4 position;
        ge3::Vector2 texcoord;
        ge3::Vector3 normal;
    };

    struct SpearVertex {
        ge3::Vector4 position;
        ge3::Vector2 texcoord;
        ge3::Vector3 normal;
    };

    struct OrbitRibbonVertex {
        ge3::Vector4 position;
        ge3::Vector2 texcoord;
        ge3::Vector3 normal;
    };

    constexpr uint32_t kSkinningDescriptorBaseIndex = 20;
    constexpr uint32_t kSkinningDescriptorStride = 4;

    uint32_t GetSkinningDescriptorBaseIndex(uint32_t modelIndex) {
        return kSkinningDescriptorBaseIndex + modelIndex * kSkinningDescriptorStride;
    }

    ComPtr<ID3D12Resource> CreateDepthShadowTexture(
        ID3D12Device* device,
        uint32_t width,
        uint32_t height,
        D3D12_RESOURCE_STATES initialState) {
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resourceDesc.Width = width;
        resourceDesc.Height = height;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        D3D12_CLEAR_VALUE clearValue{};
        clearValue.Format = DXGI_FORMAT_D32_FLOAT;
        clearValue.DepthStencil.Depth = 1.0f;
        clearValue.DepthStencil.Stencil = 0;

        ComPtr<ID3D12Resource> resource;
        const HRESULT hr = device->CreateCommittedResource(
            &heapProperties,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            initialState,
            &clearValue,
            IID_PPV_ARGS(&resource));
        assert(SUCCEEDED(hr));
        return resource;
    }

    DirectX::ScratchImage CreateSolidColorTexture(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        DirectX::ScratchImage image;
        const HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1);
        assert(SUCCEEDED(hr));
        uint8_t* pixels = image.GetPixels();
        assert(pixels != nullptr);
        pixels[0] = r;
        pixels[1] = g;
        pixels[2] = b;
        pixels[3] = a;
        return image;
    }

    float Hash2D(int32_t x, int32_t y, uint32_t seed) {
        uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u;
        h ^= static_cast<uint32_t>(y) * 0xd8163841u;
        h ^= seed * 0xcb1ab31fu;
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return static_cast<float>(h & 0x00ffffffu) / static_cast<float>(0x01000000u);
    }

    float SmoothNoise2D(float x, float y, uint32_t seed) {
        const float ix = std::floor(x);
        const float iy = std::floor(y);
        float fx = x - ix;
        float fy = y - iy;
        fx = fx * fx * (3.0f - 2.0f * fx);
        fy = fy * fy * (3.0f - 2.0f * fy);
        const int32_t x0 = static_cast<int32_t>(ix);
        const int32_t y0 = static_cast<int32_t>(iy);
        const float n00 = Hash2D(x0, y0, seed);
        const float n10 = Hash2D(x0 + 1, y0, seed);
        const float n01 = Hash2D(x0, y0 + 1, seed);
        const float n11 = Hash2D(x0 + 1, y0 + 1, seed);
        const float nx0 = std::lerp(n00, n10, fx);
        const float nx1 = std::lerp(n01, n11, fx);
        return std::lerp(nx0, nx1, fy);
    }

    uint8_t ToByte(float value) {
        return static_cast<uint8_t>((std::clamp)(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    bool IsDdsFile(const std::filesystem::path& path) {
        std::wstring extension = path.extension().wstring();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t c) {
            return static_cast<wchar_t>(std::towlower(c));
        });
        return extension == L".dds";
    }

    bool LoadLinearTextureFile(const std::filesystem::path& path, DirectX::ScratchImage& output) {
        DirectX::ScratchImage image;
        const std::string pathString = path.string();
        const std::wstring pathWide = ConvertString(pathString);

        HRESULT hr = S_OK;
        if (IsDdsFile(path)) {
            hr = DirectX::LoadFromDDSFile(pathWide.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image);
        } else {
            hr = DirectX::LoadFromWICFile(pathWide.c_str(), DirectX::WIC_FLAGS_NONE, nullptr, image);
        }
        if (FAILED(hr)) {
            return false;
        }

        const DirectX::TexMetadata& metadata = image.GetMetadata();
        if (metadata.IsCubemap() || DirectX::IsCompressed(metadata.format) || metadata.mipLevels > 1) {
            output = std::move(image);
            return true;
        }

        DirectX::ScratchImage mipImages;
        hr = DirectX::GenerateMipMaps(
            image.GetImages(),
            image.GetImageCount(),
            metadata,
            DirectX::TEX_FILTER_DEFAULT,
            0,
            mipImages);
        if (FAILED(hr)) {
            output = std::move(image);
            return true;
        }

        output = std::move(mipImages);
        return true;
    }

    bool CopyScratchImageToArray(
        const DirectX::ScratchImage& source,
        uint32_t arraySize,
        DirectX::ScratchImage& output) {
        const DirectX::TexMetadata& metadata = source.GetMetadata();
        if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.IsCubemap() || metadata.arraySize == 0) {
            return false;
        }

        const HRESULT hr = output.Initialize2D(
            metadata.format,
            metadata.width,
            metadata.height,
            arraySize,
            metadata.mipLevels);
        if (FAILED(hr)) {
            return false;
        }

        for (uint32_t layerIndex = 0; layerIndex < arraySize; ++layerIndex) {
            const size_t sourceLayer = static_cast<size_t>(layerIndex) % metadata.arraySize;
            for (size_t mipLevel = 0; mipLevel < metadata.mipLevels; ++mipLevel) {
                const DirectX::Image* src = source.GetImage(mipLevel, sourceLayer, 0);
                const DirectX::Image* dst = output.GetImage(mipLevel, layerIndex, 0);
                if (src == nullptr || dst == nullptr || src->pixels == nullptr || dst->pixels == nullptr) {
                    return false;
                }
                std::memcpy(dst->pixels, src->pixels, (std::min)(dst->slicePitch, src->slicePitch));
            }
        }

        return true;
    }

    enum class TerrainPbrTextureKind {
        kBaseColor,
        kNormal,
        kOrm,
        kHeight,
    };

    DirectX::ScratchImage CreateSolidColorTextureSized(
        uint32_t width,
        uint32_t height,
        const std::array<uint8_t, 4>& color) {
        DirectX::ScratchImage image;
        const HRESULT hr = image.Initialize2D(
            DXGI_FORMAT_R8G8B8A8_UNORM,
            width,
            height,
            1,
            1);
        assert(SUCCEEDED(hr));
        const DirectX::Image* baseImage = image.GetImage(0, 0, 0);
        assert(baseImage != nullptr && baseImage->pixels != nullptr);
        for (uint32_t y = 0; y < height; ++y) {
            uint8_t* row = baseImage->pixels + static_cast<size_t>(y) * baseImage->rowPitch;
            for (uint32_t x = 0; x < width; ++x) {
                uint8_t* destination = row + static_cast<size_t>(x) * 4u;
                destination[0] = color[0];
                destination[1] = color[1];
                destination[2] = color[2];
                destination[3] = color[3];
            }
        }
        return image;
    }

    const std::filesystem::path& TerrainPbrTexturePath(
        const TerrainPbrMaterialDefinition& material,
        TerrainPbrTextureKind kind) {
        switch (kind) {
        case TerrainPbrTextureKind::kBaseColor:
            return material.baseColorPath;
        case TerrainPbrTextureKind::kNormal:
            return material.normalPath;
        case TerrainPbrTextureKind::kOrm:
            return material.ormPath;
        case TerrainPbrTextureKind::kHeight:
            return material.heightPath;
        }
        return material.baseColorPath;
    }

    std::array<uint8_t, 4> TerrainPbrFallbackColor(
        const TerrainPbrMaterialDefinition& material,
        size_t layerIndex,
        TerrainPbrTextureKind kind) {
        switch (kind) {
        case TerrainPbrTextureKind::kBaseColor: {
            constexpr std::array<std::array<uint8_t, 4>, TerrainMaterialLibrary::kLayerCount>
                kColors = {{
                    {{184, 137, 88, 255}}, {{92, 82, 76, 255}}, {{198, 158, 98, 255}},
                }};
            return kColors[(std::min)(layerIndex, kColors.size() - 1u)];
        }
        case TerrainPbrTextureKind::kNormal:
            return {{128, 128, 255, 255}};
        case TerrainPbrTextureKind::kOrm:
            return {{
                255,
                255,
                0,
                255,
            }};
        case TerrainPbrTextureKind::kHeight:
            return {{128, 128, 128, 255}};
        }
        return {{255, 255, 255, 255}};
    }

    bool LoadNormalizedTerrainPbrSource(
        const std::filesystem::path& path,
        uint32_t targetSize,
        const std::array<uint8_t, 4>& fallbackColor,
        DirectX::ScratchImage& output,
        bool& loadedFromFile) {
        loadedFromFile = false;
        DirectX::ScratchImage source;
        if (!path.empty() &&
            std::filesystem::exists(path) &&
            LoadLinearTextureFile(path, source)) {
            loadedFromFile = true;
        } else {
            source = CreateSolidColorTextureSized(
                targetSize,
                targetSize,
                fallbackColor);
        }

        const DirectX::Image* baseImage = source.GetImage(0, 0, 0);
        if (baseImage == nullptr || baseImage->pixels == nullptr) {
            return false;
        }

        DirectX::ScratchImage converted;
        const DirectX::Image* rgbaImage = baseImage;
        if (baseImage->format != DXGI_FORMAT_R8G8B8A8_UNORM) {
            const HRESULT convertHr = DirectX::Convert(
                *baseImage,
                DXGI_FORMAT_R8G8B8A8_UNORM,
                DirectX::TEX_FILTER_DEFAULT,
                DirectX::TEX_THRESHOLD_DEFAULT,
                converted);
            if (FAILED(convertHr)) {
                return false;
            }
            rgbaImage = converted.GetImage(0, 0, 0);
        }

        if (rgbaImage == nullptr) {
            return false;
        }
        const HRESULT resizeHr = DirectX::Resize(
            *rgbaImage,
            targetSize,
            targetSize,
            DirectX::TEX_FILTER_DEFAULT,
            output);
        if (FAILED(resizeHr)) {
            return false;
        }
        return output.GetImage(0, 0, 0) != nullptr;
    }

    bool NormalizeTerrainPbrLayer(
        const TerrainPbrMaterialDefinition& material,
        size_t layerIndex,
        TerrainPbrTextureKind kind,
        uint32_t targetSize,
        DirectX::ScratchImage& output,
        bool& loadedFromFile) {
        if (kind == TerrainPbrTextureKind::kOrm &&
            material.ormInputMode == TerrainPbrOrmInputMode::kSeparate) {
            DirectX::ScratchImage ambientOcclusion;
            DirectX::ScratchImage roughness;
            DirectX::ScratchImage metallic;
            bool loadedAmbientOcclusion = false;
            bool loadedRoughness = false;
            bool loadedMetallic = false;
            if (!LoadNormalizedTerrainPbrSource(
                    material.ambientOcclusionPath,
                    targetSize, {{255, 255, 255, 255}},
                    ambientOcclusion,
                    loadedAmbientOcclusion) ||
                !LoadNormalizedTerrainPbrSource(
                    material.roughnessPath,
                    targetSize, {{255, 255, 255, 255}},
                    roughness,
                    loadedRoughness) ||
                !LoadNormalizedTerrainPbrSource(
                    material.metallicPath,
                    targetSize, {{0, 0, 0, 255}},
                    metallic,
                    loadedMetallic)) {
                return false;
            }

            DirectX::ScratchImage packed;
            if (FAILED(packed.Initialize2D(
                    DXGI_FORMAT_R8G8B8A8_UNORM,
                    targetSize,
                    targetSize,
                    1,
                    1))) {
                return false;
            }
            const DirectX::Image* aoImage =
                ambientOcclusion.GetImage(0, 0, 0);
            const DirectX::Image* roughnessImage =
                roughness.GetImage(0, 0, 0);
            const DirectX::Image* metallicImage =
                metallic.GetImage(0, 0, 0);
            const DirectX::Image* packedImage =
                packed.GetImage(0, 0, 0);
            if (aoImage == nullptr || roughnessImage == nullptr ||
                metallicImage == nullptr || packedImage == nullptr) {
                return false;
            }
            for (uint32_t y = 0; y < targetSize; ++y) {
                const uint8_t* aoRow =
                    aoImage->pixels + static_cast<size_t>(y) * aoImage->rowPitch;
                const uint8_t* roughnessRow =
                    roughnessImage->pixels +
                    static_cast<size_t>(y) * roughnessImage->rowPitch;
                const uint8_t* metallicRow =
                    metallicImage->pixels +
                    static_cast<size_t>(y) * metallicImage->rowPitch;
                uint8_t* packedRow =
                    packedImage->pixels +
                    static_cast<size_t>(y) * packedImage->rowPitch;
                for (uint32_t x = 0; x < targetSize; ++x) {
                    const size_t offset = static_cast<size_t>(x) * 4u;
                    packedRow[offset + 0u] = aoRow[offset];
                    packedRow[offset + 1u] = roughnessRow[offset];
                    packedRow[offset + 2u] = metallicRow[offset];
                    packedRow[offset + 3u] = 255;
                }
            }
            const HRESULT mipHr = DirectX::GenerateMipMaps(
                *packedImage,
                DirectX::TEX_FILTER_DEFAULT,
                0,
                output);
            loadedFromFile =
                loadedAmbientOcclusion ||
                loadedRoughness ||
                loadedMetallic;
            return SUCCEEDED(mipHr);
        }

        DirectX::ScratchImage normalized;
        if (!LoadNormalizedTerrainPbrSource(
                TerrainPbrTexturePath(material, kind),
                targetSize,
                TerrainPbrFallbackColor(material, layerIndex, kind),
                normalized,
                loadedFromFile)) {
            return false;
        }
        const DirectX::Image* sizedImage =
            normalized.GetImage(0, 0, 0);
        if (sizedImage == nullptr) {
            return false;
        }
        const HRESULT mipHr = DirectX::GenerateMipMaps(
            *sizedImage,
            DirectX::TEX_FILTER_DEFAULT,
            0,
            output);
        if (FAILED(mipHr)) {
            return false;
        }
        return true;
    }

    using TerrainPbrTextureLayers = std::array<TerrainPbrMaterialDefinition,
        TerrainPbrLibraryGpuConstants::kGpuLayerCount>;

    TerrainPbrTextureLayers BuildTerrainPbrTextureLayers(
        const std::array<TerrainPbrMaterialDefinition, TerrainMaterialLibrary::kLayerCount>& gameplay,
        const TerrainPbrMaterialDefinition& titleGround) {
        TerrainPbrTextureLayers layers{};
        std::copy(gameplay.begin(), gameplay.end(), layers.begin());
        layers.back() = titleGround;
        return layers;
    }

    bool BuildTerrainPbrTextureArray(
        const TerrainPbrTextureLayers& materials,
        TerrainPbrTextureKind kind,
        DirectX::ScratchImage& output,
        std::string& diagnostics) {
        constexpr uint32_t kTextureSize = 512;
        std::array<DirectX::ScratchImage, TerrainPbrLibraryGpuConstants::kGpuLayerCount> layers;
        std::array<bool, TerrainPbrLibraryGpuConstants::kGpuLayerCount> loadedFromFile{};
        for (size_t index = 0; index < layers.size(); ++index) {
            if (!NormalizeTerrainPbrLayer(
                    materials[index],
                    index,
                    kind,
                    kTextureSize,
                    layers[index],
                    loadedFromFile[index])) {
                return false;
            }
        }

        const DirectX::TexMetadata& metadata = layers.front().GetMetadata();
        const HRESULT initializeHr = output.Initialize2D(
            DXGI_FORMAT_R8G8B8A8_UNORM,
            metadata.width,
            metadata.height,
            layers.size(),
            metadata.mipLevels);
        if (FAILED(initializeHr)) {
            return false;
        }

        for (size_t layerIndex = 0; layerIndex < layers.size(); ++layerIndex) {
            const DirectX::TexMetadata& layerMetadata = layers[layerIndex].GetMetadata();
            if (layerMetadata.width != metadata.width ||
                layerMetadata.height != metadata.height ||
                layerMetadata.mipLevels != metadata.mipLevels ||
                layerMetadata.format != metadata.format) {
                return false;
            }
            for (size_t mipLevel = 0; mipLevel < metadata.mipLevels; ++mipLevel) {
                const DirectX::Image* source =
                    layers[layerIndex].GetImage(mipLevel, 0, 0);
                const DirectX::Image* destination =
                    output.GetImage(mipLevel, layerIndex, 0);
                if (source == nullptr || destination == nullptr ||
                    source->pixels == nullptr || destination->pixels == nullptr) {
                    return false;
                }
                std::memcpy(
                    destination->pixels,
                    source->pixels,
                    (std::min)(destination->slicePitch, source->slicePitch));
            }
            if (!diagnostics.empty()) {
                diagnostics += ", ";
            }
            diagnostics += materials[layerIndex].id;
            if (kind == TerrainPbrTextureKind::kOrm &&
                materials[layerIndex].ormInputMode ==
                    TerrainPbrOrmInputMode::kSeparate) {
                diagnostics += loadedFromFile[layerIndex]
                    ? "=separate"
                    : "=separate-defaults";
            } else {
                diagnostics +=
                    loadedFromFile[layerIndex] ? "=file" : "=fallback";
            }
        }
        return true;
    }

    TerrainPbrLibraryGpuConstants BuildTerrainPbrGpuConstants(
        const std::array<TerrainPbrMaterialDefinition, TerrainMaterialLibrary::kLayerCount>& layers,
        const TerrainPbrMaterialDefinition& titleGround) {
        TerrainPbrLibraryGpuConstants constants{};
        float heightBlendSharpness = 0.0f;
        for (size_t layerIndex = 0; layerIndex < constants.layers.size(); ++layerIndex) {
            const TerrainPbrMaterialDefinition& source = layerIndex < layers.size()
                ? layers[layerIndex] : titleGround;
            TerrainPbrLayerGpuConstants& destination =
                constants.layers[layerIndex];
            destination.baseColorTintAndNormalStrength = {
                source.baseColorTint.x,
                source.baseColorTint.y,
                source.baseColorTint.z,
                source.normalStrength,
            };
            destination.surfaceParameters = {
                source.roughnessScale,
                source.roughnessBias,
                source.aoStrength,
                source.heightScale,
            };
            destination.scaleParameters = {
                source.worldTileSize,
                source.detailNormalStrength,
                source.macroVariationStrength,
                source.wetnessResponse,
            };
            if (layerIndex < layers.size()) heightBlendSharpness += source.heightBlendSharpness;
        }
        heightBlendSharpness /= static_cast<float>(layers.size());
        constants.blendParameters = {
            0.38f,
            0.82f,
            heightBlendSharpness,
            static_cast<float>(constants.layers.size()),
        };
        return constants;
    }

    void HashTerrainWatchBytes(uint64_t& hash, const void* data, size_t size) {
        constexpr uint64_t kFnvPrime = 1099511628211ull;
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        for (size_t index = 0; index < size; ++index) {
            hash ^= bytes[index];
            hash *= kFnvPrime;
        }
    }

    void HashTerrainWatchPath(
        uint64_t& hash,
        const std::filesystem::path& path) {
        const std::string normalized = path.lexically_normal().generic_string();
        HashTerrainWatchBytes(hash, normalized.data(), normalized.size());

        std::error_code error;
        const bool exists = !path.empty() && std::filesystem::exists(path, error);
        HashTerrainWatchBytes(hash, &exists, sizeof(exists));
        if (!exists || error) {
            return;
        }

        const uintmax_t size = std::filesystem::is_regular_file(path, error)
            ? std::filesystem::file_size(path, error)
            : 0;
        if (!error) {
            HashTerrainWatchBytes(hash, &size, sizeof(size));
        }
        error.clear();
        const auto writeTime = std::filesystem::last_write_time(path, error);
        if (!error) {
            const auto ticks = writeTime.time_since_epoch().count();
            HashTerrainWatchBytes(hash, &ticks, sizeof(ticks));
        }
    }

    uint64_t ComputeTerrainMaterialWatchSignature(
        const std::filesystem::path& setPath,
        const TerrainMaterialLibrary& library) {
        uint64_t hash = 1469598103934665603ull;
        HashTerrainWatchPath(hash, setPath);
        const auto hashDefinition = [&](const TerrainPbrMaterialDefinition& layer) {
            HashTerrainWatchPath(hash, layer.sourcePath);
            HashTerrainWatchPath(hash, layer.baseColorPath);
            HashTerrainWatchPath(hash, layer.normalPath);
            HashTerrainWatchPath(hash, layer.ormPath);
            HashTerrainWatchPath(hash, layer.ambientOcclusionPath);
            HashTerrainWatchPath(hash, layer.roughnessPath);
            HashTerrainWatchPath(hash, layer.metallicPath);
            HashTerrainWatchPath(hash, layer.heightPath);
        };
        for (const auto& layer : library.Layers()) hashDefinition(layer);
        HashTerrainWatchPath(hash, DefaultTitleGroundMaterialPath());
        TerrainPbrMaterialDefinition titleGround;
        if (LoadTerrainMaterialDefinition(DefaultTitleGroundMaterialPath(), titleGround)) hashDefinition(titleGround);
        return hash;
    }

    bool TryLoadTerrainDetailNormalMapAsset(DirectX::ScratchImage& output, std::string& sourcePath) {
        static constexpr uint32_t kLayerCount = 4;
        const std::filesystem::path candidates[] = {
            "Resources/terrain/terrain_detail_normal.dds",
            "Resources/terrain/terrain_detail_normal.png",
            "Resources/terrain/terrain_detail_normal.jpg",
            "Resources/terrain/terrain_detail_normal.jpeg",
        };

        for (const std::filesystem::path& candidate : candidates) {
            if (!std::filesystem::exists(candidate)) {
                continue;
            }

            DirectX::ScratchImage loaded;
            if (!LoadLinearTextureFile(candidate, loaded)) {
                continue;
            }

            DirectX::ScratchImage asArray;
            if (!CopyScratchImageToArray(loaded, kLayerCount, asArray)) {
                continue;
            }

            output = std::move(asArray);
            sourcePath = candidate.string();
            return true;
        }

        return false;
    }

    struct TerrainDetailPattern {
        float grain = 0.0f;
        float verticalCrack = 0.0f;
        float chipped = 0.0f;
        float cavity = 0.0f;
    };

    TerrainDetailPattern EvaluateTerrainDetailPattern(float u, float v, uint32_t layerIndex) {
        const float layerOffset = static_cast<float>(layerIndex) * 19.37f;
        const float grainScale = 1.0f + static_cast<float>(layerIndex) * 0.17f;
        const float strataScale = 1.0f + static_cast<float>((layerIndex + 1u) % 3u) * 0.12f;
        const float crackBias = 0.68f + static_cast<float>(layerIndex) * 0.025f;
        const uint32_t seedOffset = layerIndex * 8191u;

        TerrainDetailPattern pattern{};
        pattern.grain =
            SmoothNoise2D(u * 38.0f * grainScale + layerOffset, v * 38.0f, 1337u + seedOffset) * 0.40f +
            SmoothNoise2D(u * 91.0f + 17.0f, v * 91.0f * grainScale + layerOffset, 1447u + seedOffset) * 0.37f +
            SmoothNoise2D(u * 177.0f * grainScale, v * 177.0f + 31.0f, 1559u + seedOffset) * 0.23f;
        const float column =
            SmoothNoise2D(u * 18.0f + layerOffset, v * 2.4f, 2311u + seedOffset) * 0.72f +
            SmoothNoise2D(u * 54.0f + 8.0f, v * 4.8f + layerOffset, 2333u + seedOffset) * 0.28f;
        const float fineSplit =
            SmoothNoise2D(u * 112.0f, v * 12.0f + 23.0f + layerOffset, 2473u + seedOffset);
        pattern.verticalCrack =
            (std::clamp)((column - crackBias) / 0.25f, 0.0f, 1.0f) *
            (std::clamp)((fineSplit - 0.32f) / 0.54f, 0.0f, 1.0f);
        const float layerLine = std::abs(std::fmod(
            v * 21.0f * strataScale + SmoothNoise2D(u * 9.0f + layerOffset, v * 9.0f, 3011u + seedOffset) * 0.56f,
            1.0f) - 0.5f);
        pattern.chipped =
            (std::clamp)((0.085f - layerLine) / 0.085f, 0.0f, 1.0f) *
            (std::clamp)((SmoothNoise2D(u * 63.0f, v * 16.0f + 11.0f + layerOffset, 3251u + seedOffset) - 0.36f) / 0.52f, 0.0f, 1.0f);
        pattern.cavity =
            SmoothNoise2D(u * 24.0f + 5.0f + layerOffset, v * 31.0f, 4001u + seedOffset) * 0.32f +
            pattern.verticalCrack * 0.40f +
            pattern.chipped * 0.28f;
        return pattern;
    }

    float TerrainDetailHeightFromPattern(const TerrainDetailPattern& pattern) {
        return
            (pattern.grain - 0.5f) * 0.52f +
            pattern.verticalCrack * 0.36f +
            pattern.chipped * 0.24f +
            pattern.cavity * 0.28f;
    }

    DirectX::ScratchImage CreateTerrainDetailCacheTexture() {
        constexpr uint32_t kSize = 512;
        constexpr uint32_t kLayerCount = 4;
        DirectX::ScratchImage image;
        const HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, kSize, kSize, kLayerCount, 1);
        assert(SUCCEEDED(hr));

        for (uint32_t layerIndex = 0; layerIndex < kLayerCount; ++layerIndex) {
            const DirectX::Image* img = image.GetImage(0, layerIndex, 0);
            assert(img != nullptr);
            uint8_t* pixels = img->pixels;
            assert(pixels != nullptr);

            for (uint32_t y = 0; y < kSize; ++y) {
                for (uint32_t x = 0; x < kSize; ++x) {
                    const float u = static_cast<float>(x) / static_cast<float>(kSize);
                    const float v = static_cast<float>(y) / static_cast<float>(kSize);
                    const TerrainDetailPattern pattern = EvaluateTerrainDetailPattern(u, v, layerIndex);

                    uint8_t* dst = pixels + y * img->rowPitch + x * 4u;
                    dst[0] = ToByte(pattern.grain);
                    dst[1] = ToByte(pattern.verticalCrack);
                    dst[2] = ToByte(pattern.chipped);
                    dst[3] = ToByte(pattern.cavity);
                }
            }
        }

        return image;
    }

    DirectX::ScratchImage CreateTerrainDetailNormalMapTexture() {
        constexpr uint32_t kSize = 512;
        constexpr uint32_t kLayerCount = 4;
        DirectX::ScratchImage image;
        const HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, kSize, kSize, kLayerCount, 1);
        assert(SUCCEEDED(hr));

        const float invSize = 1.0f / static_cast<float>(kSize);
        for (uint32_t layerIndex = 0; layerIndex < kLayerCount; ++layerIndex) {
            const DirectX::Image* img = image.GetImage(0, layerIndex, 0);
            assert(img != nullptr);
            uint8_t* pixels = img->pixels;
            assert(pixels != nullptr);

            for (uint32_t y = 0; y < kSize; ++y) {
                for (uint32_t x = 0; x < kSize; ++x) {
                    const float u = static_cast<float>(x) * invSize;
                    const float v = static_cast<float>(y) * invSize;
                    const float hL = TerrainDetailHeightFromPattern(EvaluateTerrainDetailPattern(u - invSize, v, layerIndex));
                    const float hR = TerrainDetailHeightFromPattern(EvaluateTerrainDetailPattern(u + invSize, v, layerIndex));
                    const float hD = TerrainDetailHeightFromPattern(EvaluateTerrainDetailPattern(u, v - invSize, layerIndex));
                    const float hU = TerrainDetailHeightFromPattern(EvaluateTerrainDetailPattern(u, v + invSize, layerIndex));
                    const float dx = (hR - hL) * 2.65f;
                    const float dy = (hU - hD) * 2.65f;
                    const float invLen = 1.0f / std::sqrt(dx * dx + dy * dy + 1.0f);

                    uint8_t* dst = pixels + y * img->rowPitch + x * 4u;
                    dst[0] = ToByte(-dx * invLen * 0.5f + 0.5f);
                    dst[1] = ToByte(-dy * invLen * 0.5f + 0.5f);
                    dst[2] = ToByte(invLen * 0.5f + 0.5f);
                    dst[3] = 255;
                }
            }
        }

        return image;
    }

    std::vector<SphereVertex> BuildSphereVertices(uint32_t stackCount, uint32_t sliceCount) {
        std::vector<SphereVertex> v;
        v.reserve(stackCount * sliceCount * 6);

        for (uint32_t y = 0; y < stackCount; ++y) {
            float v0 = (float)y / (float)stackCount;
            float v1 = (float)(y + 1) / (float)stackCount;
            float phi0 = v0 * std::numbers::pi_v<float>;
            float phi1 = v1 * std::numbers::pi_v<float>;

            for (uint32_t x = 0; x < sliceCount; ++x) {
                float u0 = (float)x / (float)sliceCount;
                float u1 = (float)(x + 1) / (float)sliceCount;
                float theta0 = u0 * (std::numbers::pi_v<float> *2.0f);
                float theta1 = u1 * (std::numbers::pi_v<float> *2.0f);

                auto MakeV = [](float phi, float theta, float u, float vTex) {
                    SphereVertex sv{};
                    float sx = std::sin(phi) * std::cos(theta);
                    float sy = std::cos(phi);
                    float sz = std::sin(phi) * std::sin(theta);

                    sv.position[0] = sx;
                    sv.position[1] = sy;
                    sv.position[2] = sz;
                    sv.position[3] = 1.0f;

                    sv.texcoord[0] = u;
                    sv.texcoord[1] = vTex;

                    sv.normal[0] = sx;
                    sv.normal[1] = sy;
                    sv.normal[2] = sz;
                    return sv;
                    };

                SphereVertex a = MakeV(phi0, theta0, u0, v0);
                SphereVertex b = MakeV(phi0, theta1, u1, v0);
                SphereVertex c = MakeV(phi1, theta0, u0, v1);
                SphereVertex d = MakeV(phi1, theta1, u1, v1);

                v.push_back(a);
                v.push_back(c);
                v.push_back(b);
                v.push_back(b);
                v.push_back(c);
                v.push_back(d);
            }
        }

        return v;
    }

    std::vector<SkyboxVertex> BuildSkyboxVertices() {
        constexpr float k_ = 1.0f;
        const ge3::Vector4 p000{-k_, -k_, -k_, 1.0f};
        const ge3::Vector4 p001{-k_, -k_,  k_, 1.0f};
        const ge3::Vector4 p010{-k_,  k_, -k_, 1.0f};
        const ge3::Vector4 p011{-k_,  k_,  k_, 1.0f};
        const ge3::Vector4 p100{ k_, -k_, -k_, 1.0f};
        const ge3::Vector4 p101{ k_, -k_,  k_, 1.0f};
        const ge3::Vector4 p110{ k_,  k_, -k_, 1.0f};
        const ge3::Vector4 p111{ k_,  k_,  k_, 1.0f};

        return {
            {p100}, {p110}, {p111}, {p100}, {p111}, {p101}, {p000}, {p001}, {p011}, {p000}, {p011}, {p010}, {p010}, {p011}, {p111}, {p010}, {p111}, {p110}, {p000}, {p100}, {p101}, {p000}, {p101}, {p001}, {p001}, {p101}, {p111}, {p001}, {p111}, {p011}, {p000}, {p010}, {p110}, {p000}, {p110}, {p100},
        };
    }

    std::vector<RingVertex> BuildRingVertices(uint32_t divide) {
        std::vector<RingVertex> vertices;
        divide = (std::max)(uint32_t{3}, divide);
        vertices.reserve(static_cast<size_t>(divide) * 6);
        const float radianPerDivide = 2.0f * std::numbers::pi_v<float> / static_cast<float>(divide);

        auto makeVertex = [](float sinValue, float cosValue, float v, float u) {
            RingVertex vertex{};
            vertex.position = {sinValue, cosValue, 0.0f, 1.0f};
            vertex.texcoord = {u, v};
            vertex.normal = {0.0f, 0.0f, -1.0f};
            return vertex;
        };

        for (uint32_t index = 0; index < divide; ++index) {
            const float angle = static_cast<float>(index) * radianPerDivide;
            const float nextAngle = static_cast<float>(index + 1) * radianPerDivide;
            const float sin0 = std::sin(angle);
            const float cos0 = std::cos(angle);
            const float sin1 = std::sin(nextAngle);
            const float cos1 = std::cos(nextAngle);
            const float u0 = static_cast<float>(index) / static_cast<float>(divide);
            const float u1 = static_cast<float>(index + 1) / static_cast<float>(divide);

            const RingVertex outer0 = makeVertex(sin0, cos0, 0.0f, u0);
            const RingVertex outer1 = makeVertex(sin1, cos1, 0.0f, u1);
            const RingVertex inner0 = makeVertex(sin0, cos0, 1.0f, u0);
            const RingVertex inner1 = makeVertex(sin1, cos1, 1.0f, u1);

            vertices.push_back(outer0);
            vertices.push_back(outer1);
            vertices.push_back(inner0);
            vertices.push_back(inner0);
            vertices.push_back(outer1);
            vertices.push_back(inner1);
        }
        return vertices;
    }

    std::vector<CylinderVertex> BuildCylinderVertices(uint32_t divide) {
        std::vector<CylinderVertex> vertices;
        divide = (std::max)(uint32_t{3}, divide);
        vertices.reserve(static_cast<size_t>(divide) * 6);
        const float radianPerDivide = 2.0f * std::numbers::pi_v<float> / static_cast<float>(divide);

        auto makeVertex = [](float sinValue, float cosValue, float y, float u, float v) {
            CylinderVertex vertex{};
            vertex.position = {-sinValue, y, cosValue, 1.0f};
            vertex.texcoord = {u, v};
            vertex.normal = {-sinValue, 0.0f, cosValue};
            return vertex;
        };

        for (uint32_t index = 0; index < divide; ++index) {
            const float angle = static_cast<float>(index) * radianPerDivide;
            const float nextAngle = static_cast<float>(index + 1) * radianPerDivide;
            const float sin0 = std::sin(angle);
            const float cos0 = std::cos(angle);
            const float sin1 = std::sin(nextAngle);
            const float cos1 = std::cos(nextAngle);
            const float u0 = static_cast<float>(index) / static_cast<float>(divide);
            const float u1 = static_cast<float>(index + 1) / static_cast<float>(divide);

            const CylinderVertex top0 = makeVertex(sin0, cos0, 1.0f, u0, 0.0f);
            const CylinderVertex top1 = makeVertex(sin1, cos1, 1.0f, u1, 0.0f);
            const CylinderVertex bottom0 = makeVertex(sin0, cos0, 0.0f, u0, 1.0f);
            const CylinderVertex bottom1 = makeVertex(sin1, cos1, 0.0f, u1, 1.0f);

            vertices.push_back(top0);
            vertices.push_back(top1);
            vertices.push_back(bottom0);
            vertices.push_back(bottom0);
            vertices.push_back(top1);
            vertices.push_back(bottom1);
        }
        return vertices;
    }

    std::vector<SpearVertex> BuildSpearVertices() {
        auto makeVertex = [](float x, float y, float u, float edge) {
            SpearVertex vertex{};
            vertex.position = {x, y, 0.0f, 1.0f};
            vertex.texcoord = {u, edge};
            vertex.normal = {0.0f, 0.0f, -1.0f};
            return vertex;
        };

        auto smoothStep = [](float edge0, float edge1, float x) {
            const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        };

        auto radiusAt = [smoothStep](float t) {
            constexpr float kMaxRadius = 0.56f;
            constexpr float kBulbCenter = 0.72f;
            if (t <= kBulbCenter) {
                const float tailGrow = smoothStep(0.0f, 0.28f, t);
                const float shoulder = 0.72f + 0.28f * smoothStep(0.24f, kBulbCenter, t);
                return kMaxRadius * tailGrow * shoulder;
            }

            const float capT = (t - kBulbCenter) / (1.0f - kBulbCenter);
            return kMaxRadius * std::sqrt((std::max)(0.0f, 1.0f - capT * capT));
        };

        constexpr std::int32_t kLengthSegments = 32;
        constexpr std::int32_t kWidthSegments = 10;
        constexpr float kMinX = -0.96f;
        constexpr float kMaxX = 0.62f;

        std::vector<SpearVertex> vertices;
        vertices.reserve(static_cast<size_t>(kLengthSegments) * kWidthSegments * 6);

        auto makeGridVertex = [&](std::int32_t xIndex, std::int32_t yIndex) {
            const float u = static_cast<float>(xIndex) / static_cast<float>(kLengthSegments);
            const float v = -1.0f + 2.0f * static_cast<float>(yIndex) / static_cast<float>(kWidthSegments);
            const float radius = radiusAt(u);
            const float x = kMinX + (kMaxX - kMinX) * u;
            const float y = radius * v;
            return makeVertex(x, y, u, std::abs(v));
        };

        for (std::int32_t x = 0; x < kLengthSegments; ++x) {
            for (std::int32_t y = 0; y < kWidthSegments; ++y) {
                const SpearVertex a = makeGridVertex(x, y);
                const SpearVertex b = makeGridVertex(x + 1, y);
                const SpearVertex c = makeGridVertex(x, y + 1);
                const SpearVertex d = makeGridVertex(x + 1, y + 1);

                vertices.push_back(a);
                vertices.push_back(c);
                vertices.push_back(b);
                vertices.push_back(b);
                vertices.push_back(c);
                vertices.push_back(d);
            }
        }

        return vertices;
    }

    void AppendBox(
        ge3::ModelData& model,
        const ge3::Vector3& minimum,
        const ge3::Vector3& maximum) {
        const ge3::Vector3 corners[8] = {
            {minimum.x, minimum.y, minimum.z}, {minimum.x, maximum.y, minimum.z}, {maximum.x, maximum.y, minimum.z}, {maximum.x, minimum.y, minimum.z}, {minimum.x, minimum.y, maximum.z}, {minimum.x, maximum.y, maximum.z}, {maximum.x, maximum.y, maximum.z}, {maximum.x, minimum.y, maximum.z},
        };
        struct Face {
            uint32_t corners[4];
            ge3::Vector3 normal;
        };
        const Face faces[6] = {
            {{4, 5, 6, 7}, {0.0f, 0.0f, 1.0f}}, {{3, 2, 1, 0}, {0.0f, 0.0f, -1.0f}}, {{7, 6, 2, 3}, {1.0f, 0.0f, 0.0f}}, {{0, 1, 5, 4}, {-1.0f, 0.0f, 0.0f}}, {{5, 1, 2, 6}, {0.0f, 1.0f, 0.0f}}, {{0, 4, 7, 3}, {0.0f, -1.0f, 0.0f}},
        };
        const ge3::Vector2 uvs[4] = {
            {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
        };

        for (const Face& face : faces) {
            const uint32_t base = static_cast<uint32_t>(model.vertices.size());
            for (uint32_t corner = 0; corner < 4; ++corner) {
                const ge3::Vector3& position = corners[face.corners[corner]];
                model.vertices.push_back({
                    {position.x, position.y, position.z, 1.0f},
                    uvs[corner],
                    face.normal,
                });
            }
            model.indices.insert(model.indices.end(), {
                base + 0, base + 1, base + 2,
                base + 0, base + 2, base + 3,
            });
        }
    }

    ge3::ModelData BuildTrainingSwordModelData() {
        ge3::ModelData model;
        // The socket origin sits inside the grip and the blade extends along
        // local +Y. A white albedo preserves the authored material colours;
        // using the dark VFX gradation texture made the weapon effectively
        // disappear under the fixed submission lighting.
        constexpr const char* kWhiteAlbedo = "Resources/human/white.png";
        model.materials = {
            {"blade", kWhiteAlbedo, {}, {0.55f, 0.78f, 1.00f, 1.0f}}, {"guard", kWhiteAlbedo, {}, {1.00f, 0.58f, 0.10f, 1.0f}}, {"grip", kWhiteAlbedo, {}, {0.16f, 0.045f, 0.025f, 1.0f}},
        };
        model.material = model.materials.front();

        auto appendPart = [&](const char* name, uint32_t materialIndex, auto appendGeometry) {
            const uint32_t indexStart = static_cast<uint32_t>(model.indices.size());
            appendGeometry();
            model.subMeshes.push_back({
                name,
                indexStart,
                static_cast<uint32_t>(model.indices.size()) - indexStart,
                materialIndex,
            });
        };
        appendPart("grip_and_pommel", 2, [&]() {
            AppendBox(model, {-0.045f, -0.22f, -0.045f}, {0.045f, 0.08f, 0.045f});
            AppendBox(model, {-0.085f, -0.29f, -0.065f}, {0.085f, -0.22f, 0.065f});
        });
        appendPart("guard", 1, [&]() {
            AppendBox(model, {-0.30f, 0.08f, -0.06f}, {0.30f, 0.14f, 0.06f});
        });
        appendPart("blade_and_tip", 0, [&]() {
            AppendBox(model, {-0.065f, 0.14f, -0.025f}, {0.065f, 1.02f, 0.025f});
            AppendBox(model, {-0.045f, 1.02f, -0.018f}, {0.045f, 1.14f, 0.018f});
        });
        model.rootNode.name = "training_sword_root";
        model.rootNode.transform = {
            {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
        };
        model.rootNode.localMatrix = ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        const ModelGeometryOrientationStats orientation =
            RepairModelGeometryOrientation(model);
        if (!ge3::ValidateModelDataMaterialLayout(model) ||
            !ValidateModelGeometryOrientation(model) ||
            orientation.degenerateTriangleCount != 0) {
            OutputDebugStringA(
                "[AppSceneResources] Training sword CPU geometry validation failed.\n");
        }
        return model;
    }

    // Closed chamfered solid: six inset faces, twelve edge strips and eight
    // corner triangles. Face normals keep the narrow bevel highlight crisp.
    void AppendCartBeveledBox(ge3::ModelData& model, ge3::Vector3 minimum, ge3::Vector3 maximum, float bevel) {
        const float lo[3]={minimum.x,minimum.y,minimum.z};
        const float hi[3]={maximum.x,maximum.y,maximum.z};
        bevel=(std::min)(bevel,(std::min)({hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2]})*0.24f);
        auto point=[&](const std::int32_t signs[3], std::int32_t outerAxis) {
            float p[3];
            for(std::int32_t i=0;i<3;++i) p[i]=signs[i]>0 ? hi[i]-(i==outerAxis?0.0f:bevel)
                : lo[i]+(i==outerAxis?0.0f:bevel);
            return ge3::Vector3{p[0],p[1],p[2]};
        };
        auto face=[&](std::vector<ge3::Vector3> points, ge3::Vector3 normal, bool edge) {
            const ge3::Vector3 a={points[1].x-points[0].x,points[1].y-points[0].y,points[1].z-points[0].z};
            const ge3::Vector3 b={points[2].x-points[0].x,points[2].y-points[0].y,points[2].z-points[0].z};
            const ge3::Vector3 cross={a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
            if(cross.x*normal.x+cross.y*normal.y+cross.z*normal.z<0.0f)
                std::reverse(points.begin(),points.end());
            const uint32_t base=static_cast<uint32_t>(model.vertices.size());
            const ge3::Vector2 uv[4]={{0,1},{0,0},{1,0},{1,1}};
            for(size_t i=0;i<points.size();++i) {
                const auto& p=points[i];
                // U+2 marks chamfers for title edge wear; the shared white
                // fallback albedo keeps ordinary gameplay materials intact.
                model.vertices.push_back({{p.x,p.y,p.z,1},{uv[i].x+(edge?2.0f:0.0f),uv[i].y},normal});
            }
            for(uint32_t i=1;i+1<points.size();++i)
                model.indices.insert(model.indices.end(),{base,base+i,base+i+1});
        };
        for(std::int32_t axis=0;axis<3;++axis) for(std::int32_t sign : {-1,1}) {
            const std::int32_t b=(axis+1)%3,c=(axis+2)%3;
            std::vector<ge3::Vector3> points;
            for(const auto& pair : {std::pair{-1,-1},std::pair{-1,1},std::pair{1,1},std::pair{1,-1}}) {
                std::int32_t signs[3]; signs[axis]=sign; signs[b]=pair.first; signs[c]=pair.second;
                points.push_back(point(signs,axis));
            }
            float n[3]={}; n[axis]=static_cast<float>(sign);
            face(points,{n[0],n[1],n[2]},false);
        }
        for(std::int32_t a=0;a<3;++a) for(std::int32_t b=a+1;b<3;++b) for(std::int32_t sa : {-1,1}) for(std::int32_t sb : {-1,1}) {
            const std::int32_t c=3-a-b;
            std::int32_t signs[3]; signs[a]=sa;signs[b]=sb;signs[c]=-1;
            std::vector<ge3::Vector3> points={point(signs,a),point(signs,b)};
            signs[c]=1; points.push_back(point(signs,b));points.push_back(point(signs,a));
            float n[3]={};n[a]=static_cast<float>(sa);n[b]=static_cast<float>(sb);
            face(points,ge3::Normalize(ge3::Vector3{n[0],n[1],n[2]}),true);
        }
        for(std::int32_t x : {-1,1}) for(std::int32_t y : {-1,1}) for(std::int32_t z : {-1,1}) {
            const std::int32_t signs[3]={x,y,z};
            face({point(signs,0),point(signs,1),point(signs,2)},
                ge3::Normalize(ge3::Vector3{static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)}),true);
        }
    }

    enum class CartFracturePart {
        kRearFloor, kFrontFloor, kRightWall, kRearWall, kFrontWall, kRearAxle, kFrontAxle, kLeftDrive, kRightDrive,
    };

    ge3::ModelData BuildRailVehicleModelData(bool damaged = false, bool panelOnly = false,
        std::optional<CartFracturePart> fracturePart = std::nullopt) {
        ge3::ModelData model;
        constexpr const char* kWhiteAlbedo = "Resources/human/white.png";
        model.materials = {
            {"painted_body", kWhiteAlbedo, {}, {0.075f, 0.30f, 0.35f, 1.0f}}, {"iron_running_gear", kWhiteAlbedo, {}, {0.055f, 0.065f, 0.075f, 1.0f}}, {"safety_trim", kWhiteAlbedo, {}, {0.95f, 0.48f, 0.08f, 1.0f}},
        };
        model.material = model.materials.front();

        const auto includes = [&](CartFracturePart part) {
            return !panelOnly && (!fracturePart || *fracturePart == part);
        };
        const bool includesLeftPanel = !fracturePart && (!damaged || panelOnly);
        auto appendPart = [&](const char* name, uint32_t materialIndex, auto appendGeometry) {
            const uint32_t indexStart = static_cast<uint32_t>(model.indices.size());
            appendGeometry();
            const auto indexCount = static_cast<uint32_t>(model.indices.size()) - indexStart;
            if (indexCount > 0) model.subMeshes.push_back({name, indexStart, indexCount, materialIndex});
        };
        appendPart("cart_body", 0, [&]() {
            if (!panelOnly && !fracturePart) {
                AppendCartBeveledBox(model, {-2.15f, -0.30f, -3.15f}, {2.15f, 0.38f, 3.15f}, 0.045f);
            } else if (fracturePart == CartFracturePart::kRearFloor) {
                AppendCartBeveledBox(model, {-2.15f, -0.30f, -3.15f}, {2.15f, 0.38f, 0}, 0.045f);
            } else if (fracturePart == CartFracturePart::kFrontFloor) {
                AppendCartBeveledBox(model, {-2.15f, -0.30f, 0}, {2.15f, 0.38f, 3.15f}, 0.045f);
            }
            if (includesLeftPanel)
                AppendCartBeveledBox(model, RailVehicleBreakaway::kPanelMinimum, RailVehicleBreakaway::kPanelMaximum, 0.05f);
            if (includes(CartFracturePart::kRightWall))
                AppendCartBeveledBox(model, {1.78f, 0.38f, -3.20f}, {2.25f, 1.82f, 3.20f}, 0.095f);
            for (float side : {-1.0f, 1.0f}) {
                if (!includes(side < 0.0f ? CartFracturePart::kRearWall : CartFracturePart::kFrontWall)) continue;
                const float z = side * 2.975f;
                AppendCartBeveledBox(model, {-1.78f, .38f, z - .225f}, {1.78f, 1.25f, z + .225f}, .085f);
                const float face = side * 3.215f;
                for (float x : {-1.30f, 1.30f})
                    AppendBox(model, {x - .13f, .36f, face - .10f}, {x + .13f, 1.23f, face + .10f});
            }
        });
        if (!panelOnly) appendPart("running_gear", 1, [&]() {
            // Wheel meshes have their own rail-contact transforms.
            if (includes(CartFracturePart::kRearAxle))
                AppendCartBeveledBox(model, {-1.45f, -0.68f, -3.48f}, {1.45f, -0.20f, -3.08f}, 0.035f);
            if (includes(CartFracturePart::kFrontAxle))
                AppendCartBeveledBox(model, {-1.45f, -0.68f, 3.08f}, {1.45f, -0.20f, 3.48f}, 0.035f);
            for (float side : {-1.0f, 1.0f}) {
                const bool wall = includes(side < 0.0f ? CartFracturePart::kRearWall : CartFracturePart::kFrontWall);
                const bool axle = includes(side < 0.0f ? CartFracturePart::kRearAxle : CartFracturePart::kFrontAxle);
                const float z = side * 3.26f;
                if (wall) AppendCartBeveledBox(model, {-1.22f, .48f, z - .08f}, {1.22f, .96f, z + .08f}, .045f);
                for (float x : {-1.48f, 1.48f}) {
                    if (axle) AppendBox(model, {x - .24f, -.46f, z - .23f}, {x + .24f, .18f, z + .23f});
                    if (wall) AppendBox(model, {x - .16f, .94f, z - .12f}, {x + .16f, 1.22f, z + .12f});
                }
                if (wall) for (float x : {-.73f, 0.f, .73f})
                    AppendBox(model, {x - .19f, .53f, z + side * .08f - .03f}, {x + .19f, .88f, z + side * .08f + .03f});
            }
            // Keep the exhaust aperture hollow in both the shell and the fragments.
            for (float side : {-1.0f, 1.0f}) {
                if (!includes(side < 0.0f ? CartFracturePart::kLeftDrive : CartFracturePart::kRightDrive)) continue;
                const auto root = RailBoostExhaust::Root(side);
                const float x = root.x, y = root.y, z = root.z;
                const float sill = side * 2.12f;
                for (float axle : {-1.86f, 1.86f}) {
                    AppendBox(model, {sill - .29f, -.44f, axle - .39f}, {sill + .29f, .33f, axle + .39f});
                    AppendBox(model, {sill - .38f, -.23f, axle - .26f}, {sill + .38f, .11f, axle + .26f});
                }
                AppendCartBeveledBox(model, {x - 0.40f, y - 0.32f, z}, {x + 0.40f, y - 0.20f, z + 1.15f}, 0.025f);
                AppendCartBeveledBox(model, {x - 0.40f, y + 0.20f, z}, {x + 0.40f, y + 0.32f, z + 1.15f}, 0.025f);
                AppendBox(model, {x - 0.40f, y - 0.22f, z + .018f}, {x - 0.28f, y + 0.22f, z + 1.132f});
                AppendBox(model, {x + 0.28f, y - 0.22f, z + .018f}, {x + 0.40f, y + 0.22f, z + 1.132f});
            }
        });
        appendPart("safety_trim", 2, [&]() {
            if (includesLeftPanel)
                AppendCartBeveledBox(model, RailVehicleBreakaway::kTrimMinimum, RailVehicleBreakaway::kTrimMaximum, 0.035f);
            if (includes(CartFracturePart::kRightWall))
                AppendCartBeveledBox(model, {1.72f, 1.55f, -3.26f}, {2.31f, 1.88f, 3.26f}, 0.035f);
            if (includes(CartFracturePart::kRearWall)) {
                AppendCartBeveledBox(model, {-1.72f, 1.18f, -3.26f}, {1.72f, 1.48f, -2.68f}, 0.035f);
                for (float x : {-1.51f, 1.51f})
                    AppendBox(model, {x - .16f, .82f, -3.45f}, {x + .16f, 1.02f, -3.30f});
            }
        });
        model.rootNode.name = "rail_vehicle_mine_cart_root";
        model.rootNode.transform = {
            {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
        };
        model.rootNode.localMatrix = ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        const ModelGeometryOrientationStats orientation =
            RepairModelGeometryOrientation(model);
        if (!ge3::ValidateModelDataMaterialLayout(model) ||
            !ValidateModelGeometryOrientation(model) ||
            orientation.degenerateTriangleCount != 0) {
            OutputDebugStringA(
                "[AppSceneResources] Rail vehicle CPU geometry validation failed.\n");
        }
        return model;
    }

    ge3::ModelData BuildRailVehicleOccupantModelData() {
        ge3::ModelData model;
        constexpr auto kAlbedo="Resources/human/white.png";
        model.materials={
            {"painted_body",kAlbedo,{}, {.20f,.24f,.26f,1}}, {"iron_running_gear",kAlbedo,{}, {.06f,.08f,.09f,1}}, {"safety_trim",kAlbedo,{}, {.84f,.37f,.057f,1}}};
        model.material=model.materials.front();
        const auto add=[&](const char* name,uint32_t material,ge3::Vector3 lo,ge3::Vector3 hi,float bevel) {
            const auto start=static_cast<uint32_t>(model.indices.size());
            AppendCartBeveledBox(model,lo,hi,bevel);
            model.subMeshes.push_back({name,start,static_cast<uint32_t>(model.indices.size())-start,material});
        };
        add("jacket",1,{-.79f,-.88f,-.59f},{.79f,.22f,.54f},.22f);
        add("shoulders",0,{-1.15f,-.24f,-.51f},{1.15f,.25f,.47f},.22f);
        add("collar",1,{-.59f,.18f,-.45f},{.59f,.42f,.48f},.09f);
        add("helmet",0,{-.65f,.35f,-.64f},{.65f,1.24f,.63f},.23f);
        add("visor",1,{-.58f,.62f,.52f},{.58f,.97f,.71f},.085f);
        add("helmet_stripe",2,{-.13f,.78f,-.67f},{.13f,1.11f,-.61f},.012f);
        model.rootNode.name="rail_vehicle_occupant";
        model.rootNode.localMatrix=ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        RepairModelGeometryOrientation(model);
        return model;
    }

    ge3::ModelData BuildCourseRailTrackUnitModelData() {
        ge3::ModelData model;
        constexpr const char* kWhiteAlbedo = "Resources/human/white.png";
        model.materials = {
            {"track_metal", kWhiteAlbedo, {}, {1.0f, 1.0f, 1.0f, 1.0f}},
        };
        model.material = model.materials.front();
        AppendBox(model, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});
        model.subMeshes.push_back({
            "track_unit", 0u, static_cast<uint32_t>(model.indices.size()), 0u});
        model.rootNode.name = "course_rail_track_unit_root";
        model.rootNode.transform = {
            {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
        model.rootNode.localMatrix = ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        RepairModelGeometryOrientation(model);
        return model;
    }

    ge3::ModelData BuildRavineTrackSpanModelData() {
        ge3::ModelData model;
        constexpr const char* kWhite = "Resources/human/white.png";
        model.materials = {
            {"rail", kWhite, {}, {.45f, .51f, .57f, 1.0f}}, {"sleeper", kWhite, {}, {.25f, .19f, .15f, 1.0f}}, {"trestle", kWhite, {}, {.19f, .22f, .25f, 1.0f}},
        };
        model.material = model.materials.front();
        const auto addPart = [&](const char* name, uint32_t material, auto geometry) {
            const auto first = static_cast<uint32_t>(model.indices.size());
            geometry();
            model.subMeshes.push_back({name, first, static_cast<uint32_t>(model.indices.size()) - first, material});
        };
        addPart("running rails", 0, [&] {
            for (float side : {-1.0f, 1.0f}) {
                const float x = side * 1.34f;
                AppendBox(model, {x - .075f, -.14f, -8.55f}, {x + .075f, .07f, 8.55f});
            }
        });
        addPart("sleepers", 1, [&] {
            for (std::int32_t i = -5; i <= 5; ++i) {
                const float z = i * 1.55f;
                AppendBox(model, {-1.88f, -.32f, z - .17f}, {1.88f, -.14f, z + .17f});
            }
        });
        addPart("support frame", 2, [&] {
            for (float side : {-1.0f, 1.0f}) {
                const float x = side * 1.45f;
                AppendBox(model, {x - .17f, -.71f, -8.55f}, {x + .17f, -.32f, 8.55f});
            }
            AppendBox(model, {-1.74f, -.94f, -.29f}, {1.74f, -.58f, .29f});
            AppendBox(model, {-1.27f, -12.0f, -.34f}, {-.94f, -.90f, .34f});
            AppendBox(model, {.94f, -12.0f, -.34f}, {1.27f, -.90f, .34f});
        });
        model.rootNode.name = "crystal_ravine_track_span";
        model.rootNode.localMatrix = ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        RepairModelGeometryOrientation(model);
        return model;
    }

    ge3::ModelData BuildRailStartupRearFloorModelData() {
        ge3::ModelData model=BuildCourseRailTrackUnitModelData();
        model.vertices.clear(); model.indices.clear();
        for(float z=-200.0f;z<40.0f;z+=4.0f) {
            const auto first=model.vertices.size();
            AppendBox(model,{-80,-1,z},{80,0,z+4});
            const float h0=RailStartupRearFloorHeight(z),h1=RailStartupRearFloorHeight(z+4);
            const auto normal=ge3::Normalize(ge3::Vector3{0,1,-(h1-h0)/4.0f});
            for(size_t i=first;i<model.vertices.size();++i) {
                auto& vertex=model.vertices[i];
                vertex.position.y+=vertex.position.z==z?h0:h1;
                if(vertex.normal.y>0.5f) vertex.normal=normal;
                else if(vertex.normal.y<-0.5f) vertex.normal={-normal.x,-normal.y,-normal.z};
            }
        }
        model.subMeshes.front().indexCount=static_cast<uint32_t>(model.indices.size());
        model.rootNode.name="startup_rear_floor_root";
        RepairModelGeometryOrientation(model);
        return model;
    }

    ge3::ModelData BuildCourseRailWheelProxyModelData() {
        ge3::ModelData model;
        constexpr const char* kWhiteAlbedo = "Resources/human/white.png";
        model.materials = {
            {"wheel_iron", kWhiteAlbedo, {}, {1.0f, 1.0f, 1.0f, 1.0f}},
        };
        model.material = model.materials.front();
        constexpr uint32_t kSides = 16;
        constexpr float kPi = 3.14159265358979323846f;
        for (uint32_t side = 0; side < kSides; ++side) {
            const float angle0 = 2.0f*kPi*static_cast<float>(side)/kSides;
            const float angle1 = 2.0f*kPi*static_cast<float>(side+1u)/kSides;
            const float y0 = std::cos(angle0)*0.5f;
            const float z0 = std::sin(angle0)*0.5f;
            const float y1 = std::cos(angle1)*0.5f;
            const float z1 = std::sin(angle1)*0.5f;
            const uint32_t base = static_cast<uint32_t>(model.vertices.size());
            model.vertices.push_back({{-0.5f,y0,z0,1.0f},{0.0f,0.0f},{0.0f,y0*2.0f,z0*2.0f}});
            model.vertices.push_back({{ 0.5f,y0,z0,1.0f},{1.0f,0.0f},{0.0f,y0*2.0f,z0*2.0f}});
            model.vertices.push_back({{ 0.5f,y1,z1,1.0f},{1.0f,1.0f},{0.0f,y1*2.0f,z1*2.0f}});
            model.vertices.push_back({{-0.5f,y1,z1,1.0f},{0.0f,1.0f},{0.0f,y1*2.0f,z1*2.0f}});
            model.indices.insert(model.indices.end(), {
                base+0u, base+1u, base+2u, base+0u, base+2u, base+3u});
            for (uint32_t cap = 0; cap < 2; ++cap) {
                const float x = cap == 0 ? -0.5f : 0.5f;
                const float normalX = cap == 0 ? -1.0f : 1.0f;
                const uint32_t capBase = static_cast<uint32_t>(model.vertices.size());
                model.vertices.push_back({{x,0.0f,0.0f,1.0f},{0.5f,0.5f},{normalX,0.0f,0.0f}});
                model.vertices.push_back({{x,y0,z0,1.0f},{y0+0.5f,z0+0.5f},{normalX,0.0f,0.0f}});
                model.vertices.push_back({{x,y1,z1,1.0f},{y1+0.5f,z1+0.5f},{normalX,0.0f,0.0f}});
                if (cap == 0)
                    model.indices.insert(model.indices.end(), {capBase,capBase+2u,capBase+1u});
                else
                    model.indices.insert(model.indices.end(), {capBase,capBase+1u,capBase+2u});
            }
        }
        model.subMeshes.push_back({
            "wheel_proxy", 0u, static_cast<uint32_t>(model.indices.size()), 0u});
        model.rootNode.name = "course_rail_wheel_proxy_root";
        model.rootNode.transform = {
            {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
        model.rootNode.localMatrix = ge3::MakeIdentity4x4();
        ge3::EnsureModelDataMaterialLayout(model);
        RepairModelGeometryOrientation(model);
        return model;
    }

    std::vector<OrbitRibbonVertex> BuildOrbitRibbonVertices() {
        auto makeVertex = [](float t, float side, float ribbonIndex) {
            OrbitRibbonVertex vertex{};
            vertex.position = {t, side, ribbonIndex, 1.0f};
            vertex.texcoord = {t, side * 0.5f + 0.5f};
            vertex.normal = {0.0f, 0.0f, 1.0f};
            return vertex;
        };

        constexpr std::int32_t kRibbonCount = 4;
        constexpr std::int32_t kSegments = 44;
        std::vector<OrbitRibbonVertex> vertices;
        vertices.reserve(static_cast<size_t>(kRibbonCount) * kSegments * 6);

        for (std::int32_t ribbon = 0; ribbon < kRibbonCount; ++ribbon) {
            const float ribbonIndex = static_cast<float>(ribbon);
            for (std::int32_t segment = 0; segment < kSegments; ++segment) {
                const float t0 = static_cast<float>(segment) / static_cast<float>(kSegments);
                const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kSegments);

                const OrbitRibbonVertex a = makeVertex(t0, -1.0f, ribbonIndex);
                const OrbitRibbonVertex b = makeVertex(t1, -1.0f, ribbonIndex);
                const OrbitRibbonVertex c = makeVertex(t0, 1.0f, ribbonIndex);
                const OrbitRibbonVertex d = makeVertex(t1, 1.0f, ribbonIndex);

                vertices.push_back(a);
                vertices.push_back(c);
                vertices.push_back(b);
                vertices.push_back(b);
                vertices.push_back(c);
                vertices.push_back(d);
            }
        }

        return vertices;
    }

    const NodeAnimation* FindNodeAnimationRecursive(
        const AnimationClip& animation,
        const ge3::Node& node) {
        auto found = animation.nodeAnimations.find(node.name);
        if (found != animation.nodeAnimations.end()) {
            return &found->second;
        }

        for (const ge3::Node& child : node.children) {
            if (const NodeAnimation* childAnimation =
                    FindNodeAnimationRecursive(animation, child)) {
                return childAnimation;
            }
        }
        return nullptr;
    }

    const NodeAnimation* FindAnimatedCubeNodeAnimation(
        const AnimationClip& animation,
        const ge3::Node& rootNode) {
        if (const NodeAnimation* nodeAnimation =
                FindNodeAnimationRecursive(animation, rootNode)) {
            return nodeAnimation;
        }
        if (!animation.nodeAnimations.empty()) {
            return &animation.nodeAnimations.begin()->second;
        }
        return nullptr;
    }

    ge3::Vector3 ExtractTranslation(const ge3::Matrix4x4& matrix) {
        return { matrix.m[3][0], matrix.m[3][1], matrix.m[3][2] };
    }

    ComPtr<ID3D12Resource> CreateUavBufferResource(
        ComPtr<ID3D12Device> device,
        size_t sizeInBytes,
        D3D12_RESOURCE_STATES initialState) {
        (void)initialState;
        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resourceDesc.Width = (sizeInBytes + 0xFF) & ~static_cast<size_t>(0xFF);
        resourceDesc.Height = 1;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

        ComPtr<ID3D12Resource> resource;
        const HRESULT hr = device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_COMMON,
            nullptr,
            IID_PPV_ARGS(&resource));
        assert(SUCCEEDED(hr));
        return resource;
    }

    ComPtr<ID3D12Resource> CreateDefaultBufferResource(
        ComPtr<ID3D12Device> device,
        size_t sizeInBytes,
        D3D12_RESOURCE_STATES initialState) {
        (void)initialState;
        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resourceDesc.Width = (sizeInBytes + 0xFF) & ~static_cast<size_t>(0xFF);
        resourceDesc.Height = 1;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ComPtr<ID3D12Resource> resource;
        const HRESULT hr = device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_COMMON,
            nullptr,
            IID_PPV_ARGS(&resource));
        assert(SUCCEEDED(hr));
        return resource;
    }

    void UploadStaticBufferData(
        ComPtr<ID3D12Device> device,
        ID3D12GraphicsCommandList* commandList,
        ID3D12Resource* destination,
        const void* source,
        size_t sizeInBytes,
        D3D12_RESOURCE_STATES finalState,
        std::vector<ComPtr<ID3D12Resource>>& retainedUploadResources) {
        assert(commandList != nullptr);
        assert(destination != nullptr);
        assert(source != nullptr);
        assert(sizeInBytes > 0);

        ComPtr<ID3D12Resource> uploadResource = ge3::graphics::CreateBufferResource(device, sizeInBytes);
        void* mappedData = nullptr;
        uploadResource->Map(0, nullptr, &mappedData);
        std::memcpy(mappedData, source, sizeInBytes);
        uploadResource->Unmap(0, nullptr);

        D3D12_RESOURCE_BARRIER copyBarrier{};
        copyBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copyBarrier.Transition.pResource = destination;
        copyBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
        copyBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        copyBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        commandList->ResourceBarrier(1, &copyBarrier);

        commandList->CopyBufferRegion(
            destination,
            0,
            uploadResource.Get(),
            0,
            sizeInBytes);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = destination;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = finalState;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        commandList->ResourceBarrier(1, &barrier);

        retainedUploadResources.push_back(uploadResource);
    }

    GpuMeshResource CreateGpuMeshResource(
        ComPtr<ID3D12Device> device,
        ID3D12GraphicsCommandList* uploadCommandList,
        const ge3::ModelData& modelData,
        std::vector<ComPtr<ID3D12Resource>>& retainedUploadResources) {
        GpuMeshResource mesh{};
        mesh.vertexCount = UINT(modelData.vertices.size());
        mesh.indexCount = UINT(modelData.indices.size());
        if (mesh.vertexCount == 0 || mesh.indexCount == 0) {
            return mesh;
        }

        constexpr D3D12_RESOURCE_STATES kStaticVertexReadState =
            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

        mesh.vertexResource =
            CreateDefaultBufferResource(
                device,
                sizeof(ge3::VertexData) * modelData.vertices.size(),
                D3D12_RESOURCE_STATE_COMMON);
        UploadStaticBufferData(
            device,
            uploadCommandList,
            mesh.vertexResource.Get(),
            modelData.vertices.data(),
            sizeof(ge3::VertexData) * modelData.vertices.size(),
            kStaticVertexReadState,
            retainedUploadResources);

        mesh.vbv.BufferLocation = mesh.vertexResource->GetGPUVirtualAddress();
        mesh.vbv.SizeInBytes = UINT(sizeof(ge3::VertexData) * modelData.vertices.size());
        mesh.vbv.StrideInBytes = sizeof(ge3::VertexData);

        mesh.indexResource =
            CreateDefaultBufferResource(
                device,
                sizeof(uint32_t) * modelData.indices.size(),
                D3D12_RESOURCE_STATE_COMMON);
        UploadStaticBufferData(
            device,
            uploadCommandList,
            mesh.indexResource.Get(),
            modelData.indices.data(),
            sizeof(uint32_t) * modelData.indices.size(),
            D3D12_RESOURCE_STATE_INDEX_BUFFER,
            retainedUploadResources);

        mesh.ibv.BufferLocation = mesh.indexResource->GetGPUVirtualAddress();
        mesh.ibv.SizeInBytes = UINT(sizeof(uint32_t) * modelData.indices.size());
        mesh.ibv.Format = DXGI_FORMAT_R32_UINT;
        return mesh;
    }

    SkinCluster CreateSkinCluster(
        ComPtr<ID3D12Device> device,
        const Skeleton& skeleton,
        const ge3::ModelData& modelData,
        const GpuMeshResource& mesh,
        ID3D12GraphicsCommandList* uploadCommandList,
        ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap,
        uint32_t descriptorSizeSRV,
        uint32_t skinningDescriptorBaseIndex,
        std::vector<ComPtr<ID3D12Resource>>& retainedUploadResources) {
        SkinCluster skinCluster{};
        const size_t jointCount = skeleton.joints.size();
        const size_t vertexCount = modelData.vertices.size();
        if (jointCount == 0 || vertexCount == 0 || !mesh.vertexResource) {
            return skinCluster;
        }

        const uint32_t vertexSrvIndex = skinningDescriptorBaseIndex + 0;
        const uint32_t influenceSrvIndex = skinningDescriptorBaseIndex + 1;
        const uint32_t paletteSrvIndex = skinningDescriptorBaseIndex + 2;
        const uint32_t skinnedVertexUavIndex = skinningDescriptorBaseIndex + 3;

        skinCluster.inverseBindPoseMatrices.resize(jointCount);
        std::fill(
            skinCluster.inverseBindPoseMatrices.begin(),
            skinCluster.inverseBindPoseMatrices.end(),
            ge3::MakeIdentity4x4());
        skinCluster.meshRootInverseMatrix = ge3::MakeIdentity4x4();
        ge3::Matrix4x4 meshRootBindMatrix = ge3::MakeIdentity4x4();
        if (TryBuildMeshRootBindMatrix(
                skeleton,
                modelData,
                meshRootBindMatrix)) {
            skinCluster.meshRootInverseMatrix = ge3::Inverse(meshRootBindMatrix);
        }

        skinCluster.paletteEntries.resize(jointCount);
        skinCluster.paletteResource =
            CreateDefaultBufferResource(
                device,
                sizeof(JointPaletteEntry) * jointCount,
                D3D12_RESOURCE_STATE_COMMON);
        skinCluster.paletteState = D3D12_RESOURCE_STATE_COMMON;
        skinCluster.paletteUploadResource =
            ge3::graphics::CreateBufferResource(device, sizeof(JointPaletteEntry) * jointCount);
        skinCluster.paletteUploadResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&skinCluster.mappedPaletteUpload));

        skinCluster.paletteSrvCpu =
            AppRenderResources::GetCPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                paletteSrvIndex);
        skinCluster.paletteSrvGpu =
            AppRenderResources::GetGPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                paletteSrvIndex);

        D3D12_SHADER_RESOURCE_VIEW_DESC paletteSrvDesc{};
        paletteSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
        paletteSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        paletteSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        paletteSrvDesc.Buffer.FirstElement = 0;
        paletteSrvDesc.Buffer.NumElements = UINT(jointCount);
        paletteSrvDesc.Buffer.StructureByteStride = sizeof(JointPaletteEntry);
        paletteSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
        device->CreateShaderResourceView(
            skinCluster.paletteResource.Get(),
            &paletteSrvDesc,
            skinCluster.paletteSrvCpu);

        skinCluster.vertexSrvCpu =
            AppRenderResources::GetCPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                vertexSrvIndex);
        skinCluster.vertexSrvGpu =
            AppRenderResources::GetGPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                vertexSrvIndex);

        D3D12_SHADER_RESOURCE_VIEW_DESC vertexSrvDesc{};
        vertexSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
        vertexSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        vertexSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        vertexSrvDesc.Buffer.FirstElement = 0;
        vertexSrvDesc.Buffer.NumElements = UINT(vertexCount);
        vertexSrvDesc.Buffer.StructureByteStride = sizeof(ge3::VertexData);
        vertexSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
        device->CreateShaderResourceView(
            mesh.vertexResource.Get(),
            &vertexSrvDesc,
            skinCluster.vertexSrvCpu);

        std::vector<VertexInfluence> influences(vertexCount);

        constexpr D3D12_RESOURCE_STATES kStaticInfluenceReadState =
            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        skinCluster.influenceResource =
            CreateDefaultBufferResource(
                device,
                sizeof(VertexInfluence) * vertexCount,
                D3D12_RESOURCE_STATE_COMMON);
        skinCluster.influenceBufferView.BufferLocation =
            skinCluster.influenceResource->GetGPUVirtualAddress();
        skinCluster.influenceBufferView.SizeInBytes =
            UINT(sizeof(VertexInfluence) * vertexCount);
        skinCluster.influenceBufferView.StrideInBytes = sizeof(VertexInfluence);

        skinCluster.influenceSrvCpu =
            AppRenderResources::GetCPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                influenceSrvIndex);
        skinCluster.influenceSrvGpu =
            AppRenderResources::GetGPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                influenceSrvIndex);

        D3D12_SHADER_RESOURCE_VIEW_DESC influenceSrvDesc{};
        influenceSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
        influenceSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        influenceSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        influenceSrvDesc.Buffer.FirstElement = 0;
        influenceSrvDesc.Buffer.NumElements = UINT(vertexCount);
        influenceSrvDesc.Buffer.StructureByteStride = sizeof(VertexInfluence);
        influenceSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
        device->CreateShaderResourceView(
            skinCluster.influenceResource.Get(),
            &influenceSrvDesc,
            skinCluster.influenceSrvCpu);

        skinCluster.skinnedVertexResource = CreateUavBufferResource(
            device,
            sizeof(ge3::VertexData) * vertexCount,
            D3D12_RESOURCE_STATE_COMMON);
        skinCluster.skinnedVertexState = D3D12_RESOURCE_STATE_COMMON;
        skinCluster.skinnedVertexBufferView.BufferLocation =
            skinCluster.skinnedVertexResource->GetGPUVirtualAddress();
        skinCluster.skinnedVertexBufferView.SizeInBytes =
            UINT(sizeof(ge3::VertexData) * vertexCount);
        skinCluster.skinnedVertexBufferView.StrideInBytes = sizeof(ge3::VertexData);

        skinCluster.skinnedVertexUavCpu =
            AppRenderResources::GetCPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                skinnedVertexUavIndex);
        skinCluster.skinnedVertexUavGpu =
            AppRenderResources::GetGPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                skinnedVertexUavIndex);

        D3D12_UNORDERED_ACCESS_VIEW_DESC skinnedVertexUavDesc{};
        skinnedVertexUavDesc.Format = DXGI_FORMAT_UNKNOWN;
        skinnedVertexUavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        skinnedVertexUavDesc.Buffer.FirstElement = 0;
        skinnedVertexUavDesc.Buffer.NumElements = UINT(vertexCount);
        skinnedVertexUavDesc.Buffer.StructureByteStride = sizeof(ge3::VertexData);
        skinnedVertexUavDesc.Buffer.CounterOffsetInBytes = 0;
        skinnedVertexUavDesc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
        device->CreateUnorderedAccessView(
            skinCluster.skinnedVertexResource.Get(),
            nullptr,
            &skinnedVertexUavDesc,
            skinCluster.skinnedVertexUavCpu);

        skinCluster.skinningInfoResource =
            ge3::graphics::CreateBufferResource(device, sizeof(SkinningInformation));
        skinCluster.skinningInfoResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&skinCluster.mappedSkinningInfo));
        skinCluster.mappedSkinningInfo->numVertices = UINT(vertexCount);

        for (const auto& [jointName, jointWeight] : modelData.skinClusterData) {
            const auto jointIt = skeleton.jointMap.find(jointName);
            if (jointIt == skeleton.jointMap.end()) {
                continue;
            }

            const uint32_t jointIndex = static_cast<uint32_t>(jointIt->second);
            if (jointIndex >= skinCluster.inverseBindPoseMatrices.size()) {
                continue;
            }
            skinCluster.inverseBindPoseMatrices[jointIndex] =
                jointWeight.inverseBindPoseMatrix;

            for (const ge3::VertexWeightData& vertexWeight : jointWeight.vertexWeights) {
                if (vertexWeight.vertexIndex >= influences.size()) {
                    continue;
                }

                VertexInfluence& influence = influences[vertexWeight.vertexIndex];
                for (uint32_t influenceIndex = 0;
                     influenceIndex < kNumMaxInfluence;
                     ++influenceIndex) {
                    if (influence.weights[influenceIndex] == 0.0f) {
                        influence.weights[influenceIndex] = vertexWeight.weight;
                        influence.jointIndices[influenceIndex] =
                            static_cast<int32_t>(jointIndex);
                        break;
                    }
                }
            }
        }

        for (VertexInfluence& influence : influences) {
            float sum = 0.0f;
            for (float weight : influence.weights) {
                sum += weight;
            }
            if (sum <= 0.0f) {
                influence.weights[0] = 1.0f;
                influence.jointIndices[0] = 0;
                continue;
            }
            for (float& weight : influence.weights) {
                weight /= sum;
            }
        }

        UploadStaticBufferData(
            device,
            uploadCommandList,
            skinCluster.influenceResource.Get(),
            influences.data(),
            sizeof(VertexInfluence) * influences.size(),
            kStaticInfluenceReadState,
            retainedUploadResources);

        return skinCluster;
    }

    void UpdateSkinCluster(SkinCluster& skinCluster, const Skeleton& skeleton) {
        if (skinCluster.paletteEntries.empty()) {
            return;
        }

        for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
            if (jointIndex >= skinCluster.inverseBindPoseMatrices.size() ||
                jointIndex >= skinCluster.paletteEntries.size()) {
                break;
            }

            ge3::Matrix4x4 skinMatrix = BuildMeshSpaceSkinningMatrix(
                skinCluster.inverseBindPoseMatrices[jointIndex],
                skeleton.joints[jointIndex].skeletonSpaceMatrix,
                skinCluster.meshRootInverseMatrix);
            skinCluster.paletteEntries[jointIndex].skeletonSpaceMatrix = skinMatrix;
            skinCluster.paletteEntries[jointIndex].skeletonSpaceInverseTransposeMatrix =
                ge3::Transpose(ge3::Inverse(skinMatrix));
        }
        skinCluster.paletteDirty = true;
    }

    bool LoadSkinnedModelInstance(
        SkinnedModelInstance& instance,
        ComPtr<ID3D12Device> device,
        ID3D12GraphicsCommandList* uploadCommandList,
        ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap,
        uint32_t descriptorSizeSRV,
        uint32_t skinningDescriptorBaseIndex,
        std::vector<ComPtr<ID3D12Resource>>& retainedUploadResources,
        const std::string& name,
        const std::string& directory,
        const std::string& filename,
        const ge3::Transform& transform) {
        instance = {};
        instance.name = name;
        instance.directory = directory;
        instance.filename = filename;
        instance.transform = transform;
        instance.animator.loop = true;
        instance.animator.playing = true;
        instance.animator.speed = 1.0f;

        // Teaching/demo models are optional and omitted from the rail package.
        if (!std::filesystem::is_regular_file(std::filesystem::path(directory) / filename)) {
            return false;
        }
        instance.model = LoadModelWithAssimp(directory, filename);
        instance.animation = LoadAnimationFile(directory, filename);
        if (instance.model.vertices.empty() ||
            instance.model.indices.empty() ||
            instance.model.rootNode.name.empty()) {
            OutputDebugStringA(("[AppSceneResources] Skinned model could not be loaded: " +
                directory + "/" + filename + "\n").c_str());
            return false;
        }

        instance.mesh = CreateGpuMeshResource(
            device,
            uploadCommandList,
            instance.model,
            retainedUploadResources);
        instance.skeleton = CreateSkeleton(instance.model.rootNode);
        ApplyAnimation(instance.skeleton, instance.animation, 0.0f);
        UpdateSkeleton(instance.skeleton);
        instance.skinCluster = CreateSkinCluster(
            device,
            instance.skeleton,
            instance.model,
            instance.mesh,
            uploadCommandList,
            srvDescriptorHeap,
            descriptorSizeSRV,
            skinningDescriptorBaseIndex,
            retainedUploadResources);
        UpdateSkinCluster(instance.skinCluster, instance.skeleton);

        instance.transformResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        instance.transformResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&instance.transformData));
        instance.transformData->wvp = ge3::MakeIdentity4x4();
        instance.transformData->world = ge3::MakeIdentity4x4();
        instance.transformData->worldInverseTranspose = ge3::MakeIdentity4x4();
        instance.loaded = instance.mesh.indexCount > 0 &&
            instance.skinCluster.paletteSrvGpu.ptr != 0 &&
            instance.transformData != nullptr;
        return instance.loaded;
    }

    void UpdateSkinnedModelInstance(
        SkinnedModelInstance& instance,
        float deltaTime,
        bool play,
        bool loop,
        float speed,
        float& animationTime) {
        if (!instance.loaded) {
            return;
        }

        const bool animationTimeChanged =
            std::fabs(instance.animator.time - animationTime) > 0.00001f;
        if (!play && !animationTimeChanged && !instance.skinCluster.paletteDirty) {
            instance.animator.playing = false;
            instance.animator.loop = loop;
            instance.animator.speed = speed;
            return;
        }

        instance.animator.time = animationTime;
        instance.animator.playing = play;
        instance.animator.loop = loop;
        instance.animator.speed = speed;
        if (play) {
            instance.animator.Update(deltaTime, instance.animation.duration);
            animationTime = instance.animator.time;
        }

        ApplyAnimation(instance.skeleton, instance.animation, animationTime);
        UpdateSkeleton(instance.skeleton);
        UpdateSkinCluster(instance.skinCluster, instance.skeleton);
    }

    void UpdateSkinnedModelInstanceTransform(
        SkinnedModelInstance& instance,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix) {
        if (!instance.loaded || instance.transformData == nullptr) {
            return;
        }

        ge3::Matrix4x4 baseWorld = ge3::MakeAffineMatrix(
            instance.transform.scale,
            instance.transform.rotate,
            instance.transform.translate);
        instance.transformData->world = baseWorld;
        instance.transformData->wvp = ge3::Multiply(baseWorld, ge3::Multiply(viewMatrix, projMatrix));
        instance.transformData->worldInverseTranspose = ge3::Transpose(ge3::Inverse(baseWorld));
    }

} // namespace

ge3::ModelData BuildTrainingSwordModelDataForSubmission() {
    return BuildTrainingSwordModelData();
}

ge3::ModelData BuildRailVehicleModelDataForSubmission() {
    return BuildRailVehicleModelData();
}

ge3::ModelData BuildRailGameOverWheelModelData() { return BuildCourseRailWheelProxyModelData(); }

ge3::ModelData BuildRailVehicleBreakawayModelData(bool panelOnly) {
    return BuildRailVehicleModelData(true,panelOnly);
}

ge3::ModelData BuildRailVehicleFractureModelData(size_t part) {
    if (part >= RailVehicleBreakaway::kFractureParts.size()) return {};
    return BuildRailVehicleModelData(true, false, static_cast<CartFracturePart>(part));
}

ge3::Material BuildRailVehicleTitleMaterial(const ge3::MaterialData& source, const ge3::Material& gameplayMaterial,
    const ge3::DirectionalLight& gameplayLight, ge3::Vector3 referenceNormal,
    ge3::Vector3 referenceView, float exposureRatio) {
    ge3::Material material{};
    // Shade the same linear paint used by gameplay. Baking a legacy highlight
    // into albedo clipped all three paint channels and turned the teal cart grey.
    (void)gameplayLight; (void)referenceNormal; (void)referenceView;
    const bool iron=source.name=="iron_running_gear";
    const bool trim=source.name=="safety_trim";
    const ge3::Vector3 base=iron?ge3::Vector3{.095f,.115f,.13f}:trim?ge3::Vector3{.84f,.37f,.057f}:
        ge3::Vector3{source.baseColorFactor.x,source.baseColorFactor.y,source.baseColorFactor.z};
    material.color={base.x,base.y,base.z,source.baseColorFactor.w*gameplayMaterial.color.w};
    material.enableLighting=true;
    material.uvTransform=ge3::MakeIdentity4x4();
    material.shininess=iron?.46f:trim?.48f:.60f;
    material.environmentCoefficient=iron?.64f:.04f;
    material.specularMode=8;
    material.padding2[0] = std::isfinite(exposureRatio) && exposureRatio > 0.0f ? exposureRatio : 1.0f;
    return material;
}

bool AppSceneResources::Initialize(
    ComPtr<ID3D12Device> device,
    ID3D12GraphicsCommandList* uploadCommandList,
    ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap,
    uint32_t descriptorSizeSRV,
    uint32_t frameCount) {
    assert(uploadCommandList != nullptr);
    if (frameCount == 0) {
        return false;
    }
    terrainPbrDevice_ = device;
    terrainPbrSrvHeap_ = srvDescriptorHeap;
    terrainPbrDescriptorSize_ = descriptorSizeSRV;

    // =========================================================
    // Sprite geometry
    // =========================================================
    renderBindings_.indexResourceSprite = ge3::graphics::CreateBufferResource(device, sizeof(uint32_t) * 6);
    renderBindings_.vertexResourceSprite = ge3::graphics::CreateBufferResource(device, sizeof(ge3::VertexData) * 6);

    renderBindings_.transformationMatrixResourceSprite =
        ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
    renderBindings_.transformationMatrixResourceSprite->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.transformationMatrixDataSprite));
    renderBindings_.transformationMatrixDataSprite->wvp = ge3::MakeIdentity4x4();
    renderBindings_.transformationMatrixDataSprite->world = ge3::MakeIdentity4x4();
    renderBindings_.transformationMatrixDataSprite->worldInverseTranspose = ge3::MakeIdentity4x4();

    renderBindings_.indexBufferViewSprite.BufferLocation =
        renderBindings_.indexResourceSprite->GetGPUVirtualAddress();
    renderBindings_.indexBufferViewSprite.SizeInBytes = sizeof(uint32_t) * 6;
    renderBindings_.indexBufferViewSprite.Format = DXGI_FORMAT_R32_UINT;

    renderBindings_.vertexBufferViewSprite.BufferLocation =
        renderBindings_.vertexResourceSprite->GetGPUVirtualAddress();
    renderBindings_.vertexBufferViewSprite.SizeInBytes = sizeof(ge3::VertexData) * 6;
    renderBindings_.vertexBufferViewSprite.StrideInBytes = sizeof(ge3::VertexData);

    uint32_t* indexDataSprite = nullptr;
    renderBindings_.indexResourceSprite->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&indexDataSprite));
    indexDataSprite[0] = 0;
    indexDataSprite[1] = 1;
    indexDataSprite[2] = 2;
    indexDataSprite[3] = 3;
    indexDataSprite[4] = 4;
    indexDataSprite[5] = 5;

    ge3::VertexData* vertexDataSprite = nullptr;
    renderBindings_.vertexResourceSprite->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&vertexDataSprite));

    vertexDataSprite[0].position = { -0.5f, -0.5f, 0.0f, 1.0f };
    vertexDataSprite[0].texcoord = { 0.0f, 1.0f };

    vertexDataSprite[1].position = { -0.5f,  0.5f, 0.0f, 1.0f };
    vertexDataSprite[1].texcoord = { 0.0f, 0.0f };

    vertexDataSprite[2].position = { 0.5f, -0.5f, 0.0f, 1.0f };
    vertexDataSprite[2].texcoord = { 1.0f, 1.0f };

    vertexDataSprite[3].position = { -0.5f,  0.5f, 0.0f, 1.0f };
    vertexDataSprite[3].texcoord = { 0.0f, 0.0f };

    vertexDataSprite[4].position = { 0.5f,  0.5f, 0.0f, 1.0f };
    vertexDataSprite[4].texcoord = { 1.0f, 0.0f };

    vertexDataSprite[5].position = { 0.5f, -0.5f, 0.0f, 1.0f };
    vertexDataSprite[5].texcoord = { 1.0f, 1.0f };

    // =========================================================
    // Materials
    // =========================================================
    renderBindings_.materialResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::Material));
    renderBindings_.materialResource->Map(0, nullptr, reinterpret_cast<void**>(&renderBindings_.materialData));
    renderBindings_.materialData->color = ge3::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    renderBindings_.materialData->enableLighting = true;
    renderBindings_.materialData->shininess = 3.0f;
    renderBindings_.materialData->environmentCoefficient = 0.3f;
    renderBindings_.materialData->specularMode = 1;
    renderBindings_.materialData->uvTransform = ge3::MakeIdentity4x4();

    renderBindings_.terrainMaterialResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::Material));
    renderBindings_.terrainMaterialResource->Map(0, nullptr, reinterpret_cast<void**>(&renderBindings_.terrainMaterialData));
    renderBindings_.terrainMaterialData->color = ge3::Vector4(1.02f, 0.96f, 0.90f, 1.0f);
    renderBindings_.terrainMaterialData->enableLighting = true;
    renderBindings_.terrainMaterialData->shininess = 2.0f;
    renderBindings_.terrainMaterialData->environmentCoefficient = 0.0f;
    renderBindings_.terrainMaterialData->specularMode = 1;
    renderBindings_.terrainMaterialData->uvTransform = ge3::MakeIdentity4x4();

    renderBindings_.terrainPbrMaterialResource =
        ge3::graphics::CreateBufferResource(device, sizeof(TerrainPbrLibraryGpuConstants));
    renderBindings_.terrainPbrMaterialResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.terrainPbrMaterialData));
    *renderBindings_.terrainPbrMaterialData = {};

    renderBindings_.materialResourceSprite = ge3::graphics::CreateBufferResource(device, sizeof(ge3::Material));
    renderBindings_.materialResourceSprite->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.materialDataSprite));
    renderBindings_.materialDataSprite->color = ge3::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    renderBindings_.materialDataSprite->enableLighting = false;
    renderBindings_.materialDataSprite->shininess = 1.0f;
    renderBindings_.materialDataSprite->environmentCoefficient = 0.0f;
    renderBindings_.materialDataSprite->specularMode = 1;
    renderBindings_.materialDataSprite->uvTransform = ge3::MakeIdentity4x4();

    // =========================================================
    // Lights
    // =========================================================
    renderBindings_.directionalLightData.color = { 1.0f, 1.0f, 1.0f, 1.0f };
    ge3::Vector3 dir = { 0.0f, -1.0f, 0.0f };
    dir = ge3::Normalize(dir);
    renderBindings_.directionalLightData.direction = dir;
    renderBindings_.directionalLightData.intensity = 1.5f;

    renderBindings_.directionalLightResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::DirectionalLight));
    renderBindings_.directionalLightResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.mappedLight));
    *renderBindings_.mappedLight = renderBindings_.directionalLightData;

    renderBindings_.pointLightData.color = { 1,1,1,1 };
    renderBindings_.pointLightData.position = { 0.0f, 2.0f, 0.0f };
    renderBindings_.pointLightData.intensity = 1.0f;
    renderBindings_.pointLightData.radius = 10.0f;
    renderBindings_.pointLightData.decay = 2.0f;

    renderBindings_.pointLightResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::PointLight));
    renderBindings_.pointLightResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.mappedPointLight));
    *renderBindings_.mappedPointLight = renderBindings_.pointLightData;

    renderBindings_.spotLight.color = { 1,1,1,1 };
    renderBindings_.spotLight.position = { 2.0f, 1.25f, 0.0f };
    renderBindings_.spotLight.direction = ge3::Normalize(ge3::Vector3{ -1.0f, -1.0f, 0.0f });
    renderBindings_.spotLight.distance = 7.0f;
    renderBindings_.spotLight.intensity = 5.0f;
    renderBindings_.spotLight.decay = 2.0f;
    renderBindings_.spotLight.cosAngle = std::cos(std::numbers::pi_v<float> / 3.0f);

    renderBindings_.spotLightResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::SpotLight));
    renderBindings_.spotLightResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&renderBindings_.mappedSpotLight));
    *renderBindings_.mappedSpotLight = renderBindings_.spotLight;

    // =========================================================
    // Camera
    // =========================================================
    cameraData_ = {};
    cameraData_.worldPosition = {0.0f, 0.0f, -5.0f};
    renderBindings_.cameraConstants = &cameraData_;
    cameraFrames_.resize(frameCount);
    const D3D12_RANGE noCpuReads{0, 0};
    for (CameraFrameUpload& frame : cameraFrames_) {
        frame.resource = ge3::graphics::CreateBufferResource(device, sizeof(CameraForGPU));
        if (!frame.resource || FAILED(frame.resource->Map(
                0, &noCpuReads, reinterpret_cast<void**>(&frame.destination)))) {
            return false;
        }
        *frame.destination = cameraData_;
    }
    BindCameraFrame(0);

    // =========================================================
    // Cascaded shadow maps
    // =========================================================
    renderBindings_.cascadeShadowResource = ge3::graphics::CreateBufferResource(device, sizeof(CascadeShadowData));
    renderBindings_.cascadeShadowResource->Map(0, nullptr, reinterpret_cast<void**>(&renderBindings_.mappedCascadeShadow));
    renderBindings_.mappedCascadeShadow->cascadeSplits = ge3::Vector4(120.0f, 260.0f, 520.0f, 960.0f);
    renderBindings_.mappedCascadeShadow->parameters = ge3::Vector4(
        0.0018f,
        0.62f,
        1.0f,
        1.0f / static_cast<float>(kCascadeShadowMapSize));

    for (uint32_t cascade = 0; cascade < kCascadeShadowCount; ++cascade) {
        renderBindings_.cascadeShadowDrawResources[cascade] = ge3::graphics::CreateBufferResource(device, sizeof(CascadeShadowData));
        renderBindings_.cascadeShadowDrawResources[cascade]->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.mappedCascadeShadowDraw[cascade]));
        *renderBindings_.mappedCascadeShadowDraw[cascade] = *renderBindings_.mappedCascadeShadow;
        renderBindings_.mappedCascadeShadowDraw[cascade]->parameters.w = static_cast<float>(cascade);
    }

    D3D12_DESCRIPTOR_HEAP_DESC shadowDsvHeapDesc{};
    shadowDsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    shadowDsvHeapDesc.NumDescriptors = kCascadeShadowCount;
    shadowDsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    HRESULT shadowHeapHr = device->CreateDescriptorHeap(
        &shadowDsvHeapDesc,
        IID_PPV_ARGS(&renderBindings_.cascadeShadowDsvHeap));
    assert(SUCCEEDED(shadowHeapHr));

    const uint32_t shadowDsvIncrement =
        device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    D3D12_CPU_DESCRIPTOR_HANDLE shadowDsvStart =
        renderBindings_.cascadeShadowDsvHeap->GetCPUDescriptorHandleForHeapStart();

    for (uint32_t cascade = 0; cascade < kCascadeShadowCount; ++cascade) {
        renderBindings_.cascadeShadowMaps[cascade] = CreateDepthShadowTexture(
            device.Get(),
            kCascadeShadowMapSize,
            kCascadeShadowMapSize,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        renderBindings_.cascadeShadowStates[cascade] = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

        renderBindings_.cascadeShadowDsvCpu[cascade] = shadowDsvStart;
        renderBindings_.cascadeShadowDsvCpu[cascade].ptr +=
            static_cast<SIZE_T>(shadowDsvIncrement) * cascade;

        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
        dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
        device->CreateDepthStencilView(
            renderBindings_.cascadeShadowMaps[cascade].Get(),
            &dsvDesc,
            renderBindings_.cascadeShadowDsvCpu[cascade]);

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.PlaneSlice = 0;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;

        D3D12_CPU_DESCRIPTOR_HANDLE srvCpu = AppRenderResources::GetCPUDescriptorHandle(
            srvDescriptorHeap,
            descriptorSizeSRV,
            kCascadeShadowSrvBaseIndex + cascade);
        renderBindings_.cascadeShadowSrvGpuHandles[cascade] = AppRenderResources::GetGPUDescriptorHandle(
            srvDescriptorHeap,
            descriptorSizeSRV,
            kCascadeShadowSrvBaseIndex + cascade);
        device->CreateShaderResourceView(
            renderBindings_.cascadeShadowMaps[cascade].Get(),
            &srvDesc,
            srvCpu);
    }
    renderBindings_.cascadeShadowSrvGpu = AppRenderResources::GetGPUDescriptorHandle(
        srvDescriptorHeap,
        descriptorSizeSRV,
        kCascadeShadowSrvBaseIndex);
    renderBindings_.cascadeShadowSrvTableGpu = renderBindings_.cascadeShadowSrvGpu;

    // =========================================================
    // Texture 2譫・
    // slot 1, 2 繧剃ｽｿ逕ｨ・・lot 0 縺ｯ ImGui 逕ｨ縺ｮ蜑肴署・・
    // =========================================================
    DirectX::ScratchImage mipImages = AppRenderResources::LoadTexture("Resources/common/neutralSurface.bmp");
    const DirectX::TexMetadata& metadata = mipImages.GetMetadata();
    renderBindings_.textureResource = AppRenderResources::CreateTextureResource(device, metadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.textureResource,
        mipImages,
        initialUploadResources_);

    renderBindings_.textureResource2 = renderBindings_.textureResource;
    const DirectX::TexMetadata& metadata2 = metadata;

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = metadata.format;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = UINT(metadata.mipLevels);

    renderBindings_.textureSrvHandleCPU = AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);
    renderBindings_.textureSrvHandleGPU = AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);
    device->CreateShaderResourceView(renderBindings_.textureResource.Get(), &srvDesc, renderBindings_.textureSrvHandleCPU);

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc2{};
    srvDesc2.Format = metadata2.format;
    srvDesc2.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc2.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc2.Texture2D.MipLevels = UINT(metadata2.mipLevels);

    renderBindings_.textureSrvHandleCPU2 = AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 2);
    renderBindings_.textureSrvHandleGPU2 = AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 2);
    device->CreateShaderResourceView(renderBindings_.textureResource2.Get(), &srvDesc2, renderBindings_.textureSrvHandleCPU2);

    std::string terrainMaterialLibraryError;
    if (!terrainMaterialLibrary_.LoadFromSet(
            DefaultTerrainMaterialSetPath(),
            &terrainMaterialLibraryError)) {
        terrainMaterialLibrary_.BuildFallback();
        OutputDebugStringA(
            ("[AppSceneResources] Terrain PBR definitions: " +
             terrainMaterialLibraryError +
             " -- using built-in fallback definitions.\n")
                .c_str());
    }

    const auto& terrainPbrLayers = terrainMaterialLibrary_.Layers();
    if (!LoadTerrainMaterialDefinition(DefaultTitleGroundMaterialPath(),
            renderBindings_.titleGroundMaterialDefinition, &terrainMaterialLibraryError)) {
        renderBindings_.titleGroundMaterialDefinition = terrainPbrLayers.back();
        OutputDebugStringA(("[TitleGround] " + terrainMaterialLibraryError + " -- using floor fallback.\n").c_str());
    }
    *renderBindings_.terrainPbrMaterialData = BuildTerrainPbrGpuConstants(terrainPbrLayers, renderBindings_.titleGroundMaterialDefinition);
    const auto terrainTextureLayers = BuildTerrainPbrTextureLayers(terrainPbrLayers, renderBindings_.titleGroundMaterialDefinition);
    terrainMaterialWatchSignature_ =
        ComputeTerrainMaterialWatchSignature(
            DefaultTerrainMaterialSetPath(),
            terrainMaterialLibrary_);
    terrainMaterialHotReloadStatus_ = "Loaded from disk";

    DirectX::ScratchImage terrainAlbedoImages;
    DirectX::ScratchImage terrainPbrNormalImages;
    DirectX::ScratchImage terrainPbrOrmImages;
    DirectX::ScratchImage terrainPbrHeightImages;
    std::string terrainAlbedoDiagnostics;
    std::string terrainNormalDiagnostics;
    std::string terrainOrmDiagnostics;
    std::string terrainHeightDiagnostics;
    if (!BuildTerrainPbrTextureArray(
            terrainTextureLayers,
            TerrainPbrTextureKind::kBaseColor,
            terrainAlbedoImages,
            terrainAlbedoDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            terrainTextureLayers,
            TerrainPbrTextureKind::kNormal,
            terrainPbrNormalImages,
            terrainNormalDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            terrainTextureLayers,
            TerrainPbrTextureKind::kOrm,
            terrainPbrOrmImages,
            terrainOrmDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            terrainTextureLayers,
            TerrainPbrTextureKind::kHeight,
            terrainPbrHeightImages,
            terrainHeightDiagnostics)) {
        OutputDebugStringA("[AppSceneResources] Failed to build terrain PBR texture arrays.\n");
        return false;
    }
    terrainAlbedoImages.OverrideFormat(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);

    auto uploadTerrainArray = [&](
                                  DirectX::ScratchImage& images,
                                  uint32_t descriptorIndex,
                                  ComPtr<ID3D12Resource>& resource,
                                  D3D12_CPU_DESCRIPTOR_HANDLE& cpuHandle,
                                  D3D12_GPU_DESCRIPTOR_HANDLE& gpuHandle) {
        const DirectX::TexMetadata& arrayMetadata = images.GetMetadata();
        resource = AppRenderResources::CreateTextureResource(device, arrayMetadata);
        if (resource == nullptr) {
            return false;
        }
        AppRenderResources::UploadTextureData(
            device,
            uploadCommandList,
            resource,
            images,
            initialUploadResources_);

        D3D12_SHADER_RESOURCE_VIEW_DESC arraySrvDesc{};
        arraySrvDesc.Format = arrayMetadata.format;
        arraySrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        arraySrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        arraySrvDesc.Texture2DArray.MipLevels = UINT(arrayMetadata.mipLevels);
        arraySrvDesc.Texture2DArray.ArraySize = UINT(arrayMetadata.arraySize);
        cpuHandle = AppRenderResources::GetCPUDescriptorHandle(
            srvDescriptorHeap,
            descriptorSizeSRV,
            descriptorIndex);
        gpuHandle = AppRenderResources::GetGPUDescriptorHandle(
            srvDescriptorHeap,
            descriptorSizeSRV,
            descriptorIndex);
        device->CreateShaderResourceView(resource.Get(), &arraySrvDesc, cpuHandle);
        return true;
    };

    if (!uploadTerrainArray(
            terrainAlbedoImages,
            8,
            renderBindings_.terrainAlbedoTextureResource,
            renderBindings_.terrainAlbedoTextureSrvHandleCPU,
            renderBindings_.terrainAlbedoTextureSrvHandleGPU) ||
        !uploadTerrainArray(
            terrainPbrNormalImages,
            kTerrainPbrSrvBaseIndex,
            renderBindings_.terrainPbrNormalTextureResource,
            renderBindings_.terrainPbrNormalTextureSrvHandleCPU,
            renderBindings_.terrainPbrNormalTextureSrvHandleGPU) ||
        !uploadTerrainArray(
            terrainPbrOrmImages,
            kTerrainPbrSrvBaseIndex + 1u,
            renderBindings_.terrainPbrOrmTextureResource,
            renderBindings_.terrainPbrOrmTextureSrvHandleCPU,
            renderBindings_.terrainPbrOrmTextureSrvHandleGPU) ||
        !uploadTerrainArray(
            terrainPbrHeightImages,
            kTerrainPbrSrvBaseIndex + 2u,
            renderBindings_.terrainPbrHeightTextureResource,
            renderBindings_.terrainPbrHeightTextureSrvHandleCPU,
            renderBindings_.terrainPbrHeightTextureSrvHandleGPU)) {
        OutputDebugStringA("[AppSceneResources] Failed to upload terrain PBR texture arrays.\n");
        return false;
    }

    const DirectX::TexMetadata& terrainAlbedoMetadata = terrainAlbedoImages.GetMetadata();
    const DirectX::TexMetadata& terrainPbrNormalMetadata = terrainPbrNormalImages.GetMetadata();
    const DirectX::TexMetadata& terrainPbrOrmMetadata = terrainPbrOrmImages.GetMetadata();
    const DirectX::TexMetadata& terrainPbrHeightMetadata = terrainPbrHeightImages.GetMetadata();
    OutputDebugStringA(
        ("[AppSceneResources] Terrain PBR arrays: base{" + terrainAlbedoDiagnostics +
         "} normal{" + terrainNormalDiagnostics +
         "} orm{" + terrainOrmDiagnostics +
         "} height{" + terrainHeightDiagnostics + "}\n")
            .c_str());

    DirectX::ScratchImage terrainDetailCacheImages = CreateTerrainDetailCacheTexture();
    const DirectX::TexMetadata& terrainDetailCacheMetadata = terrainDetailCacheImages.GetMetadata();
    renderBindings_.terrainDetailCacheTextureResource = AppRenderResources::CreateTextureResource(device, terrainDetailCacheMetadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.terrainDetailCacheTextureResource,
        terrainDetailCacheImages,
        initialUploadResources_);

    D3D12_SHADER_RESOURCE_VIEW_DESC terrainDetailCacheSrvDesc{};
    terrainDetailCacheSrvDesc.Format = terrainDetailCacheMetadata.format;
    terrainDetailCacheSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    terrainDetailCacheSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    terrainDetailCacheSrvDesc.Texture2DArray.MipLevels = UINT(terrainDetailCacheMetadata.mipLevels);
    terrainDetailCacheSrvDesc.Texture2DArray.ArraySize = UINT(terrainDetailCacheMetadata.arraySize);

    renderBindings_.terrainDetailCacheTextureSrvHandleCPU =
        AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 9);
    renderBindings_.terrainDetailCacheTextureSrvHandleGPU =
        AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 9);
    device->CreateShaderResourceView(
        renderBindings_.terrainDetailCacheTextureResource.Get(),
        &terrainDetailCacheSrvDesc,
        renderBindings_.terrainDetailCacheTextureSrvHandleCPU);

    DirectX::ScratchImage terrainDetailNormalMapImages;
    std::string terrainDetailNormalMapSourcePath;
    const bool loadedExternalTerrainDetailNormalMap =
        TryLoadTerrainDetailNormalMapAsset(terrainDetailNormalMapImages, terrainDetailNormalMapSourcePath);
    if (!loadedExternalTerrainDetailNormalMap) {
        terrainDetailNormalMapImages = CreateTerrainDetailNormalMapTexture();
        terrainDetailNormalMapSourcePath = "generated://terrain-detail-normal-map";
    }
    {
        const std::string message =
            std::string("[AppSceneResources] Terrain detail normal map: ") +
            terrainDetailNormalMapSourcePath +
            (loadedExternalTerrainDetailNormalMap ? "\n" : " (procedural fallback)\n");
        OutputDebugStringA(message.c_str());
    }
    const DirectX::TexMetadata& terrainDetailNormalMapMetadata = terrainDetailNormalMapImages.GetMetadata();
    renderBindings_.terrainDetailNormalMapTextureResource = AppRenderResources::CreateTextureResource(device, terrainDetailNormalMapMetadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.terrainDetailNormalMapTextureResource,
        terrainDetailNormalMapImages,
        initialUploadResources_);

    D3D12_SHADER_RESOURCE_VIEW_DESC terrainDetailNormalMapSrvDesc{};
    terrainDetailNormalMapSrvDesc.Format = terrainDetailNormalMapMetadata.format;
    terrainDetailNormalMapSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    terrainDetailNormalMapSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    terrainDetailNormalMapSrvDesc.Texture2DArray.MipLevels = UINT(terrainDetailNormalMapMetadata.mipLevels);
    terrainDetailNormalMapSrvDesc.Texture2DArray.ArraySize = UINT(terrainDetailNormalMapMetadata.arraySize);

    renderBindings_.terrainDetailNormalMapTextureSrvHandleCPU =
        AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 10);
    renderBindings_.terrainDetailNormalMapTextureSrvHandleGPU =
        AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 10);
    device->CreateShaderResourceView(
        renderBindings_.terrainDetailNormalMapTextureResource.Get(),
        &terrainDetailNormalMapSrvDesc,
        renderBindings_.terrainDetailNormalMapTextureSrvHandleCPU);

    DirectX::ScratchImage flatNormalImages =
        CreateSolidColorTexture(128, 128, 255, 255);
    const DirectX::TexMetadata& flatNormalMetadata = flatNormalImages.GetMetadata();
    renderBindings_.flatNormalTextureResource =
        AppRenderResources::CreateTextureResource(device, flatNormalMetadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.flatNormalTextureResource,
        flatNormalImages,
        initialUploadResources_);
    D3D12_SHADER_RESOURCE_VIEW_DESC flatNormalSrvDesc{};
    flatNormalSrvDesc.Format = flatNormalMetadata.format;
    flatNormalSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    flatNormalSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    flatNormalSrvDesc.Texture2D.MipLevels = UINT(flatNormalMetadata.mipLevels);
    renderBindings_.flatNormalTextureSrvHandleCPU =
        AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 11);
    renderBindings_.flatNormalTextureSrvHandleGPU =
        AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 11);
    device->CreateShaderResourceView(
        renderBindings_.flatNormalTextureResource.Get(),
        &flatNormalSrvDesc,
        renderBindings_.flatNormalTextureSrvHandleCPU);

    const std::string circle2TexturePath =
        std::filesystem::exists("Resources/circle2.png") ? "Resources/circle2.png" : "Resources/common/neutralSurface.bmp";
    DirectX::ScratchImage circle2Images = AppRenderResources::LoadTexture(circle2TexturePath);
    const DirectX::TexMetadata& circle2Metadata = circle2Images.GetMetadata();
    renderBindings_.circle2TextureResource = AppRenderResources::CreateTextureResource(device, circle2Metadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.circle2TextureResource,
        circle2Images,
        initialUploadResources_);

    D3D12_SHADER_RESOURCE_VIEW_DESC circle2SrvDesc{};
    circle2SrvDesc.Format = circle2Metadata.format;
    circle2SrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    circle2SrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    circle2SrvDesc.Texture2D.MipLevels = UINT(circle2Metadata.mipLevels);

    renderBindings_.circle2TextureSrvHandleCPU = AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 5);
    renderBindings_.circle2TextureSrvHandleGPU = AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 5);
    device->CreateShaderResourceView(renderBindings_.circle2TextureResource.Get(), &circle2SrvDesc, renderBindings_.circle2TextureSrvHandleCPU);

    const std::string gradationLineTexturePath =
        std::filesystem::exists("Resources/gradationLine.png") ? "Resources/gradationLine.png" : circle2TexturePath;
    DirectX::ScratchImage gradationLineImages = AppRenderResources::LoadTexture(gradationLineTexturePath);
    const DirectX::TexMetadata& gradationLineMetadata = gradationLineImages.GetMetadata();
    renderBindings_.gradationLineTextureResource = AppRenderResources::CreateTextureResource(device, gradationLineMetadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.gradationLineTextureResource,
        gradationLineImages,
        initialUploadResources_);

    D3D12_SHADER_RESOURCE_VIEW_DESC gradationLineSrvDesc{};
    gradationLineSrvDesc.Format = gradationLineMetadata.format;
    gradationLineSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    gradationLineSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    gradationLineSrvDesc.Texture2D.MipLevels = UINT(gradationLineMetadata.mipLevels);

    renderBindings_.gradationLineTextureSrvHandleCPU = AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 6);
    renderBindings_.gradationLineTextureSrvHandleGPU = AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 6);
    device->CreateShaderResourceView(
        renderBindings_.gradationLineTextureResource.Get(),
        &gradationLineSrvDesc,
        renderBindings_.gradationLineTextureSrvHandleCPU);

    const std::string skyboxTexturePath = "Resources/environment/canyon_soft_256.dds";
    if (std::filesystem::exists(skyboxTexturePath)) {
        DirectX::ScratchImage skyboxImages = AppRenderResources::LoadTexture(skyboxTexturePath);
        const DirectX::TexMetadata& skyboxMetadata = skyboxImages.GetMetadata();
        if (skyboxMetadata.IsCubemap()) {
            renderBindings_.skyboxTextureResource = AppRenderResources::CreateTextureResource(device, skyboxMetadata);
            AppRenderResources::UploadTextureData(
                device,
                uploadCommandList,
                renderBindings_.skyboxTextureResource,
                skyboxImages,
                initialUploadResources_);

            D3D12_SHADER_RESOURCE_VIEW_DESC skyboxSrvDesc{};
            skyboxSrvDesc.Format = skyboxMetadata.format;
            skyboxSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            skyboxSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            skyboxSrvDesc.TextureCube.MostDetailedMip = 0;
            skyboxSrvDesc.TextureCube.MipLevels = UINT(skyboxMetadata.mipLevels);
            skyboxSrvDesc.TextureCube.ResourceMinLODClamp = 0.0f;

            renderBindings_.skyboxTextureSrvHandleCPU = AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 3);
            renderBindings_.skyboxTextureSrvHandleGPU = AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 3);
            device->CreateShaderResourceView(renderBindings_.skyboxTextureResource.Get(), &skyboxSrvDesc, renderBindings_.skyboxTextureSrvHandleCPU);
        } else {
            OutputDebugStringA("[AppSceneResources] Skybox texture exists but is not a cubemap DDS.\n");
        }
    } else {
        OutputDebugStringA("[AppSceneResources] Skybox DDS not found. Skybox pass will be skipped.\n");
    }

    const std::string animatedCubeTexturePath =
        std::filesystem::exists("Resources/AnimatedCube/AnimatedCube_BaseColor.png")
            ? "Resources/AnimatedCube/AnimatedCube_BaseColor.png"
            : "Resources/common/neutralSurface.bmp";
    DirectX::ScratchImage animatedCubeImages =
        AppRenderResources::LoadTexture(animatedCubeTexturePath);
    const DirectX::TexMetadata& animatedCubeMetadata = animatedCubeImages.GetMetadata();
    renderBindings_.animatedCubeTextureResource =
        AppRenderResources::CreateTextureResource(device, animatedCubeMetadata);
    AppRenderResources::UploadTextureData(
        device,
        uploadCommandList,
        renderBindings_.animatedCubeTextureResource,
        animatedCubeImages,
        initialUploadResources_);

    D3D12_SHADER_RESOURCE_VIEW_DESC animatedCubeSrvDesc{};
    animatedCubeSrvDesc.Format = animatedCubeMetadata.format;
    animatedCubeSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    animatedCubeSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    animatedCubeSrvDesc.Texture2D.MipLevels = UINT(animatedCubeMetadata.mipLevels);

    renderBindings_.animatedCubeTextureSrvHandleCPU =
        AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 7);
    renderBindings_.animatedCubeTextureSrvHandleGPU =
        AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 7);
    device->CreateShaderResourceView(
        renderBindings_.animatedCubeTextureResource.Get(),
        &animatedCubeSrvDesc,
        renderBindings_.animatedCubeTextureSrvHandleCPU);

    vfxTextureLibrary_.clear();
    auto registerExistingVfxTexture = [this](
        std::string name,
        std::string path,
        ComPtr<ID3D12Resource> resource,
        D3D12_CPU_DESCRIPTOR_HANDLE cpu,
        D3D12_GPU_DESCRIPTOR_HANDLE gpu,
        uint32_t descriptorIndex,
        const DirectX::TexMetadata& textureMetadata) {
        if (resource == nullptr || gpu.ptr == 0) {
            return;
        }
        vfxTextureLibrary_.push_back({
            std::move(name),
            std::move(path),
            resource,
            cpu,
            gpu,
            descriptorIndex,
            static_cast<uint32_t>(textureMetadata.width),
            static_cast<uint32_t>(textureMetadata.height)
        });
    };

    registerExistingVfxTexture(
        "default",
        "Resources/common/neutralSurface.bmp",
        renderBindings_.textureResource,
        renderBindings_.textureSrvHandleCPU,
        renderBindings_.textureSrvHandleGPU,
        1,
        metadata);
    registerExistingVfxTexture(
        "monsterBall",
        "Resources/common/neutralSurface.bmp",
        renderBindings_.textureResource2,
        renderBindings_.textureSrvHandleCPU2,
        renderBindings_.textureSrvHandleGPU2,
        2,
        metadata2);
    registerExistingVfxTexture(
        "circle2",
        circle2TexturePath,
        renderBindings_.circle2TextureResource,
        renderBindings_.circle2TextureSrvHandleCPU,
        renderBindings_.circle2TextureSrvHandleGPU,
        5,
        circle2Metadata);
    registerExistingVfxTexture(
        "gradationLine",
        gradationLineTexturePath,
        renderBindings_.gradationLineTextureResource,
        renderBindings_.gradationLineTextureSrvHandleCPU,
        renderBindings_.gradationLineTextureSrvHandleGPU,
        6,
        gradationLineMetadata);
    registerExistingVfxTexture(
        "terrainPbrBaseColorArray",
        DefaultTerrainMaterialSetPath().string(),
        renderBindings_.terrainAlbedoTextureResource,
        renderBindings_.terrainAlbedoTextureSrvHandleCPU,
        renderBindings_.terrainAlbedoTextureSrvHandleGPU,
        8,
        terrainAlbedoMetadata);
    registerExistingVfxTexture(
        "terrainPbrNormalArray",
        DefaultTerrainMaterialSetPath().string(),
        renderBindings_.terrainPbrNormalTextureResource,
        renderBindings_.terrainPbrNormalTextureSrvHandleCPU,
        renderBindings_.terrainPbrNormalTextureSrvHandleGPU,
        kTerrainPbrSrvBaseIndex,
        terrainPbrNormalMetadata);
    registerExistingVfxTexture(
        "terrainPbrOrmArray",
        DefaultTerrainMaterialSetPath().string(),
        renderBindings_.terrainPbrOrmTextureResource,
        renderBindings_.terrainPbrOrmTextureSrvHandleCPU,
        renderBindings_.terrainPbrOrmTextureSrvHandleGPU,
        kTerrainPbrSrvBaseIndex + 1u,
        terrainPbrOrmMetadata);
    registerExistingVfxTexture(
        "terrainPbrHeightArray",
        DefaultTerrainMaterialSetPath().string(),
        renderBindings_.terrainPbrHeightTextureResource,
        renderBindings_.terrainPbrHeightTextureSrvHandleCPU,
        renderBindings_.terrainPbrHeightTextureSrvHandleGPU,
        kTerrainPbrSrvBaseIndex + 2u,
        terrainPbrHeightMetadata);
    registerExistingVfxTexture(
        "terrainDetailCache",
        "generated://terrain-detail-cache",
        renderBindings_.terrainDetailCacheTextureResource,
        renderBindings_.terrainDetailCacheTextureSrvHandleCPU,
        renderBindings_.terrainDetailCacheTextureSrvHandleGPU,
        9,
        terrainDetailCacheMetadata);
    registerExistingVfxTexture(
        "terrainDetailNormalMap",
        terrainDetailNormalMapSourcePath,
        renderBindings_.terrainDetailNormalMapTextureResource,
        renderBindings_.terrainDetailNormalMapTextureSrvHandleCPU,
        renderBindings_.terrainDetailNormalMapTextureSrvHandleGPU,
        10,
        terrainDetailNormalMapMetadata);
    registerExistingVfxTexture(
        "flatNormal",
        "generated://flat-normal",
        renderBindings_.flatNormalTextureResource,
        renderBindings_.flatNormalTextureSrvHandleCPU,
        renderBindings_.flatNormalTextureSrvHandleGPU,
        11,
        flatNormalMetadata);

    struct VfxTextureLoadSpec {
        const char* name;
        const char* path;
    };
    constexpr uint32_t kVfxTextureDescriptorBaseIndex = 128;
    const VfxTextureLoadSpec vfxTextureLoadSpecs[] = {
        {"streakNoise", "Resources/streakNoise.png"}, {"circle", "Resources/circle.png"}, {"beamRamp_lightning", "Resources/beamRamp_lightning.png"}, {"uvChecker", "Resources/uvChecker.png"}, {"fence", "Resources/fence/fence.png"}, {"iceShard", "Resources/iceShard.png"}, {"courseOrganicRock", "Resources/course_meshes/materials/organic_rock_albedo.bmp"}, {"elitePursuerPalette", "Resources/enemies/ElitePursuers/ElitePursuers.bmp"}, {"veilInterceptorPalette", "Resources/enemies/VeilInterceptor/VeilPalette.bmp"}, {"carrierHullSurface", "Resources/enemies/MothershipBlockout/CarrierHullSurface.bmp"}, {"courseBlockoutSteel", "Resources/course_meshes/CourseBlockoutBridge/CourseBlockoutBridge.bmp"}, {"courseRibRock", "Resources/course_meshes/materials/rib_rock_albedo.bmp"}, {"courseRootRock", "Resources/course_meshes/materials/root_rock_albedo.bmp"}, {"siegeTurret", "Resources/enemies/SiegeTurret/SiegeTurret.bmp"}, {"ridgeBatteryBase", "Resources/enemies/RidgeBatteryBase/RidgeBatteryBase.bmp"}, {"carrierGatling", "Resources/enemies/GatlingTurretHead/GatlingTurretHead.bmp"}, {"carrierHeavy", "Resources/enemies/CarrierHeavyTurretHead/CarrierHeavyTurretHead.bmp"}, {"courseVistaRock", "Resources/course_meshes/materials/vista_rock_albedo.bmp"}, {"titleSandstone", "Resources/course_meshes/TitleLandscape/title_sandstone.bmp"}, {"titleCaveRock", "Resources/terrain/Rocks016_1K-JPG/Rocks016.png"},
    };

    for (uint32_t index = 0; index < _countof(vfxTextureLoadSpecs); ++index) {
        const VfxTextureLoadSpec& spec = vfxTextureLoadSpecs[index];
        if (!std::filesystem::exists(spec.path)) {
            continue;
        }

        DirectX::ScratchImage vfxTextureImages = AppRenderResources::LoadTexture(spec.path);
        const DirectX::TexMetadata& vfxTextureMetadata = vfxTextureImages.GetMetadata();
        ComPtr<ID3D12Resource> vfxTextureResource =
            AppRenderResources::CreateTextureResource(device, vfxTextureMetadata);
        AppRenderResources::UploadTextureData(
            device,
            uploadCommandList,
            vfxTextureResource,
            vfxTextureImages,
            initialUploadResources_);

        D3D12_SHADER_RESOURCE_VIEW_DESC vfxTextureSrvDesc{};
        vfxTextureSrvDesc.Format = vfxTextureMetadata.format;
        vfxTextureSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        vfxTextureSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        vfxTextureSrvDesc.Texture2D.MipLevels = UINT(vfxTextureMetadata.mipLevels);

        const uint32_t descriptorIndex = kVfxTextureDescriptorBaseIndex + index;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu =
            AppRenderResources::GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, descriptorIndex);
        D3D12_GPU_DESCRIPTOR_HANDLE gpu =
            AppRenderResources::GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, descriptorIndex);
        device->CreateShaderResourceView(vfxTextureResource.Get(), &vfxTextureSrvDesc, cpu);

        vfxTextureLibrary_.push_back({
            spec.name,
            spec.path,
            vfxTextureResource,
            cpu,
            gpu,
            descriptorIndex,
            static_cast<uint32_t>(vfxTextureMetadata.width),
            static_cast<uint32_t>(vfxTextureMetadata.height)
        });
    }

    uint32_t nextMaterialTextureDescriptorIndex =
        kMaterialTextureSrvBaseIndex;
    auto findTextureByPath = [&](const std::string& path)
        -> const AppManagedTextureResource* {
        const std::string key = NormalizeResourcePathKey(path);
        if (key.empty()) {
            return nullptr;
        }
        for (const AppManagedTextureResource& texture : vfxTextureLibrary_) {
            if (NormalizeResourcePathKey(texture.path) == key) {
                return &texture;
            }
        }
        return nullptr;
    };
    auto resolveMaterialTexture = [&](
        const std::string& path,
        D3D12_GPU_DESCRIPTOR_HANDLE fallback,
        bool& usedFallback) {
        usedFallback = true;
        if (path.empty()) {
            return fallback;
        }
        if (const AppManagedTextureResource* existing = findTextureByPath(path)) {
            usedFallback = false;
            return existing->gpu;
        }
        if (!std::filesystem::exists(path) ||
            nextMaterialTextureDescriptorIndex >=
                kMaterialTextureSrvBaseIndex + kMaterialTextureSrvCount) {
            return fallback;
        }

        DirectX::ScratchImage images = AppRenderResources::LoadTexture(path);
        const DirectX::TexMetadata& metadata = images.GetMetadata();
        ComPtr<ID3D12Resource> resource =
            AppRenderResources::CreateTextureResource(device, metadata);
        AppRenderResources::UploadTextureData(
            device,
            uploadCommandList,
            resource,
            images,
            initialUploadResources_);

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDescription{};
        srvDescription.Format = metadata.format;
        srvDescription.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDescription.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDescription.Texture2D.MipLevels = UINT(metadata.mipLevels);
        const uint32_t descriptorIndex = nextMaterialTextureDescriptorIndex++;
        const D3D12_CPU_DESCRIPTOR_HANDLE cpu =
            AppRenderResources::GetCPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                descriptorIndex);
        const D3D12_GPU_DESCRIPTOR_HANDLE gpu =
            AppRenderResources::GetGPUDescriptorHandle(
                srvDescriptorHeap,
                descriptorSizeSRV,
                descriptorIndex);
        device->CreateShaderResourceView(resource.Get(), &srvDescription, cpu);
        vfxTextureLibrary_.push_back({
            "material_texture_" + std::to_string(descriptorIndex),
            path,
            resource,
            cpu,
            gpu,
            descriptorIndex,
            static_cast<uint32_t>(metadata.width),
            static_cast<uint32_t>(metadata.height),
        });
        usedFallback = false;
        return gpu;
    };
    auto buildGpuMaterials = [&](
        ge3::ModelData& sourceModel,
        D3D12_GPU_DESCRIPTOR_HANDLE fallbackAlbedo) {
        ge3::EnsureModelDataMaterialLayout(sourceModel);
        std::vector<AppGpuMaterialResource> result;
        result.reserve(sourceModel.materials.size());
        for (const ge3::MaterialData& sourceMaterial : sourceModel.materials) {
            AppGpuMaterialResource gpuMaterial;
            gpuMaterial.source = sourceMaterial;
            gpuMaterial.constantBuffer = ge3::graphics::CreateBufferResource(device, sizeof(ge3::Material));
            gpuMaterial.constantBuffer->Map(
                0,
                nullptr,
                reinterpret_cast<void**>(&gpuMaterial.mappedConstants));
            *gpuMaterial.mappedConstants = *renderBindings_.materialData;
            gpuMaterial.mappedConstants->color = {
                renderBindings_.materialData->color.x * sourceMaterial.baseColorFactor.x,
                renderBindings_.materialData->color.y * sourceMaterial.baseColorFactor.y,
                renderBindings_.materialData->color.z * sourceMaterial.baseColorFactor.z,
                renderBindings_.materialData->color.w * sourceMaterial.baseColorFactor.w,
            };
            gpuMaterial.albedoTextureGpu = resolveMaterialTexture(
                sourceMaterial.textureFilePath,
                fallbackAlbedo,
                gpuMaterial.albedoFallback);
            gpuMaterial.normalTextureGpu = resolveMaterialTexture(
                sourceMaterial.normalTextureFilePath,
                renderBindings_.flatNormalTextureSrvHandleGPU,
                gpuMaterial.normalFallback);
            result.push_back(std::move(gpuMaterial));
        }
        return result;
    };

    // =========================================================
    // Sphere mesh
    // =========================================================
    {
        const uint32_t sphereStacks = 32;
        const uint32_t sphereSlices = 64;
        std::vector<SphereVertex> sphereVerts =
            BuildSphereVertices(sphereStacks, sphereSlices);

        renderBindings_.sphere.vertexCount = (UINT)sphereVerts.size();
        renderBindings_.sphere.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(SphereVertex) * renderBindings_.sphere.vertexCount);

        SphereVertex* mappedVB = nullptr;
        renderBindings_.sphere.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, sphereVerts.data(), sizeof(SphereVertex) * renderBindings_.sphere.vertexCount);

        renderBindings_.sphere.vbv.BufferLocation = renderBindings_.sphere.vertexResource->GetGPUVirtualAddress();
        renderBindings_.sphere.vbv.SizeInBytes = (UINT)(sizeof(SphereVertex) * renderBindings_.sphere.vertexCount);
        renderBindings_.sphere.vbv.StrideInBytes = sizeof(SphereVertex);

        renderBindings_.sphere.cbvResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        renderBindings_.sphere.cbvResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.sphere.mappedCBV));
        renderBindings_.sphere.mappedCBV->wvp = ge3::MakeIdentity4x4();
        renderBindings_.sphere.mappedCBV->world = ge3::MakeIdentity4x4();
        renderBindings_.sphere.mappedCBV->worldInverseTranspose = ge3::MakeIdentity4x4();
    }

    // =========================================================
    // Skybox mesh
    // =========================================================
    {
        const std::vector<SkyboxVertex> skyboxVerts = BuildSkyboxVertices();
        renderBindings_.skybox.vertexCount = UINT(skyboxVerts.size());
        renderBindings_.skybox.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(SkyboxVertex) * renderBindings_.skybox.vertexCount);

        SkyboxVertex* mappedVB = nullptr;
        renderBindings_.skybox.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, skyboxVerts.data(), sizeof(SkyboxVertex) * renderBindings_.skybox.vertexCount);

        renderBindings_.skybox.vbv.BufferLocation = renderBindings_.skybox.vertexResource->GetGPUVirtualAddress();
        renderBindings_.skybox.vbv.SizeInBytes = UINT(sizeof(SkyboxVertex) * renderBindings_.skybox.vertexCount);
        renderBindings_.skybox.vbv.StrideInBytes = sizeof(SkyboxVertex);

        renderBindings_.skybox.cbvResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        renderBindings_.skybox.cbvResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.skybox.mappedCBV));
        renderBindings_.skybox.mappedCBV->wvp = ge3::MakeIdentity4x4();
        renderBindings_.skybox.mappedCBV->world = ge3::MakeIdentity4x4();
        renderBindings_.skybox.mappedCBV->worldInverseTranspose = ge3::MakeIdentity4x4();
    }

    // =========================================================
    // VFX Ring mesh
    // =========================================================
    {
        const std::vector<RingVertex> ringVerts = BuildRingVertices(128);
        renderBindings_.ring.vertexCount = UINT(ringVerts.size());
        renderBindings_.ring.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(RingVertex) * renderBindings_.ring.vertexCount);

        RingVertex* mappedVB = nullptr;
        renderBindings_.ring.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, ringVerts.data(), sizeof(RingVertex) * renderBindings_.ring.vertexCount);

        renderBindings_.ring.vbv.BufferLocation = renderBindings_.ring.vertexResource->GetGPUVirtualAddress();
        renderBindings_.ring.vbv.SizeInBytes = UINT(sizeof(RingVertex) * renderBindings_.ring.vertexCount);
        renderBindings_.ring.vbv.StrideInBytes = sizeof(RingVertex);
    }

    // =========================================================
    // VFX Cylinder mesh
    // =========================================================
    {
        const std::vector<CylinderVertex> cylinderVerts = BuildCylinderVertices(128);
        renderBindings_.cylinder.vertexCount = UINT(cylinderVerts.size());
        renderBindings_.cylinder.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(CylinderVertex) * renderBindings_.cylinder.vertexCount);

        CylinderVertex* mappedVB = nullptr;
        renderBindings_.cylinder.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, cylinderVerts.data(), sizeof(CylinderVertex) * renderBindings_.cylinder.vertexCount);

        renderBindings_.cylinder.vbv.BufferLocation = renderBindings_.cylinder.vertexResource->GetGPUVirtualAddress();
        renderBindings_.cylinder.vbv.SizeInBytes = UINT(sizeof(CylinderVertex) * renderBindings_.cylinder.vertexCount);
        renderBindings_.cylinder.vbv.StrideInBytes = sizeof(CylinderVertex);
    }

    // =========================================================
    // VFX Spear mesh
    // =========================================================
    {
        const std::vector<SpearVertex> spearVerts = BuildSpearVertices();
        renderBindings_.spear.vertexCount = UINT(spearVerts.size());
        renderBindings_.spear.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(SpearVertex) * renderBindings_.spear.vertexCount);

        SpearVertex* mappedVB = nullptr;
        renderBindings_.spear.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, spearVerts.data(), sizeof(SpearVertex) * renderBindings_.spear.vertexCount);

        renderBindings_.spear.vbv.BufferLocation = renderBindings_.spear.vertexResource->GetGPUVirtualAddress();
        renderBindings_.spear.vbv.SizeInBytes = UINT(sizeof(SpearVertex) * renderBindings_.spear.vertexCount);
        renderBindings_.spear.vbv.StrideInBytes = sizeof(SpearVertex);
    }

    // =========================================================
    // VFX Orbit ribbon mesh
    // =========================================================
    {
        const std::vector<OrbitRibbonVertex> orbitRibbonVerts = BuildOrbitRibbonVertices();
        renderBindings_.orbitRibbon.vertexCount = UINT(orbitRibbonVerts.size());
        renderBindings_.orbitRibbon.vertexResource =
            ge3::graphics::CreateBufferResource(device, sizeof(OrbitRibbonVertex) * renderBindings_.orbitRibbon.vertexCount);

        OrbitRibbonVertex* mappedVB = nullptr;
        renderBindings_.orbitRibbon.vertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&mappedVB));
        memcpy(mappedVB, orbitRibbonVerts.data(), sizeof(OrbitRibbonVertex) * renderBindings_.orbitRibbon.vertexCount);

        renderBindings_.orbitRibbon.vbv.BufferLocation = renderBindings_.orbitRibbon.vertexResource->GetGPUVirtualAddress();
        renderBindings_.orbitRibbon.vbv.SizeInBytes = UINT(sizeof(OrbitRibbonVertex) * renderBindings_.orbitRibbon.vertexCount);
        renderBindings_.orbitRibbon.vbv.StrideInBytes = sizeof(OrbitRibbonVertex);
    }

    // =========================================================
    // Assimp model mesh
    // =========================================================
    modelData_ = LoadModelWithAssimp("Resources/ball", "ball.obj");
    assert(!modelData_.vertices.empty());
    assert(!modelData_.indices.empty());
    renderBindings_.modelMesh = CreateGpuMeshResource(
        device,
        uploadCommandList,
        modelData_,
        initialUploadResources_);

    // =========================================================
    // AnimatedCube model and animation
    // =========================================================
    if (std::filesystem::is_regular_file("Resources/AnimatedCube/AnimatedCube.gltf")) {
        animatedCubeData_ = LoadModelWithAssimp("Resources/AnimatedCube", "AnimatedCube.gltf");
        animatedCubeAnimation_ = LoadAnimationFile("Resources/AnimatedCube", "AnimatedCube.gltf");
    }
    if (!animatedCubeData_.vertices.empty() && !animatedCubeData_.indices.empty()) {
        renderBindings_.animatedCubeMesh = CreateGpuMeshResource(
            device,
            uploadCommandList,
            animatedCubeData_,
            initialUploadResources_);

        renderBindings_.animatedCubeTransformResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        renderBindings_.animatedCubeTransformResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.animatedCubeTransformData));
        renderBindings_.animatedCubeTransformData->wvp = ge3::MakeIdentity4x4();
        renderBindings_.animatedCubeTransformData->world = ge3::MakeIdentity4x4();
        renderBindings_.animatedCubeTransformData->worldInverseTranspose = ge3::MakeIdentity4x4();

    } else {
        OutputDebugStringA("[AppSceneResources] AnimatedCube model has no indexed mesh data.\n");
    }

    // =========================================================
    // Managed VFX model library and object instances
    // =========================================================
    vfxModelLibrary_.clear();
    if (renderBindings_.modelMesh.indexCount > 0) {
        vfxModelLibrary_.push_back({
            "ball",
            "Resources/ball",
            "ball.obj",
            modelData_,
            renderBindings_.modelMesh,
            renderBindings_.textureSrvHandleGPU2,
            true,
        });
    }
    if (renderBindings_.animatedCubeMesh.indexCount > 0) {
        vfxModelLibrary_.push_back({
            "animated_cube",
            "Resources/AnimatedCube",
            "AnimatedCube.gltf",
            animatedCubeData_,
            renderBindings_.animatedCubeMesh,
            renderBindings_.animatedCubeTextureSrvHandleGPU,
            renderBindings_.animatedCubeTextureSrvHandleGPU.ptr != 0,
        });
    }
    auto findManagedTextureGpu = [&](const char* textureName) {
        for (const AppManagedTextureResource& texture : vfxTextureLibrary_) {
            if (texture.name == textureName && texture.gpu.ptr != 0) {
                return texture.gpu;
            }
        }
        return renderBindings_.terrainAlbedoTextureSrvHandleGPU.ptr != 0 ? renderBindings_.terrainAlbedoTextureSrvHandleGPU : renderBindings_.textureSrvHandleGPU2;
    };
    sceneryCollisionMeshes_.Clear();
    auto registerCourseMesh = [&](const char* name, const char* directory, const char* filename, const char* textureName) {
        if (!std::filesystem::is_regular_file(std::filesystem::path(directory) / filename)) {
            return;
        }
        ge3::ModelData courseMeshData = LoadModelWithAssimp(directory, filename);
        if (courseMeshData.vertices.empty() || courseMeshData.indices.empty()) {
            OutputDebugStringA(("[AppSceneResources] Course mesh has no indexed data: " + std::string(name) + "\n").c_str());
            return;
        }

        const bool titleSolid = std::string_view(name) == "title_tunnel" || std::string_view(name) == "title_ground" ||
            std::string_view(name) == "title_cliff" || std::string_view(name) == "title_boulder" ||
            std::string_view(name) == "title_stake" || std::string_view(name) == "title_sand_clod";
        if (titleSolid && (!ValidateModelGeometryOrientation(courseMeshData) ||
            !AuditModelClosedSurface(courseMeshData).IsValid())) {
            OutputDebugStringA(("[TitleLandscape] Rejected broken imported solid: " + std::string(name) + "\n").c_str());
            return;
        }

        GpuMeshResource courseMesh = CreateGpuMeshResource(
            device,
            uploadCommandList,
            courseMeshData,
            initialUploadResources_);
        if (courseMesh.indexCount == 0) {
            OutputDebugStringA(("[AppSceneResources] Course mesh GPU upload failed: " + std::string(name) + "\n").c_str());
            return;
        }

        vfxModelLibrary_.push_back({
            name,
            directory,
            filename,
            std::move(courseMeshData),
            courseMesh,
            findManagedTextureGpu(textureName),
            findManagedTextureGpu(textureName).ptr != 0,
        });
        if (RailSceneryImpact::IsStone(name) || std::string_view(name) == RailCavernLightning::kMesh ||
            std::string_view(name) == "combat_sniper_hull" ||
            std::string_view(name) == "combat_interceptor_hull") {
            SceneryCollisionMesh(vfxModelLibrary_.back().model);
        }
    };
    registerCourseMesh("organic_arch_large", "Resources/course_meshes/OrganicArchLarge", "OrganicArchLarge.obj", "courseOrganicRock");
    registerCourseMesh("crystal_cavern_cluster", "Resources/course_meshes/CrystalCavernCluster", "CrystalCavernCluster.obj", "default");
    registerCourseMesh("crystal_cavern_landmark", "Resources/course_meshes/CrystalCavernLandmark", "CrystalCavernLandmark.obj", "default");
    registerCourseMesh("route_barricade_panel", "Resources/course_meshes/RouteBarricadePanel", "RouteBarricadePanel.obj", "animatedCube");
    registerCourseMesh("route_barricade_post", "Resources/course_meshes/RouteBarricadePanel", "RouteBarricadePost.obj", "animatedCube");
    registerCourseMesh("route_barricade_lamp", "Resources/course_meshes/RouteBarricadePanel", "RouteBarricadeLamp.obj", "animatedCube");
    registerCourseMesh("course_blockout_bridge", "Resources/course_meshes/CourseBlockoutBridge", "CourseBlockoutBridge.obj", "courseBlockoutSteel");
    registerCourseMesh("bridge_escape_clamp", "Resources/enemies/ElitePursuers", "BridgeEscapeClamp.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_ramp", "Resources/enemies/ElitePursuers", "BridgeEscapeRamp.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_debris", "Resources/enemies/ElitePursuers", "BridgeEscapeDebris.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_span", "Resources/enemies/ElitePursuers", "BridgeEscapeSpan.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_torn_joint", "Resources/enemies/ElitePursuers", "BridgeEscapeTornJoint.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_leaf", "Resources/enemies/ElitePursuers", "BridgeEscapeLeaf.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_link", "Resources/enemies/ElitePursuers", "BridgeEscapeLink.obj", "elitePursuerPalette");
    registerCourseMesh("bridge_escape_pylon", "Resources/enemies/ElitePursuers", "BridgeEscapePylon.obj", "elitePursuerPalette");
    registerCourseMesh("rear_boost_panel", "Resources/enemies/ElitePursuers", "RearBoostPanel.obj", "elitePursuerPalette");
    registerCourseMesh("rear_fang", "Resources/enemies/ElitePursuers", "Fang.obj", "elitePursuerPalette");
    registerCourseMesh("rear_fang_exposed", "Resources/enemies/ElitePursuers", "FangExposed.obj", "elitePursuerPalette");
    registerCourseMesh("rear_fang_damaged", "Resources/enemies/ElitePursuers", "FangDamaged.obj", "elitePursuerPalette");
    for(const auto& part:RailFangModel::kParts)
        registerCourseMesh(part.id,RailFangModel::kDirectory,part.file,"elitePursuerPalette");
    registerCourseMesh("fang_body_exposed",RailFangModel::kDirectory,"FangBodyExposed.obj","elitePursuerPalette");
    registerCourseMesh("fang_body_damaged",RailFangModel::kDirectory,"FangBodyDamaged.obj","elitePursuerPalette");
    for(const auto& variant:std::array<std::pair<const char*,const char*>,6>{{
        {"fang_fire_hull","FangFireHull.obj"},{"fang_fire_hull_exposed","FangFireHullExposed.obj"}, {"fang_fire_hull_damaged","FangFireHullDamaged.obj"},{"fang_fire_barrels","FangFireBarrels.obj"}, {"fang_fire_barrels_exposed","FangFireBarrelsExposed.obj"},{"fang_fire_barrels_damaged","FangFireBarrelsDamaged.obj"}}})
        registerCourseMesh(variant.first,"Resources/enemies/ElitePursuers",variant.second,"elitePursuerPalette");
    registerCourseMesh("rear_veil", RailVeilModel::kDirectory, "VeilAssembled.obj", "veilInterceptorPalette");
    for(const auto& part:RailVeilModel::kParts)
        registerCourseMesh(part.id,RailVeilModel::kDirectory,part.file,"veilInterceptorPalette");
    registerCourseMesh("veil_boost_panel",RailVeilModel::kDirectory,"VeilBoostPanel.obj","veilInterceptorPalette");
    registerCourseMesh("rear_veil_exposed", "Resources/enemies/ElitePursuers", "VeilExposed.obj", "elitePursuerPalette");
    registerCourseMesh("rear_veil_damaged", "Resources/enemies/ElitePursuers", "VeilDamaged.obj", "elitePursuerPalette");
    registerCourseMesh("rail_speed_marker", "Resources/course_meshes/RailSpeedMarker", "RailSpeedMarker.obj", "courseBlockoutSteel");
    registerCourseMesh("rib_tunnel_wall", "Resources/course_meshes/RibTunnelWall", "RibTunnelWall.obj", "courseRibRock");
    registerCourseMesh("siege_turret_base", "Resources/enemies/SiegeTurretBase", "SiegeTurretBase.obj", "siegeTurret");
    registerCourseMesh("ridge_battery_base", "Resources/enemies/RidgeBatteryBase", "RidgeBatteryBase.obj", "ridgeBatteryBase");
    registerCourseMesh("siege_turret_head", "Resources/enemies/SiegeTurretHead", "SiegeTurretHead.obj", "siegeTurret");
    registerCourseMesh("siege_turret_barrel", "Resources/enemies/SiegeTurretBarrel", "SiegeTurretBarrel.obj", "siegeTurret");
    registerCourseMesh("siege_turret_single_barrel", "Resources/enemies/SiegeTurretSingleBarrel", "SiegeTurretSingleBarrel.obj", "siegeTurret");
    registerCourseMesh("siege_turret", "Resources/enemies/SiegeTurret", "SiegeTurret.obj", "siegeTurret");
    registerCourseMesh("gatling_turret_base", "Resources/enemies/GatlingTurretBase", "GatlingTurretBase.obj", "carrierGatling");
    registerCourseMesh("gatling_turret_head", "Resources/enemies/GatlingTurretHead", "GatlingTurretHead.obj", "carrierGatling");
    registerCourseMesh("gatling_turret_rotor", "Resources/enemies/GatlingTurretRotor", "GatlingTurretRotor.obj", "carrierGatling");
    registerCourseMesh("carrier_heavy_turret_base", "Resources/enemies/CarrierHeavyTurretBase", "CarrierHeavyTurretBase.obj", "carrierHeavy");
    registerCourseMesh("carrier_heavy_turret_head", "Resources/enemies/CarrierHeavyTurretHead", "CarrierHeavyTurretHead.obj", "carrierHeavy");
    registerCourseMesh("carrier_heavy_turret_barrel", "Resources/enemies/CarrierHeavyTurretBarrel", "CarrierHeavyTurretBarrel.obj", "carrierHeavy");
    registerCourseMesh("carrier_heavy_turret_vent", "Resources/enemies/CarrierHeavyTurretVent", "CarrierHeavyTurretVent.obj", "carrierHeavy");
    registerCourseMesh("carrier_heavy_turret_shutter", "Resources/enemies/CarrierHeavyTurretShutter", "CarrierHeavyTurretShutter.obj", "carrierHeavy");
    registerCourseMesh("combat_turret_base", "Resources/enemies/CombatTurretBase", "CombatTurretBase.obj", "default");
    registerCourseMesh("combat_turret_head", "Resources/enemies/CombatTurretHead", "CombatTurretHead.obj", "default");
    registerCourseMesh("carrier_hull", "Resources/enemies/MothershipBlockout", "MothershipHull.obj", "carrierHullSurface");
    registerCourseMesh("mothership_core", "Resources/enemies/MothershipBlockout", "MothershipReactor.obj", "default");
    registerCourseMesh("carrier_box", "Resources/enemies/MothershipBlockout", "MothershipBox.obj", "default");
    registerCourseMesh("twin_shield_hull", "Resources/enemies/TwinShieldDrone", "TwinShieldHull.obj", "default");
    registerCourseMesh("twin_shield_panel", "Resources/enemies/TwinShieldDrone", "TwinShieldPanel.obj", "default");
    registerCourseMesh("twin_shield_core", "Resources/enemies/TwinShieldDrone", "TwinShieldCore.obj", "default");
    registerCourseMesh("energy_shield_emitter", "Resources/course_meshes/EnergyShieldEmitter", "EnergyShieldEmitter.obj", "default");
    registerCourseMesh("root_spire_column", "Resources/course_meshes/RootSpireColumn", "RootSpireColumn.obj", "courseRootRock");
    registerCourseMesh("needles_rockfall", "Resources/course_meshes/NeedlesRockfall", "NeedlesRockfall.obj", "courseOrganicRock");
    registerCourseMesh("canyon_mesa", "Resources/course_meshes/CanyonMesa", "CanyonMesa.obj", "courseRootRock");
    registerCourseMesh("title_ground", "Resources/course_meshes/TitleLandscape", "TitleGround.obj", "titleCaveRock");
    registerCourseMesh("title_cliff", "Resources/course_meshes/TitleLandscape", "TitleCliff.obj", "titleCaveRock");
    registerCourseMesh("title_boulder", "Resources/course_meshes/TitleLandscape", "TitleBoulder.obj", "titleCaveRock");
    registerCourseMesh("rear_boulder", "Resources/course_meshes/TitleLandscape", "TitleBoulder.obj", "titleSandstone");
    registerCourseMesh("side_rock", "Resources/course_meshes/SideRock", "SideRock.obj", "default");
    registerCourseMesh("side_rock_0", "Resources/course_meshes/SideRock", "SideRockFragment0.obj", "default");
    registerCourseMesh("side_rock_1", "Resources/course_meshes/SideRock", "SideRockFragment1.obj", "default");
    registerCourseMesh("side_rock_2", "Resources/course_meshes/SideRock", "SideRockFragment2.obj", "default");
    registerCourseMesh("side_rock_3", "Resources/course_meshes/SideRock", "SideRockFragment3.obj", "default");
    registerCourseMesh("side_rock_4", "Resources/course_meshes/SideRock", "SideRockFragment4.obj", "default");
    registerCourseMesh("side_rock_5", "Resources/course_meshes/SideRock", "SideRockFragment5.obj", "default");
    registerCourseMesh("side_rock_6", "Resources/course_meshes/SideRock", "SideRockFragment6.obj", "default");
    registerCourseMesh("side_rock_7", "Resources/course_meshes/SideRock", "SideRockFragment7.obj", "default");

    registerCourseMesh("title_sand_clod", "Resources/course_meshes/TitleLandscape", "TitleSandClod.obj", "titleCaveRock");
    registerCourseMesh("title_stake", "Resources/course_meshes/TitleLandscape", "TitleStake.obj", "default");
    registerCourseMesh("title_tunnel", "Resources/course_meshes/TitleLandscape", "TitleTunnel.obj", "titleCaveRock");
    registerCourseMesh("curved_canyon_wall", "Resources/course_meshes/CurvedCanyonWall", "CurvedCanyonWall.obj", "courseOrganicRock");
    registerCourseMesh("vista_hole_wall", "Resources/course_meshes/VistaHoleWall", "VistaHoleWall.obj", "courseVistaRock");
    registerCourseMesh("spire_broken_bridge_arc", "Resources/course_meshes/SpireBrokenBridgeArc", "SpireBrokenBridgeArc.obj", "courseRootRock");
    registerCourseMesh(
        "combat_assault_hull",
        "Resources/enemies/CombatAssault",
        "CombatAssaultHull.obj",
        "default");
    registerCourseMesh(
        "combat_assault_pod",
        "Resources/enemies/CombatAssault",
        "CombatAssaultPod.obj",
        "default");
    registerCourseMesh(
        "combat_assault_core",
        "Resources/enemies/CombatAssault",
        "CombatAssaultCore.obj",
        "default");
    registerCourseMesh(
        "combat_sniper_hull",
        "Resources/enemies/CombatSniper",
        "CombatSniperHull.obj",
        "default");
    registerCourseMesh(RailCavernLightning::kMesh, "Resources/enemies/CavernLightning", "CavernLightningHull.obj", "default");
    registerCourseMesh(
        "combat_interceptor_hull",
        "Resources/enemies/CombatInterceptor",
        "CombatInterceptorHull.obj",
        "default");
    registerCourseMesh(
        "combat_interceptor_wreck",
        "Resources/enemies/CombatInterceptor",
        "CombatInterceptorWreck.obj",
        "default");
    registerCourseMesh(
        "combat_shard_gate",
        "Resources/course_meshes/CombatShardGate",
        "CombatShardGate.obj",
        "courseRootRock");
    registerCourseMesh(
        "rail_hazard_block",
        "Resources/course_meshes/RailHazardBlock",
        "RailHazardBlock.obj",
        "courseRootRock");
    registerCourseMesh(
        "rail_hazard_solid",
        "Resources/course_meshes/RailHazardSolid",
        "RailHazardSolid.obj",
        "courseRootRock");
    registerCourseMesh("route_arch_roots","Resources/course_meshes/RouteNaturalArch",
        "RouteArchRoots.obj","courseRootRock");
    registerCourseMesh("route_arch_shoulder","Resources/course_meshes/RouteNaturalArch",
        "RouteArchShoulder.obj","courseRootRock");
    registerCourseMesh("route_shelf_root","Resources/course_meshes/RouteNaturalArch",
        "RouteShelfRoot.obj","courseRootRock");
    registerCourseMesh("route_shelf_tip","Resources/course_meshes/RouteNaturalArch",
        "RouteShelfTip.obj","courseRootRock");
    registerCourseMesh(
        "combat_turret",
        "Resources/enemies/CombatTurret",
        "CombatTurret.obj",
        "courseRootRock");
    registerCourseMesh(
        "combat_lane_rib",
        "Resources/course_meshes/CombatLaneRib",
        "CombatLaneRib.obj",
        "courseRibRock");
    registerCourseMesh(
        "multi_material_demo",
        "Resources/tests/MultiMaterial",
        "MultiMaterial.obj",
        "default");
    registerCourseMesh("rib_tunnel_inner", "Resources/course_meshes/RibTunnelInner", "RibTunnelInner.obj", "courseRibRock");

    railVehicleModelIndex_ = UINT32_MAX;
    ge3::ModelData railVehicleData = BuildRailVehicleModelDataForSubmission();
    GpuMeshResource railVehicleMesh = CreateGpuMeshResource(
        device,
        uploadCommandList,
        railVehicleData,
        initialUploadResources_);
    const D3D12_GPU_DESCRIPTOR_HANDLE railVehicleTexture =
        findManagedTextureGpu("default");
    if (railVehicleMesh.indexCount > 0 && railVehicleTexture.ptr != 0) {
        railVehicleModelIndex_ = static_cast<uint32_t>(vfxModelLibrary_.size());
        vfxModelLibrary_.push_back({
            "rail_vehicle.mine_cart",
            "<procedural>",
            "rail_vehicle.mine_cart",
            std::move(railVehicleData),
            railVehicleMesh,
            railVehicleTexture,
            true,
        });
    } else {
        OutputDebugStringA("[AppSceneResources] Rail vehicle resource creation failed.\n");
    }

    const auto registerProceduralModel = [&] (
        const char* name, ge3::ModelData modelData) {
        GpuMeshResource mesh = CreateGpuMeshResource(
            device, uploadCommandList, modelData, initialUploadResources_);
        const D3D12_GPU_DESCRIPTOR_HANDLE texture = findManagedTextureGpu("default");
        if (mesh.indexCount == 0 || texture.ptr == 0) {
            OutputDebugStringA(("[AppSceneResources] Procedural model failed: " +
                std::string(name) + "\n").c_str());
            return;
        }
        vfxModelLibrary_.push_back({
            name, "<procedural>", name, std::move(modelData), mesh, texture, true});
    };
    registerProceduralModel("rail_vehicle.occupant",BuildRailVehicleOccupantModelData());
    registerProceduralModel(RailVehicleBreakaway::kDamagedMesh,BuildRailVehicleBreakawayModelData(false));
    registerProceduralModel(RailVehicleBreakaway::kPanelMesh,BuildRailVehicleBreakawayModelData(true));
    for(size_t i=0;i<RailVehicleBreakaway::kFractureParts.size();++i)
        registerProceduralModel(RailVehicleBreakaway::kFractureParts[i].mesh,BuildRailVehicleFractureModelData(i));
    registerProceduralModel(
        "course_rail.track_unit", BuildCourseRailTrackUnitModelData());
    registerProceduralModel("crystal_ravine_track_span", BuildRavineTrackSpanModelData());
    registerProceduralModel(
        "course_startup.rear_floor", BuildRailStartupRearFloorModelData());
    registerProceduralModel(
        "course_rail.wheel_proxy", BuildCourseRailWheelProxyModelData());

    trainingSwordModelIndex_ = UINT32_MAX;
    ge3::ModelData trainingSwordData = BuildTrainingSwordModelDataForSubmission();
    GpuMeshResource trainingSwordMesh = CreateGpuMeshResource(
        device,
        uploadCommandList,
        trainingSwordData,
        initialUploadResources_);
    const D3D12_GPU_DESCRIPTOR_HANDLE trainingSwordTexture =
        findManagedTextureGpu("default");
    if (trainingSwordMesh.indexCount > 0 && trainingSwordTexture.ptr != 0) {
        trainingSwordModelIndex_ = static_cast<uint32_t>(vfxModelLibrary_.size());
        vfxModelLibrary_.push_back({
            "training_sword",
            "<procedural>",
            "training_sword",
            std::move(trainingSwordData),
            trainingSwordMesh,
            trainingSwordTexture,
            true,
        });
    } else {
        OutputDebugStringA("[AppSceneResources] Training sword resource creation failed.\n");
    }

    for (AppManagedModelResource& managedModel : vfxModelLibrary_) {
        managedModel.gpuMaterials = buildGpuMaterials(
            managedModel.model,
            managedModel.textureGpu.ptr != 0
                ? managedModel.textureGpu
                : renderBindings_.textureSrvHandleGPU2);
        managedModel.loaded = managedModel.loaded &&
            ge3::ValidateModelDataMaterialLayout(managedModel.model) &&
            !managedModel.gpuMaterials.empty();
    }

    vfxModelObjects_.clear();
    vfxModelObjects_.resize(kRuntimeVfxModelObjectCount);
    for (size_t index = 0; index < vfxModelObjects_.size(); ++index) {
        AppModelObjectInstance& object = vfxModelObjects_[index];
        object.name = "vfx_model_object_" + std::to_string(index);
        object.modelIndex = vfxModelLibrary_.empty()
            ? 0
            : static_cast<uint32_t>(index % vfxModelLibrary_.size());
        object.visible = true;
        object.transformResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        object.transformResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&object.transformData));
        object.transformData->wvp = ge3::MakeIdentity4x4();
        object.transformData->world = ge3::MakeIdentity4x4();
        object.transformData->worldInverseTranspose = ge3::MakeIdentity4x4();
    }

    weaponAttachmentObject_ = {};
    weaponAttachmentObject_.name = "weapon_attachment";
    weaponAttachmentObject_.modelIndex = trainingSwordModelIndex_;
    weaponAttachmentObject_.visible = false;
    weaponAttachmentObject_.transformResource =
        ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
    weaponAttachmentObject_.transformResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&weaponAttachmentObject_.transformData));
    weaponAttachmentObject_.transformData->wvp = ge3::MakeIdentity4x4();
    weaponAttachmentObject_.transformData->world = ge3::MakeIdentity4x4();
    weaponAttachmentObject_.transformData->worldInverseTranspose = ge3::MakeIdentity4x4();

    railVehicleObject_ = {};
    railVehicleObject_.name = "rail_vehicle_actor";
    railVehicleObject_.modelIndex = railVehicleModelIndex_;
    railVehicleObject_.visible = false;
    railVehicleObject_.transformResource =
        ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
    railVehicleObject_.transformResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&railVehicleObject_.transformData));
    railVehicleObject_.transformData->wvp = ge3::MakeIdentity4x4();
    railVehicleObject_.transformData->world = ge3::MakeIdentity4x4();
    railVehicleObject_.transformData->worldInverseTranspose = ge3::MakeIdentity4x4();

    railVehicleOccupantObject_ = {};
    railVehicleOccupantObject_.name = "rail_vehicle_occupant_actor";
    railVehicleOccupantObject_.modelIndex = UINT32_MAX;
    railVehicleOccupantObject_.visible = false;
    railVehicleOccupantObject_.transformResource =
        ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
    railVehicleOccupantObject_.transformResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&railVehicleOccupantObject_.transformData));
    railVehicleOccupantObject_.transformData->wvp = ge3::MakeIdentity4x4();
    railVehicleOccupantObject_.transformData->world = ge3::MakeIdentity4x4();
    railVehicleOccupantObject_.transformData->worldInverseTranspose =
        ge3::MakeIdentity4x4();

    // =========================================================
    // Skinned model instances
    // =========================================================
    const ge3::Transform skinnedDefaultTransform{
        { 0.45f, 0.45f, 0.45f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, -0.4f, -6.3f },
    };
    LoadSkinnedModelInstance(
        skinnedModels_[0],
        device,
        uploadCommandList,
        srvDescriptorHeap,
        descriptorSizeSRV,
        GetSkinningDescriptorBaseIndex(0),
        initialUploadResources_,
        "simpleSkin",
        "Resources/simpleSkin",
        "simpleSkin.gltf",
        skinnedDefaultTransform);
    LoadSkinnedModelInstance(
        skinnedModels_[1],
        device,
        uploadCommandList,
        srvDescriptorHeap,
        descriptorSizeSRV,
        GetSkinningDescriptorBaseIndex(1),
        initialUploadResources_,
        "human walk",
        "Resources/human",
        "walk_gltf.gltf",
        skinnedDefaultTransform);
    LoadSkinnedModelInstance(
        skinnedModels_[2],
        device,
        uploadCommandList,
        srvDescriptorHeap,
        descriptorSizeSRV,
        GetSkinningDescriptorBaseIndex(2),
        initialUploadResources_,
        "human sneakWalk",
        "Resources/human",
        "sneakWalk.gltf",
        skinnedDefaultTransform);
    for (SkinnedModelInstance& skinnedModel : skinnedModels_) {
        if (!skinnedModel.loaded) {
            continue;
        }
        skinnedModel.gpuMaterials = buildGpuMaterials(
            skinnedModel.model,
            renderBindings_.textureSrvHandleGPU);
        skinnedModel.loaded = skinnedModel.loaded &&
            ge3::ValidateModelDataMaterialLayout(skinnedModel.model) &&
            !skinnedModel.gpuMaterials.empty();
    }

    size_t maxJointCount = 0;
    for (const SkinnedModelInstance& instance : skinnedModels_) {
        if (instance.loaded) {
            maxJointCount = (std::max)(maxJointCount, instance.skeleton.joints.size());
        }
    }
    if (maxJointCount > 0) {
        const size_t hierarchyLineVertices = maxJointCount > 0 ? (maxJointCount - 1) * 2 : 0;
        const size_t fallbackAnimatedJointLineVertices = maxJointCount > 0 ? (maxJointCount - 1) * 2 : 0;
        const size_t jointMarkerVertices = maxJointCount * 6;
        renderBindings_.skeletonDebugVertexCapacity =
            UINT(hierarchyLineVertices + fallbackAnimatedJointLineVertices + jointMarkerVertices);
        renderBindings_.skeletonDebugVertexResource = ge3::graphics::CreateBufferResource(
            device,
            sizeof(SkeletonDebugLineVertex) * renderBindings_.skeletonDebugVertexCapacity);
        renderBindings_.skeletonDebugVertexResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.mappedSkeletonDebugLines));
        renderBindings_.skeletonDebugVBV.BufferLocation = renderBindings_.skeletonDebugVertexResource->GetGPUVirtualAddress();
        renderBindings_.skeletonDebugVBV.SizeInBytes =
            UINT(sizeof(SkeletonDebugLineVertex) * renderBindings_.skeletonDebugVertexCapacity);
        renderBindings_.skeletonDebugVBV.StrideInBytes = sizeof(SkeletonDebugLineVertex);

        renderBindings_.skeletonDebugTransformResource =
            ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        renderBindings_.skeletonDebugTransformResource->Map(
            0,
            nullptr,
            reinterpret_cast<void**>(&renderBindings_.skeletonDebugTransformData));
        renderBindings_.skeletonDebugTransformData->wvp = ge3::MakeIdentity4x4();
        renderBindings_.skeletonDebugTransformData->world = ge3::MakeIdentity4x4();
        renderBindings_.skeletonDebugTransformData->worldInverseTranspose = ge3::MakeIdentity4x4();
    }

    if (!renderBindings_.debugDraw.Initialize(device, 65536)) {
        OutputDebugStringA("[AppSceneResources] DebugDraw initialization failed.\n");
    }
    if (!renderBindings_.enemyThreatVisualDraw.Initialize(device, 32768)) {
        OutputDebugStringA(
            "[AppSceneResources] Enemy threat production visual initialization failed.\n");
        return false;
    }
    if (!courseMeshRenderQueue_.Initialize(device, 256)) {
        OutputDebugStringA("[AppSceneResources] CourseMeshRenderQueue initialization failed.\n");
        return false;
    }
    if (!courseRailTrackRenderer_.Initialize(device, 516)) {
        OutputDebugStringA("[AppSceneResources] CourseRailTrackRenderer initialization failed.\n");
        return false;
    }

    return true;
}

bool AppSceneResources::PollTerrainMaterialHotReload() {
    constexpr uint64_t kPollIntervalMs = 250;
    constexpr uint64_t kStableWriteWindowMs = 200;
    const uint64_t now = GetTickCount64();
    if (now < terrainMaterialNextPollMs_) {
        return false;
    }
    terrainMaterialNextPollMs_ = now + kPollIntervalMs;

    const uint64_t observedSignature =
        ComputeTerrainMaterialWatchSignature(
            DefaultTerrainMaterialSetPath(),
            terrainMaterialLibrary_);
    if (observedSignature == terrainMaterialWatchSignature_) {
        terrainMaterialPendingSignature_ = 0;
        terrainMaterialPendingSinceMs_ = 0;
        return false;
    }
    if (observedSignature != terrainMaterialPendingSignature_) {
        terrainMaterialPendingSignature_ = observedSignature;
        terrainMaterialPendingSinceMs_ = now;
        terrainMaterialHotReloadStatus_ = "Change detected; waiting for file write";
        return false;
    }
    const bool ready =
        now - terrainMaterialPendingSinceMs_ >= kStableWriteWindowMs;
    if (ready) {
        terrainMaterialHotReloadStatus_ = "Reloading GPU material arrays";
    }
    return ready;
}

bool AppSceneResources::ReloadTerrainMaterialAssets(
    ID3D12GraphicsCommandList* uploadCommandList,
    std::string* errorMessage) {
    auto fail = [&](const std::string& message) {
        if (errorMessage != nullptr) {
            *errorMessage = message;
        }
        // A failed parse/load remains on the old GPU resources. A later file
        // save changes the signature and schedules another attempt.
        terrainMaterialWatchSignature_ = terrainMaterialPendingSignature_;
        terrainMaterialPendingSignature_ = 0;
        terrainMaterialPendingSinceMs_ = 0;
        terrainMaterialHotReloadStatus_ = "Reload failed: " + message;
        return false;
    };

    if (uploadCommandList == nullptr ||
        terrainPbrDevice_ == nullptr ||
        terrainPbrSrvHeap_ == nullptr ||
        terrainPbrDescriptorSize_ == 0 ||
        renderBindings_.terrainPbrMaterialData == nullptr) {
        return fail("terrain PBR hot reload is not initialized");
    }

    TerrainMaterialLibrary reloadedLibrary;
    std::string definitionError;
    if (!reloadedLibrary.LoadFromSet(
            DefaultTerrainMaterialSetPath(),
            &definitionError)) {
        return fail(definitionError);
    }

    TerrainPbrMaterialDefinition reloadedTitleGround;
    if (!LoadTerrainMaterialDefinition(DefaultTitleGroundMaterialPath(),
            reloadedTitleGround, &definitionError)) return fail(definitionError);
    const auto layers = BuildTerrainPbrTextureLayers(reloadedLibrary.Layers(), reloadedTitleGround);
    DirectX::ScratchImage baseColorImages;
    DirectX::ScratchImage normalImages;
    DirectX::ScratchImage ormImages;
    DirectX::ScratchImage heightImages;
    std::string baseColorDiagnostics;
    std::string normalDiagnostics;
    std::string ormDiagnostics;
    std::string heightDiagnostics;
    if (!BuildTerrainPbrTextureArray(
            layers,
            TerrainPbrTextureKind::kBaseColor,
            baseColorImages,
            baseColorDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            layers,
            TerrainPbrTextureKind::kNormal,
            normalImages,
            normalDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            layers,
            TerrainPbrTextureKind::kOrm,
            ormImages,
            ormDiagnostics) ||
        !BuildTerrainPbrTextureArray(
            layers,
            TerrainPbrTextureKind::kHeight,
            heightImages,
            heightDiagnostics)) {
        return fail("failed to rebuild one or more terrain PBR texture arrays");
    }
    baseColorImages.OverrideFormat(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);

    ComPtr<ID3D12Resource> newBaseColor =
        AppRenderResources::CreateTextureResource(
            terrainPbrDevice_,
            baseColorImages.GetMetadata());
    ComPtr<ID3D12Resource> newNormal =
        AppRenderResources::CreateTextureResource(
            terrainPbrDevice_,
            normalImages.GetMetadata());
    ComPtr<ID3D12Resource> newOrm =
        AppRenderResources::CreateTextureResource(
            terrainPbrDevice_,
            ormImages.GetMetadata());
    ComPtr<ID3D12Resource> newHeight =
        AppRenderResources::CreateTextureResource(
            terrainPbrDevice_,
            heightImages.GetMetadata());
    if (!newBaseColor || !newNormal || !newOrm || !newHeight) {
        return fail("failed to allocate terrain PBR GPU texture arrays");
    }

    // The caller flushes the GPU before entering this method, so uploads and
    // descriptors from the previous reload can now be retired safely.
    terrainRuntimeUploadResources_.clear();
    AppRenderResources::UploadTextureData(
        terrainPbrDevice_,
        uploadCommandList,
        newBaseColor,
        baseColorImages,
        terrainRuntimeUploadResources_);
    AppRenderResources::UploadTextureData(
        terrainPbrDevice_,
        uploadCommandList,
        newNormal,
        normalImages,
        terrainRuntimeUploadResources_);
    AppRenderResources::UploadTextureData(
        terrainPbrDevice_,
        uploadCommandList,
        newOrm,
        ormImages,
        terrainRuntimeUploadResources_);
    AppRenderResources::UploadTextureData(
        terrainPbrDevice_,
        uploadCommandList,
        newHeight,
        heightImages,
        terrainRuntimeUploadResources_);

    auto replaceArrayDescriptor = [&](
                                      uint32_t descriptorIndex,
                                      const DirectX::TexMetadata& metadata,
                                      ID3D12Resource* resource,
                                      D3D12_CPU_DESCRIPTOR_HANDLE& cpu,
                                      D3D12_GPU_DESCRIPTOR_HANDLE& gpu) {
        D3D12_SHADER_RESOURCE_VIEW_DESC description{};
        description.Format = metadata.format;
        description.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        description.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        description.Texture2DArray.MipLevels =
            static_cast<UINT>(metadata.mipLevels);
        description.Texture2DArray.ArraySize =
            static_cast<UINT>(metadata.arraySize);
        cpu = AppRenderResources::GetCPUDescriptorHandle(
            terrainPbrSrvHeap_,
            terrainPbrDescriptorSize_,
            descriptorIndex);
        gpu = AppRenderResources::GetGPUDescriptorHandle(
            terrainPbrSrvHeap_,
            terrainPbrDescriptorSize_,
            descriptorIndex);
        terrainPbrDevice_->CreateShaderResourceView(resource, &description, cpu);
    };

    replaceArrayDescriptor(
        8,
        baseColorImages.GetMetadata(),
        newBaseColor.Get(),
        renderBindings_.terrainAlbedoTextureSrvHandleCPU,
        renderBindings_.terrainAlbedoTextureSrvHandleGPU);
    replaceArrayDescriptor(
        kTerrainPbrSrvBaseIndex,
        normalImages.GetMetadata(),
        newNormal.Get(),
        renderBindings_.terrainPbrNormalTextureSrvHandleCPU,
        renderBindings_.terrainPbrNormalTextureSrvHandleGPU);
    replaceArrayDescriptor(
        kTerrainPbrSrvBaseIndex + 1u,
        ormImages.GetMetadata(),
        newOrm.Get(),
        renderBindings_.terrainPbrOrmTextureSrvHandleCPU,
        renderBindings_.terrainPbrOrmTextureSrvHandleGPU);
    replaceArrayDescriptor(
        kTerrainPbrSrvBaseIndex + 2u,
        heightImages.GetMetadata(),
        newHeight.Get(),
        renderBindings_.terrainPbrHeightTextureSrvHandleCPU,
        renderBindings_.terrainPbrHeightTextureSrvHandleGPU);

    renderBindings_.terrainAlbedoTextureResource = std::move(newBaseColor);
    renderBindings_.terrainPbrNormalTextureResource = std::move(newNormal);
    renderBindings_.terrainPbrOrmTextureResource = std::move(newOrm);
    renderBindings_.terrainPbrHeightTextureResource = std::move(newHeight);
    terrainMaterialLibrary_ = std::move(reloadedLibrary);
    renderBindings_.titleGroundMaterialDefinition = std::move(reloadedTitleGround);
    *renderBindings_.terrainPbrMaterialData =
        BuildTerrainPbrGpuConstants(terrainMaterialLibrary_.Layers(), renderBindings_.titleGroundMaterialDefinition);

    auto refreshManagedTexture = [&](
                                     const char* name,
                                     const ComPtr<ID3D12Resource>& resource,
                                     const DirectX::TexMetadata& metadata) {
        auto found = std::find_if(
            vfxTextureLibrary_.begin(),
            vfxTextureLibrary_.end(),
            [&](const AppManagedTextureResource& entry) {
                return entry.name == name;
            });
        if (found == vfxTextureLibrary_.end()) {
            return;
        }
        found->resource = resource;
        found->width = static_cast<uint32_t>(metadata.width);
        found->height = static_cast<uint32_t>(metadata.height);
    };
    refreshManagedTexture(
        "terrainPbrBaseColorArray",
        renderBindings_.terrainAlbedoTextureResource,
        baseColorImages.GetMetadata());
    refreshManagedTexture(
        "terrainPbrNormalArray",
        renderBindings_.terrainPbrNormalTextureResource,
        normalImages.GetMetadata());
    refreshManagedTexture(
        "terrainPbrOrmArray",
        renderBindings_.terrainPbrOrmTextureResource,
        ormImages.GetMetadata());
    refreshManagedTexture(
        "terrainPbrHeightArray",
        renderBindings_.terrainPbrHeightTextureResource,
        heightImages.GetMetadata());

    terrainMaterialWatchSignature_ =
        ComputeTerrainMaterialWatchSignature(
            DefaultTerrainMaterialSetPath(),
            terrainMaterialLibrary_);
    terrainMaterialPendingSignature_ = 0;
    terrainMaterialPendingSinceMs_ = 0;
    ++terrainMaterialRevision_;
    terrainMaterialHotReloadStatus_ = "Reloaded from disk";

    const std::string message =
        "[TerrainMaterialHotReload] reloaded base{" +
        baseColorDiagnostics + "} normal{" + normalDiagnostics +
        "} orm{" + ormDiagnostics + "} height{" +
        heightDiagnostics + "}\n";
    OutputDebugStringA(message.c_str());
    std::ofstream reloadLog =
        app::OpenRotatingLog("logs/terrain_material_hot_reload.log");
    if (reloadLog) {
        reloadLog << message;
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

void AppSceneResources::PreviewTerrainMaterialDefinitions(
    const std::array<
        TerrainPbrMaterialDefinition,
        TerrainMaterialLibrary::kLayerCount>& definitions) {
    if (renderBindings_.terrainPbrMaterialData == nullptr) {
        return;
    }
    *renderBindings_.terrainPbrMaterialData = BuildTerrainPbrGpuConstants(definitions, renderBindings_.titleGroundMaterialDefinition);
}

void AppSceneResources::ResetTerrainMaterialPreview() {
    PreviewTerrainMaterialDefinitions(terrainMaterialLibrary_.Layers());
}

void AppSceneResources::ReleaseInitialUploadResources() {
    initialUploadResources_.clear();
}

void AppSceneResources::BindCameraFrame(uint32_t frameIndex) {
    assert(frameIndex < cameraFrames_.size());
    renderBindings_.cameraResource = cameraFrames_[frameIndex].resource;
}

void AppSceneResources::UploadCameraFrame(uint32_t frameIndex) {
    assert(frameIndex < cameraFrames_.size());
    *cameraFrames_[frameIndex].destination = cameraData_;
}

void AppSceneResources::UpdateCameraWorldPosition(const ge3::Vector3& worldPosition) {
    if (renderBindings_.cameraConstants == nullptr) {
        return;
    }

    renderBindings_.cameraConstants->worldPosition = worldPosition;
    renderBindings_.cameraConstants->titleSubject.w = 0.0f;
    renderBindings_.cameraConstants->titleLightSweep = {};
    renderBindings_.cameraConstants->titleRailImpact = {};
    renderBindings_.cameraConstants->railBoostLights = {};
    renderBindings_.cameraConstants->veilBeamLights = {};
    renderBindings_.cameraConstants->veilBeamLightColor = {};
    renderBindings_.cameraConstants->railFrictionLights = {};
    renderBindings_.cameraConstants->bridgeBeamStart = {};
    renderBindings_.cameraConstants->bridgeBeamEnd = {};
    renderBindings_.cameraConstants->batteryFootContacts = {};
    renderBindings_.cameraConstants->combatMarkPosition = {};
    renderBindings_.cameraConstants->combatMarkNormalAge = {};
    renderBindings_.cameraConstants->combatMarkTintRadius = {};
    renderBindings_.cameraConstants->combatImpactLight = {};
    renderBindings_.cameraConstants->roadBatteryLights = {};
    renderBindings_.cameraConstants->combatImpactTint = {};
    renderBindings_.cameraConstants->wreckTrailStart = {};
    renderBindings_.cameraConstants->wreckTrailEnd = {};
}

SkinnedModelInstance* AppSceneResources::GetActiveSkinnedModel() {
    if (activeSkinnedModelIndex_ >= skinnedModels_.size()) {
        return nullptr;
    }
    SkinnedModelInstance& instance = skinnedModels_[activeSkinnedModelIndex_];
    return instance.loaded ? &instance : nullptr;
}

const SkinnedModelInstance* AppSceneResources::GetActiveSkinnedModel() const {
    if (activeSkinnedModelIndex_ >= skinnedModels_.size()) {
        return nullptr;
    }
    const SkinnedModelInstance& instance = skinnedModels_[activeSkinnedModelIndex_];
    return instance.loaded ? &instance : nullptr;
}

const AppManagedModelResource* AppSceneResources::FindManagedModel(uint32_t modelIndex) const {
    if (modelIndex >= vfxModelLibrary_.size()) {
        return nullptr;
    }
    const AppManagedModelResource& model = vfxModelLibrary_[modelIndex];
    return model.loaded ? &model : nullptr;
}

void AppSceneResources::UpdateWeaponAttachment(
    const WeaponAttachmentTelemetry& telemetry,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix) {
    weaponAttachmentObject_.modelIndex = telemetry.modelIndex;
    weaponAttachmentObject_.visible =
        telemetry.status == WeaponAttachmentStatus::kActive &&
        weaponAttachmentObject_.transformData != nullptr &&
        FindManagedModel(telemetry.modelIndex) != nullptr;
    if (!weaponAttachmentObject_.visible) {
        return;
    }

    ge3::Matrix4x4 worldMatrix = telemetry.worldMatrix;
    weaponAttachmentObject_.transformData->world = worldMatrix;
    weaponAttachmentObject_.transformData->wvp =
        ge3::Multiply(worldMatrix, ge3::Multiply(viewMatrix, projMatrix));
    weaponAttachmentObject_.transformData->worldInverseTranspose =
        ge3::Transpose(ge3::Inverse(worldMatrix));
}

void AppSceneResources::SyncCourseMeshRenderQueue(
    const CourseSpawnRuntime& courseRuntime,
    const CourseAsset* course,
    float currentDistance,
    const RailPath& railPath,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix,
    const EnemyCombatPresentationBridge* enemyPresentation,
    const EnemyEncounterReadabilityDirector* enemyReadability,
    const TwinShieldDronePose* titlePursuer,
    bool includeStartupRearScenery,
    const RailMothership::Frame* mothership,std::span<const CourseTerrainPlacement> sequenceScenery,
    const RailVeilAttackFrame* veilAttack,const RailEliteFirePresentation* eliteFire,ge3::Vector2 cartAimOffsets,
    const TerrainChunkManager* terrain) {
    std::vector<CourseMeshModelBinding> bindings;
    bindings.reserve(vfxModelLibrary_.size());
    for (const AppManagedModelResource& model : vfxModelLibrary_) {
        CourseMeshModelBinding binding{};
        binding.name = model.name;
        binding.rootLocal = model.model.rootNode.localMatrix;
        binding.loaded =
            model.loaded &&
            model.mesh.indexCount > 0 &&
            model.textureGpu.ptr != 0;
        bindings.push_back(binding);
    }

    courseMeshRenderQueue_.SyncFromCourseRuntime(
        courseRuntime,
        course,
        currentDistance,
        railPath,
        bindings,
        viewMatrix,
        projMatrix,
        enemyPresentation,
        enemyReadability,
        includeStartupRearScenery,veilAttack,eliteFire,terrain);
    courseMeshRenderQueue_.AppendTerrain(sequenceScenery,currentDistance,railPath,bindings,viewMatrix,projMatrix);
    if(mothership) {
        const auto& carrier=*mothership;
        float shotAge=-1;
        ge3::Vector3 shotTarget{};
        if(carrier.visible && currentDistance>=RailRouteHazards::kArchDistance-130.0f &&
            currentDistance<RailRouteHazards::kArchDistance+110.0f) {
            for(const auto& obstacle:courseRuntime.Obstacles())if(RailRouteHazards::IsSlab(obstacle) &&
                RailRouteHazards::CarrierStrikesSlab(obstacle)) {
                const auto hit=RailRouteHazards::Strike(obstacle);
                shotTarget=ResolveEnemyProjectileWorldPosition(railPath,hit);
                shotAge=obstacle.age;
                break;
            }
        }
        courseMeshRenderQueue_.AppendMothership(carrier,bindings,viewMatrix,projMatrix,railPath, {cartAimOffsets.x,cartAimOffsets.y,currentDistance},shotAge,shotTarget);
    }
    if (titlePursuer) courseMeshRenderQueue_.AppendTwinShieldDrone(*titlePursuer,bindings,viewMatrix,projMatrix);
}

void AppSceneResources::SyncRailVehicleRenderFrame(
    const RailVehicleRenderFrame& frame,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix) {
    railVehicleObject_.visible = false;
    if (!frame.visible || railVehicleObject_.transformData == nullptr) return;

    auto resolveModelIndex = [&](const std::string& name) -> uint32_t {
        for (uint32_t index = 0; index < vfxModelLibrary_.size(); ++index) {
            const AppManagedModelResource& model = vfxModelLibrary_[index];
            if (model.loaded && model.name == name) return index;
        }
        return UINT32_MAX;
    };
    uint32_t modelIndex = resolveModelIndex(frame.meshId);
    if (modelIndex == UINT32_MAX) {
        modelIndex = resolveModelIndex(frame.fallbackMeshId);
    }
    if (modelIndex == UINT32_MAX &&
        FindManagedModel(railVehicleModelIndex_) != nullptr) {
        modelIndex = railVehicleModelIndex_;
    }
    const AppManagedModelResource* model = FindManagedModel(modelIndex);
    if (model == nullptr || model->mesh.indexCount == 0) return;

    railVehicleObject_.modelIndex = modelIndex;
    railVehicleObject_.visible = true;
    ge3::Matrix4x4 world = ge3::Multiply(
        model->model.rootNode.localMatrix,
        frame.worldMatrix);
    railVehicleObject_.transformData->world = world;
    railVehicleObject_.transformData->wvp =
        ge3::Multiply(world, ge3::Multiply(viewMatrix, projMatrix));
    railVehicleObject_.transformData->worldInverseTranspose =
        ge3::Transpose(ge3::Inverse(world));
}

void AppSceneResources::SyncCourseRailTrackRenderer(
    const CourseRailTrackMeshBakeResult& baked,
    float currentDistance,
    const RailVehicleWheelContactPresentationFrame* wheels,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix,const RailVehicleRenderFrame* detachedPanel,
    std::span<const RailVehicleRenderFrame> fractures,const RailVehicleRideArc* gap) {
    std::vector<CourseMeshModelBinding> bindings;
    bindings.reserve(vfxModelLibrary_.size());
    for (const AppManagedModelResource& model : vfxModelLibrary_) {
        bindings.push_back({
            model.name,
            model.model.rootNode.localMatrix,
            model.loaded && model.mesh.indexCount > 0 && model.textureGpu.ptr != 0});
    }
    courseRailTrackRenderer_.Sync(
        baked, currentDistance, wheels, bindings, viewMatrix, projMatrix,detachedPanel,fractures,gap);
    if(renderBindings_.cameraConstants!=nullptr && renderBindings_.cameraConstants->titleSubject.w>0.5f) {
        for(const auto& item:courseRailTrackRenderer_.Items()) {
            if(!item.visible || item.materialData==nullptr) continue;
            if(item.kind==CourseMeshRenderKind::kVehicleWheel) {
                item.materialData->specularMode=13; // Title iron, with actual wheel normals.
                item.materialData->shininess=0.46f;
                item.materialData->environmentCoefficient=0.75f;
            } else {
                item.materialData->specularMode=12; // Receives title contact shadows.
            }
        }
    }
}

void AppSceneResources::SyncRailVehicleOccupantActorFrame(
    const RailVehicleOccupantActorFrame& frame,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix) {
    railVehicleOccupantObject_.visible = false;
    if (!frame.visible || railVehicleOccupantObject_.transformData == nullptr) {
        return;
    }

    const auto resolveModelIndex = [&](const std::string& name) -> uint32_t {
        for (uint32_t index = 0; index < vfxModelLibrary_.size(); ++index) {
            const AppManagedModelResource& model = vfxModelLibrary_[index];
            if (model.loaded && model.name == name) return index;
        }
        return UINT32_MAX;
    };
    uint32_t modelIndex = resolveModelIndex(frame.meshId);
    if (modelIndex == UINT32_MAX) {
        modelIndex = resolveModelIndex(frame.fallbackMeshId);
    }
    const AppManagedModelResource* model = FindManagedModel(modelIndex);
    if (model == nullptr || model->mesh.indexCount == 0) return;

    railVehicleOccupantObject_.modelIndex = modelIndex;
    railVehicleOccupantObject_.visible = true;
    ge3::Matrix4x4 world = ge3::Multiply(
        model->model.rootNode.localMatrix,
        frame.worldMatrix);
    railVehicleOccupantObject_.transformData->world = world;
    railVehicleOccupantObject_.transformData->wvp =
        ge3::Multiply(world, ge3::Multiply(viewMatrix, projMatrix));
    railVehicleOccupantObject_.transformData->worldInverseTranspose =
        ge3::Transpose(ge3::Inverse(world));
}

void AppSceneResources::UpdateTransforms(
    const AppRuntimeState& runtimeState,
    ge3::Matrix4x4* wvpData,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix,
    uint32_t windowWidth,
    uint32_t windowHeight) {
    if (wvpData != nullptr) {
        ge3::Matrix4x4 worldMatrix = ge3::MakeAffineMatrix(
            runtimeState.transform.scale,
            runtimeState.transform.rotate,
            runtimeState.transform.translate);
        *wvpData = ge3::Multiply(worldMatrix, ge3::Multiply(viewMatrix, projMatrix));
    }

    if (renderBindings_.transformationMatrixDataSprite != nullptr) {
        ge3::Matrix4x4 worldMatrixSprite = ge3::MakeAffineMatrix(
            runtimeState.transformSprite.scale,
            runtimeState.transformSprite.rotate,
            runtimeState.transformSprite.translate);
        ge3::Matrix4x4 projectionMatrixSprite = ge3::MakeOrthographicMatrix(
            0.0f,
            0.0f,
            float(windowWidth),
            float(windowHeight),
            0.0f,
            100.0f);
        renderBindings_.transformationMatrixDataSprite->world = worldMatrixSprite;
        renderBindings_.transformationMatrixDataSprite->wvp = ge3::Multiply(
            worldMatrixSprite,
            ge3::Multiply(ge3::MakeIdentity4x4(), projectionMatrixSprite));
        renderBindings_.transformationMatrixDataSprite->worldInverseTranspose =
            ge3::Transpose(ge3::Inverse(worldMatrixSprite));
    }

    if (renderBindings_.materialDataSprite != nullptr) {
        ge3::Matrix4x4 uvTransformMatrix = ge3::MakeScaleMatrix(runtimeState.uvTransformSprite.scale);
        uvTransformMatrix = ge3::Multiply(
            uvTransformMatrix,
            ge3::MakeRotateZMatrix4x4(runtimeState.uvTransformSprite.rotate.z));
        uvTransformMatrix = ge3::Multiply(
            uvTransformMatrix,
            ge3::MakeTranslateMatrix(runtimeState.uvTransformSprite.translate));
        renderBindings_.materialDataSprite->uvTransform = uvTransformMatrix;
    }

    if (renderBindings_.sphere.mappedCBV != nullptr) {
        ge3::Matrix4x4 worldMatrixSphere = ge3::MakeAffineMatrix(
            runtimeState.transform.scale,
            runtimeState.transform.rotate,
            runtimeState.transform.translate);
        const ge3::Matrix4x4& rootLocal = modelData_.rootNode.localMatrix;
        ge3::Matrix4x4 worldWithNode = ge3::Multiply(rootLocal, worldMatrixSphere);
        ge3::Matrix4x4 wvpWithNode = ge3::Multiply(worldWithNode, ge3::Multiply(viewMatrix, projMatrix));
        renderBindings_.sphere.mappedCBV->world = worldWithNode;
        renderBindings_.sphere.mappedCBV->wvp = wvpWithNode;
        renderBindings_.sphere.mappedCBV->worldInverseTranspose = ge3::Transpose(ge3::Inverse(worldWithNode));
    }

    if (renderBindings_.animatedCubeTransformData != nullptr) {
        ge3::Matrix4x4 animatedLocal = animatedCubeData_.rootNode.localMatrix;
        if (const NodeAnimation* nodeAnimation =
                FindAnimatedCubeNodeAnimation(animatedCubeAnimation_, animatedCubeData_.rootNode)) {
            animatedLocal = MakeNodeAnimationMatrix(*nodeAnimation, runtimeState.animatedCubeTime);
        }

        ge3::Matrix4x4 baseWorld = ge3::MakeAffineMatrix(
            runtimeState.animatedCubeTransform.scale,
            runtimeState.animatedCubeTransform.rotate,
            runtimeState.animatedCubeTransform.translate);
        ge3::Matrix4x4 worldMatrix = ge3::Multiply(animatedLocal, baseWorld);
        renderBindings_.animatedCubeTransformData->world = worldMatrix;
        renderBindings_.animatedCubeTransformData->wvp = ge3::Multiply(worldMatrix, ge3::Multiply(viewMatrix, projMatrix));
        renderBindings_.animatedCubeTransformData->worldInverseTranspose = ge3::Transpose(ge3::Inverse(worldMatrix));

    }

    for (size_t index = 0;
         index < vfxModelObjects_.size() && index < runtimeState.vfxModelObjects.size();
         ++index) {
        AppModelObjectInstance& object = vfxModelObjects_[index];
        const RuntimeVfxModelObjectState& objectState = runtimeState.vfxModelObjects[index];
        uint32_t modelIndex = objectState.modelIndex;
        if (!vfxModelLibrary_.empty()) {
            modelIndex = (std::min)(
                modelIndex,
                static_cast<uint32_t>(vfxModelLibrary_.size() - 1));
        }

        const AppManagedModelResource* managedModel = FindManagedModel(modelIndex);
        object.modelIndex = modelIndex;
        object.transform = objectState.transform;
        object.visible =
            runtimeState.showVfxModelObjects &&
            objectState.visible &&
            managedModel != nullptr &&
            object.transformData != nullptr;

        if (!object.visible) {
            continue;
        }

        ge3::Matrix4x4 worldMatrix = ge3::MakeAffineMatrix(
            object.transform.scale,
            object.transform.rotate,
            object.transform.translate);
        worldMatrix = ge3::Multiply(managedModel->model.rootNode.localMatrix, worldMatrix);
        object.transformData->world = worldMatrix;
        object.transformData->wvp = ge3::Multiply(worldMatrix, ge3::Multiply(viewMatrix, projMatrix));
        object.transformData->worldInverseTranspose = ge3::Transpose(ge3::Inverse(worldMatrix));
    }

    SkinnedModelInstance* activeSkinnedModel = GetActiveSkinnedModel();
    if (activeSkinnedModel != nullptr) {
        activeSkinnedModel->visible = runtimeState.showSkinnedModel;
        activeSkinnedModel->transform = runtimeState.skinnedModelTransform;
        if (activeSkinnedModel->visible) {
            UpdateSkinnedModelInstanceTransform(*activeSkinnedModel, viewMatrix, projMatrix);
        }

        if (runtimeState.showSkeletonDebug &&
            renderBindings_.mappedSkeletonDebugLines != nullptr &&
            renderBindings_.skeletonDebugTransformData != nullptr) {
            renderBindings_.skeletonDebugVertexCount = 0;
            const ge3::Vector4 rootColor = { 1.0f, 0.9f, 0.1f, 1.0f };
            const ge3::Vector4 childColor = { 0.0f, 0.95f, 1.0f, 1.0f };
            const ge3::Vector4 markerXColor = { 1.0f, 0.15f, 0.15f, 1.0f };
            const ge3::Vector4 markerYColor = { 0.1f, 1.0f, 0.25f, 1.0f };
            const ge3::Vector4 markerZColor = { 0.2f, 0.55f, 1.0f, 1.0f };
            const ge3::Vector4 fallbackLinkColor = { 1.0f, 0.15f, 1.0f, 1.0f };
            const float markerSize = 0.06f;
            std::vector<ge3::Vector3> animatedJointPositions;
            size_t animatedHierarchyLinkCount = 0;
            auto pushLine = [&](const ge3::Vector3& a, const ge3::Vector3& b, const ge3::Vector4& colorA, const ge3::Vector4& colorB) {
                if (renderBindings_.skeletonDebugVertexCount + 2 > renderBindings_.skeletonDebugVertexCapacity) {
                    return;
                }
                renderBindings_.mappedSkeletonDebugLines[renderBindings_.skeletonDebugVertexCount++] = {
                    { a.x, a.y, a.z, 1.0f },
                    colorA,
                };
                renderBindings_.mappedSkeletonDebugLines[renderBindings_.skeletonDebugVertexCount++] = {
                    { b.x, b.y, b.z, 1.0f },
                    colorB,
                };
            };
            auto distanceSquared = [](const ge3::Vector3& a, const ge3::Vector3& b) {
                const float dx = a.x - b.x;
                const float dy = a.y - b.y;
                const float dz = a.z - b.z;
                return dx * dx + dy * dy + dz * dz;
            };

            const Skeleton& skeleton = activeSkinnedModel->skeleton;
            const AnimationClip& animation = activeSkinnedModel->animation;
            for (const Joint& joint : skeleton.joints) {
                const ge3::Vector3 jointPosition = ExtractTranslation(joint.skeletonSpaceMatrix);
                const bool isAnimatedJoint =
                    animation.nodeAnimations.find(joint.name) != animation.nodeAnimations.end();
                if (isAnimatedJoint) {
                    animatedJointPositions.push_back(jointPosition);
                }

                pushLine( { jointPosition.x - markerSize, jointPosition.y, jointPosition.z }, { jointPosition.x + markerSize, jointPosition.y, jointPosition.z },
                    markerXColor,
                    markerXColor);
                pushLine( { jointPosition.x, jointPosition.y - markerSize, jointPosition.z }, { jointPosition.x, jointPosition.y + markerSize, jointPosition.z },
                    markerYColor,
                    markerYColor);
                pushLine( { jointPosition.x, jointPosition.y, jointPosition.z - markerSize }, { jointPosition.x, jointPosition.y, jointPosition.z + markerSize },
                    markerZColor,
                    markerZColor);

                if (!joint.parent.has_value()) {
                    continue;
                }

                const Joint& parent = skeleton.joints[static_cast<size_t>(*joint.parent)];
                const ge3::Vector3 parentPosition = ExtractTranslation(parent.skeletonSpaceMatrix);
                const bool parentIsAnimatedJoint =
                    animation.nodeAnimations.find(parent.name) != animation.nodeAnimations.end();
                if (isAnimatedJoint && parentIsAnimatedJoint &&
                    distanceSquared(parentPosition, jointPosition) > 0.0001f) {
                    ++animatedHierarchyLinkCount;
                }
                pushLine(parentPosition, jointPosition, rootColor, childColor);
            }

            if (animatedHierarchyLinkCount == 0 && animatedJointPositions.size() >= 2) {
                for (size_t index = 0; index + 1 < animatedJointPositions.size(); ++index) {
                    pushLine(
                        animatedJointPositions[index],
                        animatedJointPositions[index + 1],
                        fallbackLinkColor,
                        fallbackLinkColor);
                }
            }

            ge3::Matrix4x4 baseWorld = ge3::MakeAffineMatrix(
                activeSkinnedModel->transform.scale,
                activeSkinnedModel->transform.rotate,
                activeSkinnedModel->transform.translate);
            renderBindings_.skeletonDebugTransformData->world = baseWorld;
            renderBindings_.skeletonDebugTransformData->wvp = ge3::Multiply(baseWorld, ge3::Multiply(viewMatrix, projMatrix));
            renderBindings_.skeletonDebugTransformData->worldInverseTranspose = ge3::Transpose(ge3::Inverse(baseWorld));
        } else {
            renderBindings_.skeletonDebugVertexCount = 0;
        }
    } else {
        renderBindings_.skeletonDebugVertexCount = 0;
    }

    if (renderBindings_.skybox.mappedCBV != nullptr) {
        ge3::Matrix4x4 skyboxView = viewMatrix;
        skyboxView.m[3][0] = 0.0f;
        skyboxView.m[3][1] = 0.0f;
        skyboxView.m[3][2] = 0.0f;
        renderBindings_.skybox.mappedCBV->world = ge3::MakeIdentity4x4();
        renderBindings_.skybox.mappedCBV->wvp = ge3::Multiply(skyboxView, projMatrix);
        renderBindings_.skybox.mappedCBV->worldInverseTranspose = ge3::MakeIdentity4x4();
    }
}

void AppSceneResources::SyncRuntimeState(AppRuntimeState& runtimeState, float deltaTime,
    float vehicleToneExposure) {
    RuntimeSkinnedAnimationBlendState& animationBlend =
        runtimeState.skinnedAnimationBlend;
    const bool validAnimationBlend =
        animationBlend.active &&
        animationBlend.fromModelIndex < skinnedModels_.size() &&
        animationBlend.toModelIndex < skinnedModels_.size() &&
        animationBlend.fromModelIndex != animationBlend.toModelIndex &&
        skinnedModels_[animationBlend.fromModelIndex].loaded &&
        skinnedModels_[animationBlend.toModelIndex].loaded;
    if (animationBlend.active && !validAnimationBlend) {
        CancelSkinnedAnimationBlend(runtimeState);
    }

    activeSkinnedModelIndex_ = validAnimationBlend
        ? animationBlend.fromModelIndex
        : (std::min)(
            runtimeState.selectedSkinnedModelIndex,
            uint32_t(skinnedModels_.size() - 1));
    runtimeState.selectedSkinnedModelIndex = activeSkinnedModelIndex_;
    runtimeState.selectedVfxModelObjectIndex = (std::min)(
        runtimeState.selectedVfxModelObjectIndex,
        uint32_t(runtimeState.vfxModelObjects.size() - 1));
    if (!vfxModelLibrary_.empty()) {
        const uint32_t maxModelIndex = static_cast<uint32_t>(vfxModelLibrary_.size() - 1);
        for (RuntimeVfxModelObjectState& objectState : runtimeState.vfxModelObjects) {
            objectState.modelIndex = (std::min)(objectState.modelIndex, maxModelIndex);
        }
    }

    SkinnedModelInstance* activeSkinnedModel = GetActiveSkinnedModel();
    const bool updateActiveSkinned =
        activeSkinnedModel != nullptr &&
        (runtimeState.showSkinnedModel ||
            runtimeState.showSkeletonDebug ||
            runtimeState.vfx.enableSkinnedSurfaceVfx ||
            runtimeState.handParticleAttachment.enabled ||
            runtimeState.leftHandParticleAttachment.enabled ||
            runtimeState.weaponAttachment.enabled ||
            animationBlend.active);

    if (updateActiveSkinned) {
        activeSkinnedModel->visible = runtimeState.showSkinnedModel;
        activeSkinnedModel->transform = runtimeState.skinnedModelTransform;
        if (animationBlend.active) {
            SkinnedModelInstance& targetModel =
                skinnedModels_[animationBlend.toModelIndex];
            targetModel.visible = false;
            targetModel.transform = runtimeState.skinnedModelTransform;

            const auto advanceAnimationClock = [&](
                SkinnedModelInstance& model,
                float& animationTime) {
                model.animator.time = animationTime;
                model.animator.playing = runtimeState.playAnimatedCube;
                model.animator.loop = runtimeState.loopAnimatedCube;
                model.animator.speed = runtimeState.animatedCubeSpeed;
                if (runtimeState.playAnimatedCube) {
                    model.animator.Update(deltaTime, model.animation.duration);
                    animationTime = model.animator.time;
                }
            };
            advanceAnimationClock(*activeSkinnedModel, animationBlend.fromTime);
            advanceAnimationClock(targetModel, animationBlend.toTime);

            const float blendAlpha =
                AdvanceSkinnedAnimationBlend(runtimeState, deltaTime);
            ApplyAnimationBlend(
                activeSkinnedModel->skeleton,
                activeSkinnedModel->animation,
                animationBlend.fromTime,
                targetModel.animation,
                animationBlend.toTime,
                blendAlpha);
            UpdateSkeleton(activeSkinnedModel->skeleton);
            UpdateSkinCluster(
                activeSkinnedModel->skinCluster,
                activeSkinnedModel->skeleton);
            runtimeState.animatedCubeTime = animationBlend.fromTime;

            if (blendAlpha >= 1.0f) {
                targetModel.animator.time = animationBlend.toTime;
                targetModel.animator.playing = runtimeState.playAnimatedCube;
                targetModel.animator.loop = runtimeState.loopAnimatedCube;
                targetModel.animator.speed = runtimeState.animatedCubeSpeed;
                ApplyAnimation(
                    targetModel.skeleton,
                    targetModel.animation,
                    animationBlend.toTime);
                UpdateSkeleton(targetModel.skeleton);
                UpdateSkinCluster(targetModel.skinCluster, targetModel.skeleton);
                targetModel.visible = runtimeState.showSkinnedModel;
                activeSkinnedModel->visible = false;
                activeSkinnedModelIndex_ = animationBlend.toModelIndex;
                CompleteSkinnedAnimationBlend(runtimeState);
            }
        } else {
            UpdateSkinnedModelInstance(
                *activeSkinnedModel,
                deltaTime,
                runtimeState.playAnimatedCube,
                runtimeState.loopAnimatedCube,
                runtimeState.animatedCubeSpeed,
                runtimeState.animatedCubeTime);
        }
    } else if (runtimeState.playAnimatedCube) {
        Animator animator{};
        animator.time = runtimeState.animatedCubeTime;
        animator.speed = runtimeState.animatedCubeSpeed;
        animator.playing = runtimeState.playAnimatedCube;
        animator.loop = runtimeState.loopAnimatedCube;
        animator.Update(deltaTime, animatedCubeAnimation_.duration);
        runtimeState.animatedCubeTime = animator.time;
    } else if (activeSkinnedModel != nullptr) {
        activeSkinnedModel->visible = false;
    }

    renderBindings_.directionalLightData = runtimeState.directionalLightData;
    renderBindings_.directionalLightData.direction = ge3::Normalize(renderBindings_.directionalLightData.direction);
    runtimeState.directionalLightData.direction = renderBindings_.directionalLightData.direction;
    if (renderBindings_.mappedLight != nullptr) {
        *renderBindings_.mappedLight = renderBindings_.directionalLightData;
    }

    renderBindings_.pointLightData = runtimeState.pointLightData;
    renderBindings_.pointLightData.position.x = sinf(deltaTime) * 2.0f;
    runtimeState.pointLightData.position = renderBindings_.pointLightData.position;
    if (renderBindings_.mappedPointLight != nullptr) {
        *renderBindings_.mappedPointLight = renderBindings_.pointLightData;
    }

    renderBindings_.spotLight = runtimeState.spotLight;
    renderBindings_.spotLight.direction = ge3::Normalize(renderBindings_.spotLight.direction);
    runtimeState.spotLight.direction = renderBindings_.spotLight.direction;
    if (renderBindings_.mappedSpotLight != nullptr) {
        *renderBindings_.mappedSpotLight = renderBindings_.spotLight;
    }

    if (renderBindings_.materialData != nullptr) {
        runtimeState.materialData.specularMode = std::clamp(runtimeState.materialData.specularMode, 0, 1);
        *renderBindings_.materialData = runtimeState.materialData;
        auto syncGpuMaterial = [&](AppGpuMaterialResource& gpuMaterial) {
            if (gpuMaterial.mappedConstants == nullptr) {
                return;
            }
            *gpuMaterial.mappedConstants = runtimeState.materialData;
            gpuMaterial.mappedConstants->color = {
                runtimeState.materialData.color.x * gpuMaterial.source.baseColorFactor.x,
                runtimeState.materialData.color.y * gpuMaterial.source.baseColorFactor.y,
                runtimeState.materialData.color.z * gpuMaterial.source.baseColorFactor.z,
                runtimeState.materialData.color.w * gpuMaterial.source.baseColorFactor.w,
            };
        };
        for (AppManagedModelResource& managedModel : vfxModelLibrary_) {
            for (AppGpuMaterialResource& gpuMaterial : managedModel.gpuMaterials) {
                if (renderBindings_.cameraConstants != nullptr && renderBindings_.cameraConstants->titleSubject.w > 0.5f &&
                    managedModel.name.starts_with("rail_vehicle.mine_cart") && gpuMaterial.mappedConstants != nullptr) {
                    *gpuMaterial.mappedConstants = BuildRailVehicleTitleMaterial(
                        gpuMaterial.source,runtimeState.materialData,renderBindings_.titleVehicleReferenceLight,
                        renderBindings_.titleVehicleReferenceNormal,renderBindings_.titleVehicleReferenceView,vehicleToneExposure);
                    continue;
                }
                syncGpuMaterial(gpuMaterial);
                if ((managedModel.name.starts_with("rail_vehicle.mine_cart") || managedModel.name=="rail_vehicle.occupant") &&
                    gpuMaterial.mappedConstants != nullptr) {
                    const bool iron = gpuMaterial.source.name == "iron_running_gear";
                    const bool trim = gpuMaterial.source.name == "safety_trim";
                    const auto profile = iron ? CourseSurfaceProfile::kRunningGear :
                        trim ? CourseSurfaceProfile::kSafetyTrim : CourseSurfaceProfile::kCartPaint;
                    const auto& paint = gpuMaterial.source.baseColorFactor;
                    const ge3::Vector3 base = iron ? ge3::Vector3{.095f,.115f,.13f} :
                        trim ? ge3::Vector3{.84f,.37f,.057f} : ge3::Vector3{paint.x,paint.y,paint.z};
                    *gpuMaterial.mappedConstants = WithCourseSurfaceProfile(
                        WithCaveSurfaceLighting(*gpuMaterial.mappedConstants,base,
                            iron?.56f:trim?.48f:.55f,iron?.64f:.04f,iron?.69f:.94f),profile);
                }
            }
        }
        for (SkinnedModelInstance& skinnedModel : skinnedModels_) {
            for (AppGpuMaterialResource& gpuMaterial : skinnedModel.gpuMaterials) {
                syncGpuMaterial(gpuMaterial);
            }
        }
    }

    if (renderBindings_.terrainMaterialData != nullptr) {
        TerrainAuthoringState& terrain = runtimeState.terrain;
        terrain.materialBrightness = std::clamp(terrain.materialBrightness, 0.05f, 3.0f);
        terrain.materialNoiseStrength = std::clamp(terrain.materialNoiseStrength, 0.0f, 2.0f);
        terrain.materialStrataStrength = std::clamp(terrain.materialStrataStrength, 0.0f, 2.0f);
        terrain.materialStrataBreakupStrength = std::clamp(terrain.materialStrataBreakupStrength, 0.0f, 1.5f);
        terrain.materialSpecularStrength = std::clamp(terrain.materialSpecularStrength, 0.0f, 0.25f);
        terrain.materialRimLightStrength = std::clamp(terrain.materialRimLightStrength, 0.0f, 2.0f);
        terrain.materialBacklightRimBoost = std::clamp(terrain.materialBacklightRimBoost, 0.0f, 2.0f);
        terrain.materialFloorSandShadowStrength = std::clamp(terrain.materialFloorSandShadowStrength, 0.0f, 1.5f);
        terrain.materialDetailNormalStrength = std::clamp(terrain.materialDetailNormalStrength, 0.0f, 2.0f);
        terrain.materialMicroDetailStrength = std::clamp(terrain.materialMicroDetailStrength, 0.0f, 2.0f);
        terrain.materialDetailCacheScale = std::clamp(terrain.materialDetailCacheScale, 0.25f, 4.0f);
        terrain.materialDetailTileWorldSize = std::clamp(terrain.materialDetailTileWorldSize, 32.0f, 240.0f);
        terrain.materialDetailNearScale = std::clamp(terrain.materialDetailNearScale, 0.25f, 3.0f);
        terrain.materialDetailFarScale = std::clamp(terrain.materialDetailFarScale, 0.15f, 1.5f);
        terrain.materialDetailDistanceBlend = std::clamp(terrain.materialDetailDistanceBlend, 40.0f, 420.0f);
        terrain.materialDetailNormalMapStrength = std::clamp(terrain.materialDetailNormalMapStrength, 0.0f, 2.0f);
        terrain.materialDetailHybridBlend = std::clamp(terrain.materialDetailHybridBlend, 0.0f, 1.0f);
        terrain.materialCavityAoStrength = std::clamp(terrain.materialCavityAoStrength, 0.0f, 1.5f);
        terrain.materialSkyFillStrength = std::clamp(terrain.materialSkyFillStrength, 0.0f, 1.2f);
        renderBindings_.terrainMaterialData->color = {
            terrain.materialBaseColor.x * terrain.materialBrightness,
            terrain.materialBaseColor.y * terrain.materialBrightness,
            terrain.materialBaseColor.z * terrain.materialBrightness,
            terrain.materialNoiseStrength,
        };
        renderBindings_.terrainMaterialData->padding[0] = terrain.materialDetailNormalStrength;
        renderBindings_.terrainMaterialData->padding[1] = terrain.materialCavityAoStrength;
        renderBindings_.terrainMaterialData->padding[2] = terrain.materialSkyFillStrength;
        renderBindings_.terrainMaterialData->enableLighting =
            terrain.displayMode == TerrainDisplayMode::kUnlit ? 0 : 1;
        renderBindings_.terrainMaterialData->shininess = terrain.materialSpecularStrength;
        renderBindings_.terrainMaterialData->environmentCoefficient = terrain.materialStrataStrength;
        renderBindings_.terrainMaterialData->specularMode = 1;
        renderBindings_.terrainMaterialData->padding2[0] = terrain.materialRimLightStrength;
        renderBindings_.terrainMaterialData->padding2[1] = terrain.materialMicroDetailStrength;
        renderBindings_.terrainMaterialData->padding2[2] = terrain.useDetailTextureCache ? 1.0f : 0.0f;
        renderBindings_.terrainMaterialData->padding2[3] = terrain.materialDetailCacheScale;
        renderBindings_.terrainMaterialData->padding2[4] = terrain.materialDetailTileWorldSize;
        renderBindings_.terrainMaterialData->padding2[5] = terrain.materialDetailNearScale;
        renderBindings_.terrainMaterialData->padding2[6] = terrain.materialDetailFarScale;
        renderBindings_.terrainMaterialData->padding2[7] = terrain.materialDetailDistanceBlend;
        renderBindings_.terrainMaterialData->padding2[8] = terrain.useDetailNormalMap ? 1.0f : 0.0f;
        renderBindings_.terrainMaterialData->padding2[9] = terrain.materialDetailNormalMapStrength;
        renderBindings_.terrainMaterialData->padding2[10] = terrain.materialDetailHybridBlend;
        renderBindings_.terrainMaterialData->padding2[11] = terrain.invertDetailNormalY ? 1.0f : 0.0f;
        renderBindings_.terrainMaterialData->padding2[12] =
            terrain.displayMode == TerrainDisplayMode::kDetailNormal ? 1.0f : 0.0f;
        renderBindings_.terrainMaterialData->padding2[13] = terrain.materialStrataBreakupStrength;
        renderBindings_.terrainMaterialData->padding2[14] = terrain.materialFloorSandShadowStrength;
        renderBindings_.terrainMaterialData->padding2[15] = terrain.materialBacklightRimBoost;
        renderBindings_.terrainMaterialData->uvTransform = ge3::MakeIdentity4x4();
        courseMeshRenderQueue_.SyncStartupRearMaterial(*renderBindings_.terrainMaterialData);
    }
}

#pragma once
#include <d3d12.h>
#include <wrl/client.h>

namespace ge3::graphics {

Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureResourceResolution(Microsoft::WRL::ComPtr<ID3D12Device> device, UINT width, UINT height, DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM);
//ComPtr<ID3D12Resource> CreateUploadHeap(ComPtr<ID3D12Device> device, UINT64 uploadBufferSize);
void CreateTextureSRV(Microsoft::WRL::ComPtr<ID3D12Device> device, Microsoft::WRL::ComPtr<ID3D12Resource> texture, D3D12_CPU_DESCRIPTOR_HANDLE srvHandle);
Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureWithUAV(Microsoft::WRL::ComPtr<ID3D12Device> device, UINT width, UINT height, DXGI_FORMAT format);

} // namespace ge3::graphics

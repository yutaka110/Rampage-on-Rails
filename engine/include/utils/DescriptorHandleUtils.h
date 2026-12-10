#pragma once
#include <d3d12.h>
#include <wrl.h>

namespace ge3::graphics {

inline D3D12_CPU_DESCRIPTOR_HANDLE CPUHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT stride, UINT index);


inline D3D12_GPU_DESCRIPTOR_HANDLE GPUHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT stride, UINT index);

} // namespace ge3::graphics

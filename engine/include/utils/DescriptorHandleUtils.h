#pragma once
#include <d3d12.h>
#include <wrl.h>

namespace ge3::graphics {

inline D3D12_CPU_DESCRIPTOR_HANDLE GetCpuDescriptorHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT descriptorStride, UINT descriptorIndex);


inline D3D12_GPU_DESCRIPTOR_HANDLE GetGpuDescriptorHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT descriptorStride, UINT descriptorIndex);

} // namespace ge3::graphics

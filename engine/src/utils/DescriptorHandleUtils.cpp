
#include <d3d12.h>
#include <wrl.h>
#include "utils/DescriptorHandleUtils.h"

namespace ge3::graphics {

inline D3D12_CPU_DESCRIPTOR_HANDLE GetCpuDescriptorHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT descriptorStride, UINT descriptorIndex)
{
    auto handle = heap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(descriptorStride) * descriptorIndex;
    return handle;
}

inline D3D12_GPU_DESCRIPTOR_HANDLE GetGpuDescriptorHandle(
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap,
    UINT descriptorStride, UINT descriptorIndex)
{
    auto handle = heap->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<UINT64>(descriptorStride) * descriptorIndex;
    return handle;
}

} // namespace ge3::graphics

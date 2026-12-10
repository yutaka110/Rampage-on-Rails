#pragma once
#pragma once
#include <wrl/client.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <vector>
#include <Windows.h>

namespace ge3::core { class Device; }

namespace ge3::graphics {

    class SwapChain {
    public:
        bool Create(ge3::core::Device& dev, HWND hwnd, UINT width, UINT height, UINT bufferCount = 2);
        void Resize(ge3::core::Device& dev, UINT width, UINT height);
        HRESULT Present(ge3::core::Device& dev, UINT syncInterval = 1);
        bool SetMaximumFrameLatency(UINT maxLatency);

        UINT CurrentIndex() const { return swapChain_->GetCurrentBackBufferIndex(); }
        UINT BufferCount()  const { return static_cast<UINT>(backBuffers_.size()); }
        bool AllowsTearing() const { return allowTearing_; }

        ID3D12Resource* BackBuffer(UINT i) const { return backBuffers_[i].Get(); }
        D3D12_CPU_DESCRIPTOR_HANDLE   RTV(UINT i)        const { return rtvHandles_[i]; }
        ID3D12DescriptorHeap* RtvHeap()          const { return rtvHeap_.Get(); }

    private:
        void CreateRTVs(ge3::core::Device& dev);
        void ReleaseBuffers();

    private:
        Microsoft::WRL::ComPtr<IDXGISwapChain3>          swapChain_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>     rtvHeap_;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> backBuffers_;
        std::vector<D3D12_CPU_DESCRIPTOR_HANDLE>         rtvHandles_;
        DXGI_FORMAT format_ = DXGI_FORMAT_R8G8B8A8_UNORM;
        UINT bufferCount_ = 2;
        bool allowTearing_ = false;
    };

} // namespace ge3::graphics

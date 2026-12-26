// Direct3D 11 devices for the tests of the video decoder on Windows: what DecoderOptions::gpuDevice may give, good and
// bad.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <wrl/client.h> // Microsoft::WRL::ComPtr only

export module imlui.test.gpu_device;

import std;

export namespace imlui::test {

/// Windows' own driver, which draws on the CPU; an ID3D11Device with a reference of the caller's, nullptr when there is
/// none.
[[nodiscard]] void* basicDriverDevice();
/// The GPU's, not made for video.
[[nodiscard]] void* plainDevice();

/// The GPU's, which can be lost for good, as by a driver's update: Direct3D 11 over a Direct3D 12 device, whose
/// RemoveDevice() is the one way for a program to lose its own.
class LosableDevice {
public:
    LosableDevice();
    /// False where Windows or the GPU can't do this.
    [[nodiscard]] bool made() const { return m_device != nullptr; }
    /// With a reference of the caller's.
    [[nodiscard]] void* device() const;
    void lose();
    /// References to it but this object's own.
    [[nodiscard]] unsigned long otherReferences() const;

private:
    Microsoft::WRL::ComPtr<ID3D12Device5> m_under;
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
};

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

using Microsoft::WRL::ComPtr;

void* deviceOf(D3D_DRIVER_TYPE driver) {
    ID3D11Device* device = nullptr;
    (void)D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    return device;
}

} // namespace

void* basicDriverDevice() { return deviceOf(D3D_DRIVER_TYPE_WARP); }
void* plainDevice() { return deviceOf(D3D_DRIVER_TYPE_HARDWARE); }

LosableDevice::LosableDevice() {
    // Direct3D 12 has one device for a GPU in a process: a lost one is given again while anything still holds it, as
    // Media Foundation's threads do for a moment.
    for (int i = 0; i < 300 && !m_device; ++i) {
        ComPtr<ID3D12CommandQueue> queue;
        const D3D12_COMMAND_QUEUE_DESC plain{};
        const HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device5,
                                             reinterpret_cast<void**>(m_under.ReleaseAndGetAddressOf()));
        if (FAILED(hr) && hr != DXGI_ERROR_DEVICE_REMOVED) return;
        if (m_under && SUCCEEDED(m_under->CreateCommandQueue(&plain, IID_ID3D12CommandQueue,
                                                             reinterpret_cast<void**>(queue.GetAddressOf())))) {
            IUnknown* queues = queue.Get();
            (void)D3D11On12CreateDevice(m_under.Get(), D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0, &queues, 1, 0,
                                        &m_device, nullptr, nullptr);
        }
        if (m_device || (m_under && SUCCEEDED(m_under->GetDeviceRemovedReason()))) return;
        queue.Reset();
        m_under.Reset();
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
}

void* LosableDevice::device() const {
    if (m_device) m_device->AddRef();
    return m_device.Get();
}

void LosableDevice::lose() { m_under->RemoveDevice(); }

unsigned long LosableDevice::otherReferences() const {
    m_device->AddRef();
    return m_device->Release() - 1;
}

} // namespace imlui::test

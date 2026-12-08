// A real loss of the Direct3D 12 device, for the smoke host (smoke.device_removed): what a driver update, a GPU reset
// (TDR) or an unplugged GPU does to an app, without any of them.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#endif

export module smoke.device_removal;

import std;

export namespace smoke {

/// Removes the process's Direct3D 12 devices (ID3D12Device5::RemoveDevice) and returns how many. A process has one
/// device per adapter, whoever asks for it, so SDL's is one of them. 0 elsewhere.
int removeDirect3D12Devices();

} // namespace smoke

module :private;

namespace smoke {

#if defined(_WIN32)

int removeDirect3D12Devices() {
    using Microsoft::WRL::ComPtr;
    // The interfaces' ids, by hand: IID_PPV_ARGS needs __uuidof, a language extension.
    constexpr GUID factoryId{0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
    constexpr GUID device5Id{0x8b4f173b, 0x2fea, 0x4b80, {0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d}};
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(factoryId, reinterpret_cast<void**>(factory.GetAddressOf())))) return 0;
    int removed = 0;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf())); ++i) {
        ComPtr<ID3D12Device5> device;
        if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, device5Id,
                                     reinterpret_cast<void**>(device.GetAddressOf()))))
            continue;
        device->RemoveDevice();
        ++removed;
    }
    return removed;
}

#else

int removeDirect3D12Devices() { return 0; }

#endif

} // namespace smoke

module;
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")
export module win.WGCScreenCapture;
import win.ScreenCapture;
import buffer.FrameBuffer;
import buffer.TripleBuffer;
import util.Logger;

using Microsoft::WRL::ComPtr;
using winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame;
using winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
using winrt::Windows::Graphics::Capture::GraphicsCaptureItem;
using winrt::Windows::Graphics::Capture::GraphicsCaptureSession;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;

namespace wgc_detail {
struct GlobalState {
    std::mutex initMutex;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::mutex contextMutex;
};

inline GlobalState& globalState() {
    static GlobalState state;
    return state;
}

inline HRESULT createStagingTexture(ID3D11Device* device, const int width, const int height,
                                    ComPtr<ID3D11Texture2D>& out) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    out.Reset();
    return device->CreateTexture2D(&desc, nullptr, out.GetAddressOf());
}

struct FrameGuard {
    Direct3D11CaptureFrame frame{ nullptr };

    ~FrameGuard() {
        close();
    }

    void close() {
        if (frame) {
            frame.Close();
            frame = nullptr;
        }
    }
};
}

export class WGCScreenCapture final : public ScreenCapture {
    enum class State {
        Uninitialized,
        Idle,
        Starting,
        Running,
        Closed,
        Disposed
    };

    State state_ = State::Uninitialized;
    std::mutex mtx_;
    std::condition_variable cv_;
    std::thread worker_;
    std::unique_ptr<TripleBuffer> tripleBuffer_;
    int width_ = 0;
    int height_ = 0;
    bool initialized_ = false;
    bool acquired_ = false;
    bool pendingSizeAck_ = false;
    bool validFrame_ = false;
    std::atomic<bool> stopRequested_{ false };
    std::atomic<bool> targetClosed_{ false };

public:
    WGCScreenCapture() = default;

    ~WGCScreenCapture() override {
        dispose();
    }

    /**
     * 进程级全局初始化（D3D11 设备/上下文），可重复调用；
     * 硬件设备创建失败会自动回滚并回退到 WARP 软件设备。
     */
    static bool initializeGlobal() {
        auto& g = wgc_detail::globalState();
        std::lock_guard lock(g.initMutex);
        if (g.device && g.context) {
            return true;
        }

        auto tryCreate = [&](const D3D_DRIVER_TYPE type) -> bool {
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> context;
            const HRESULT hr = D3D11CreateDevice(
                nullptr, type, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                nullptr, 0, D3D11_SDK_VERSION,
                device.GetAddressOf(), nullptr, context.GetAddressOf());
            if (FAILED(hr) || !device || !context) {
                return false;
            }
            g.device = device;
            g.context = context;
            return true;
        };

        if (tryCreate(D3D_DRIVER_TYPE_HARDWARE)) {
            return true;
        }
        // 回滚硬件尝试的残留
        g.device.Reset();
        g.context.Reset();

        if (tryCreate(D3D_DRIVER_TYPE_WARP)) {
            Log::warn("WGC global init fallback to WARP software device");
            return true;
        }
        g.device.Reset();
        g.context.Reset();

        Log::error("WGC global init failed: hardware and WARP device creation both failed");
        return false;
    }

    /**
     * 释放全局设备，需保证此时没有捕获实例正在运行
     */
    static void shutdownGlobal() {
        auto& g = wgc_detail::globalState();
        std::lock_guard lock(g.initMutex);
        g.context.Reset();
        g.device.Reset();
    }

    bool initialize() override {
        if (!initializeGlobal()) {
            return false;
        }
        std::lock_guard lock(mtx_);
        if (state_ == State::Disposed) {
            return false;
        }
        if (initialized_) {
            return true;
        }
        initialized_ = true;
        if (state_ == State::Uninitialized) {
            state_ = State::Idle;
        }
        return true;
    }

    bool startWindowCapture(HWND hwnd) override {
        return launch(false, hwnd, 0);
    }

    bool startScreenCapture(int idx) override {
        return launch(true, nullptr, idx);
    }

    bool stop() override {
        {
            std::lock_guard lock(mtx_);
            if (state_ != State::Running && state_ != State::Closed) {
                return false;
            }
            stopRequested_.store(true);
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        {
            std::lock_guard lock(mtx_);
            if (state_ == State::Running || state_ == State::Closed) {
                state_ = State::Idle;
            }
            stopRequested_.store(false);
            validFrame_ = false;
            pendingSizeAck_ = false;
            cv_.notify_all();
        }
        return true;
    }

    CaptureResult getFrame(const FrameBuffer*& frame) override {
        frame = nullptr;
        std::unique_lock lock(mtx_);
        if (state_ != State::Running) {
            return state_ == State::Closed ? CaptureResult::CLOSED : CaptureResult::INVALID_STATUS;
        }
        if (acquired_) {
            return CaptureResult::INVALID_STATUS;
        }
        if (pendingSizeAck_) {
            return CaptureResult::RESOLUTION_CHANGE;
        }

        // 当前尺寸的首帧到达前阻塞等待
        while (state_ == State::Running && !validFrame_ && !pendingSizeAck_) {
            cv_.wait(lock);
        }
        if (state_ != State::Running) {
            return state_ == State::Closed ? CaptureResult::CLOSED : CaptureResult::INVALID_STATUS;
        }
        if (pendingSizeAck_) {
            return CaptureResult::RESOLUTION_CHANGE;
        }

        bool isNew = false;
        FrameBuffer* fb = tripleBuffer_->getDisplayBuffer(&isNew);
        if (!fb) {
            return CaptureResult::INVALID_STATUS;
        }
        if (!isNew) {
            return CaptureResult::OLD_FRAME;
        }
        acquired_ = true;
        frame = fb;
        return CaptureResult::SUCCESS;
    }

    bool releaseFrame() override {
        std::lock_guard lock(mtx_);
        if (!acquired_ || !tripleBuffer_) {
            return false;
        }
        tripleBuffer_->releaseDisplayBuffer();
        acquired_ = false;
        cv_.notify_all();
        return true;
    }

    bool getSize(int& width, int& height) override {
        std::lock_guard lock(mtx_);
        if (state_ != State::Running || width_ <= 0 || height_ <= 0) {
            return false;
        }
        width = width_;
        height = height_;
        pendingSizeAck_ = false;
        return true;
    }

    bool dispose() override {
        {
            std::lock_guard lock(mtx_);
            if (state_ == State::Disposed) {
                return true;
            }
            stopRequested_.store(true);
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        {
            std::lock_guard lock(mtx_);
            state_ = State::Disposed;
            initialized_ = false;
            validFrame_ = false;
            pendingSizeAck_ = false;
            if (!acquired_) {
                tripleBuffer_.reset();
            }
            cv_.notify_all();
        }
        return true;
    }

private:
    bool launch(const bool monitorMode, const HWND hwnd, const int monitorIndex) {
        {
            std::unique_lock lock(mtx_);
            if (state_ == State::Disposed || !initialized_) {
                return false;
            }
            if (state_ == State::Starting || state_ == State::Running) {
                return false;
            }
            if (acquired_) {
                return false;
            }
            if (worker_.joinable()) {
                state_ = State::Starting;
                std::thread old = std::move(worker_);
                lock.unlock();
                old.join();
                lock.lock();
            }
            stopRequested_.store(false);
            targetClosed_.store(false);
            pendingSizeAck_ = false;
            validFrame_ = false;
            width_ = 0;
            height_ = 0;
            tripleBuffer_.reset();
            state_ = State::Starting;
        }

        auto promise = std::make_shared<std::promise<bool>>();
        auto future = promise->get_future();
        try {
            worker_ = std::thread([this, monitorMode, hwnd, monitorIndex, promise]() {
                workerMain(monitorMode, hwnd, monitorIndex, promise);
            });
        } catch (...) {
            std::lock_guard lock(mtx_);
            state_ = State::Idle;
            return false;
        }

        bool ok = false;
        try {
            ok = future.get();
        } catch (...) {
            ok = false;
        }
        if (!ok) {
            if (worker_.joinable()) {
                worker_.join();
            }
            std::lock_guard lock(mtx_);
            if (state_ == State::Starting || state_ == State::Running) {
                state_ = State::Idle;
            }
            return false;
        }
        return true;
    }

    void workerMain(const bool monitorMode, const HWND hwnd, const int monitorIndex,
                    std::shared_ptr<std::promise<bool>> ready) {
        auto signal = [&](const bool ok) {
            if (ready) {
                try {
                    ready->set_value(ok);
                } catch (...) {
                }
                ready.reset();
            }
        };

        auto setEndState = [&](const bool wasStarted) {
            std::lock_guard lock(mtx_);
            if (!wasStarted || stopRequested_.load()) {
                state_ = State::Idle;
            } else {
                state_ = State::Closed;
            }
            validFrame_ = false;
            pendingSizeAck_ = false;
            cv_.notify_all();
        };

        bool apartmentReady = false;
        bool started = false;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            apartmentReady = true;

            if (!GraphicsCaptureSession::IsSupported()) {
                throw winrt::hresult_error(E_FAIL);
            }

            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> context;
            {
                auto& g = wgc_detail::globalState();
                std::lock_guard lock(g.initMutex);
                device = g.device;
                context = g.context;
            }
            if (!device || !context) {
                throw winrt::hresult_error(E_UNEXPECTED);
            }

            ComPtr<IDXGIDevice> dxgiDevice;
            winrt::check_hresult(device.As(&dxgiDevice));

            ComPtr<::IInspectable> inspectable;
            winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
                dxgiDevice.Get(), inspectable.GetAddressOf()));

            IDirect3DDevice winrtDev{ nullptr };
            winrt::check_hresult(inspectable->QueryInterface(
                winrt::guid_of<IDirect3DDevice>(),
                reinterpret_cast<void**>(winrt::put_abi(winrtDev))));

            GraphicsCaptureItem item{ nullptr };
            auto interop = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
            if (monitorMode) {
                struct MonitorSearch {
                    int target;
                    int current;
                    HMONITOR found;
                } search{ monitorIndex, 0, nullptr };

                EnumDisplayMonitors(nullptr, nullptr,
                    [](const HMONITOR monitor, HDC, LPRECT, const LPARAM lp) -> BOOL {
                        auto* s = reinterpret_cast<MonitorSearch*>(lp);
                        if (s->current == s->target) {
                            s->found = monitor;
                            return FALSE;
                        }
                        ++s->current;
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&search));

                if (!search.found) {
                    throw winrt::hresult_error(E_INVALIDARG);
                }
                winrt::check_hresult(interop->CreateForMonitor(
                    search.found, winrt::guid_of<GraphicsCaptureItem>(),
                    reinterpret_cast<void**>(winrt::put_abi(item))));
            } else {
                if (!hwnd || !IsWindow(hwnd)) {
                    throw winrt::hresult_error(E_INVALIDARG);
                }
                winrt::check_hresult(interop->CreateForWindow(
                    hwnd, winrt::guid_of<GraphicsCaptureItem>(),
                    reinterpret_cast<void**>(winrt::put_abi(item))));
            }
            if (!item) {
                throw winrt::hresult_error(E_UNEXPECTED);
            }

            const auto initialSize = item.Size();
            if (initialSize.Width <= 0 || initialSize.Height <= 0) {
                throw winrt::hresult_error(E_INVALIDARG);
            }
            int curW = initialSize.Width;
            int curH = initialSize.Height;

            auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
                winrtDev, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, initialSize);
            auto session = pool.CreateCaptureSession(item);

            auto closedRevoker = item.Closed(winrt::auto_revoke,
                [this](const GraphicsCaptureItem&, const winrt::Windows::Foundation::IInspectable&) {
                    targetClosed_.store(true);
                    cv_.notify_all();
                });

            ComPtr<ID3D11Texture2D> staging;
            winrt::check_hresult(wgc_detail::createStagingTexture(device.Get(), curW, curH, staging));

            auto tb = std::make_unique<TripleBuffer>(curW, curH);
            session.StartCapture();
            {
                std::lock_guard lock(mtx_);
                tripleBuffer_ = std::move(tb);
                width_ = curW;
                height_ = curH;
                pendingSizeAck_ = true;
                validFrame_ = false;
                state_ = State::Running;
                cv_.notify_all();
            }
            started = true;
            signal(true);

            while (!stopRequested_.load() && !targetClosed_.load()) {
                wgc_detail::FrameGuard holder;
                holder.frame = pool.TryGetNextFrame();
                if (!holder.frame) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    continue;
                }

                const auto frameSize = holder.frame.ContentSize();
                if (frameSize.Width <= 0 || frameSize.Height <= 0) {
                    holder.close();
                    continue;
                }

                if (frameSize.Width != curW || frameSize.Height != curH) {
                    holder.close();
                    const int newW = frameSize.Width;
                    const int newH = frameSize.Height;

                    std::unique_lock lock(mtx_);
                    curW = newW;
                    curH = newH;
                    width_ = newW;
                    height_ = newH;
                    pendingSizeAck_ = true;
                    validFrame_ = false;
                    cv_.notify_all();

                    cv_.wait_for(lock, std::chrono::milliseconds(5), [&] {
                        return !acquired_ || stopRequested_.load() || targetClosed_.load();
                    });
                    if (stopRequested_.load() || targetClosed_.load()) {
                        break;
                    }

                    pool.Recreate(winrtDev, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, frameSize);
                    winrt::check_hresult(wgc_detail::createStagingTexture(device.Get(), curW, curH, staging));
                    if (tripleBuffer_) {
                        tripleBuffer_->resize(curW, curH);
                    }
                    continue;
                }

                auto access = holder.frame.Surface().as<
                    ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                ComPtr<ID3D11Texture2D> tex;
                winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(tex.GetAddressOf())));

                {
                    auto& g = wgc_detail::globalState();
                    std::lock_guard ctxLock(g.contextMutex);
                    context->CopyResource(staging.Get(), tex.Get());
                    holder.close();

                    D3D11_MAPPED_SUBRESOURCE mapped{};
                    winrt::check_hresult(context->Map(
                        staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));

                    struct UnmapGuard {
                        ID3D11DeviceContext* ctx;
                        ID3D11Texture2D* tex;
                        ~UnmapGuard() {
                            if (ctx && tex) {
                                ctx->Unmap(tex, 0);
                            }
                        }
                    } unmapper{ context.Get(), staging.Get() };

                    FrameBuffer* renderBuffer = tripleBuffer_ ? tripleBuffer_->getRenderBuffer() : nullptr;
                    if (!renderBuffer) {
                        throw winrt::hresult_error(E_UNEXPECTED);
                    }
                    const int rowBytes = curW * 4;
                    uint8_t* dst = renderBuffer->getBuffer();
                    const auto* src = static_cast<const uint8_t*>(mapped.pData);
                    for (int y = 0; y < curH; ++y) {
                        std::memcpy(
                            dst + static_cast<size_t>(y) * static_cast<size_t>(rowBytes),
                            src + static_cast<size_t>(y) * static_cast<size_t>(mapped.RowPitch),
                            static_cast<size_t>(rowBytes));
                    }
                }

                if (tripleBuffer_) {
                    tripleBuffer_->commit();
                    std::lock_guard lock(mtx_);
                    validFrame_ = true;
                    cv_.notify_all();
                }
            }

            closedRevoker.revoke();
            session.Close();
            pool.Close();
            setEndState(true);
        } catch (const winrt::hresult_error& e) {
            Log::error("WGC worker failed: HRESULT %d",
                       static_cast<int>(static_cast<HRESULT>(e.code())));
            setEndState(started);
            if (!started) {
                signal(false);
            }
        } catch (const std::exception& e) {
            Log::error("WGC worker failed: %s", e.what());
            setEndState(started);
            if (!started) {
                signal(false);
            }
        } catch (...) {
            Log::error("WGC worker failed: unknown error");
            setEndState(started);
            if (!started) {
                signal(false);
            }
        }

        if (apartmentReady) {
            winrt::uninit_apartment();
        }
    }
};

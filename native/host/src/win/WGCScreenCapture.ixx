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

// 保持一个常驻 MTA 线程存活到进程退出。
// 如果进程里最后一个 MTA 线程退出（RoUninitialize），WinRT 套间会被销毁，
// 之后新的线程再次 init_apartment 并创建捕获会话可能失败或被置为 RPC_E_CHANGED_MODE。
inline void ensureProcessApartment() {
    static std::once_flag once;
    std::call_once(once, [] {
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::thread([ready] {
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            } catch (...) {
            }
            if (ready) {
                SetEvent(ready);
            }
            // 阻塞到进程结束，保持 MTA 存活（ready 事件句柄随之留给进程生命周期，不关闭以避免竞态）
            WaitForSingleObject(GetCurrentProcess(), INFINITE);
        }).detach();
        if (ready) {
            WaitForSingleObject(ready, 5000);
        }
    });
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

    State state = State::Uninitialized;
    std::mutex mtx;
    std::condition_variable cv;
    std::thread worker;
    std::unique_ptr<TripleBuffer> tripleBuffer;
    int width = 0;
    int height = 0;
    // 窗口模式下捕获的目标窗口句柄；显示器模式为 nullptr
    HWND captureHwnd = nullptr;
    bool initialized = false;
    bool acquired = false;
    bool validFrame = false;
    std::atomic<bool> stopRequested{ false };
    std::atomic<bool> targetClosed{ false };

    bool isTargetGone() const noexcept {
        if (targetClosed.load()) return true;
        return captureHwnd != nullptr && IsWindow(captureHwnd) == FALSE;
    }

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
        wgc_detail::ensureProcessApartment();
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
        std::lock_guard lock(mtx);
        if (state == State::Disposed) {
            return false;
        }
        if (initialized) {
            return true;
        }
        initialized = true;
        if (state == State::Uninitialized) {
            state = State::Idle;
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
            std::lock_guard lock(mtx);
            if (state != State::Running && state != State::Closed) {
                return false;
            }
            stopRequested.store(true);
        }
        cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        {
            std::lock_guard lock(mtx);
            if (state == State::Running || state == State::Closed) {
                state = State::Idle;
            }
            stopRequested.store(false);
            validFrame = false;
            cv.notify_all();
        }
        return true;
    }

    const FrameBuffer* getFrame(CaptureResult& result) override {
        std::unique_lock lock(mtx);
        if (acquired) {
            result = CaptureResult::INVALID_STATUS;
            return nullptr;
        }
        // 目标窗口已销毁则直接报告关闭，不等待采集线程/事件通知
        if (captureHwnd != nullptr && IsWindow(captureHwnd) == FALSE) {
            targetClosed.store(true);
            result = CaptureResult::CLOSED;
            lock.unlock();
            cv.notify_all();
            return nullptr;
        }

        // 非阻塞：首帧未到达时返回 OLD_FRAME，由客户端继续轮询
        if (state != State::Running) {
            result = state == State::Closed ? CaptureResult::CLOSED : CaptureResult::INVALID_STATUS;
            return nullptr;
        }
        if (!validFrame) {
            result = CaptureResult::OLD_FRAME;
            return nullptr;
        }

        bool isNew = false;
        FrameBuffer* fb = tripleBuffer->getDisplayBuffer(&isNew);
        if (!fb) {
            result = CaptureResult::INVALID_STATUS;
            return nullptr;
        }
        if (!isNew) {
            result = CaptureResult::OLD_FRAME;
            return nullptr;
        }
        acquired = true;
        result = CaptureResult::SUCCESS;
        return fb;
    }

    bool releaseFrame() override {
        std::lock_guard lock(mtx);
        if (!acquired || !tripleBuffer) {
            return false;
        }
        tripleBuffer->releaseDisplayBuffer();
        acquired = false;
        cv.notify_all();
        return true;
    }

    bool getSize(int& outWidth, int& outHeight) override {
        std::lock_guard lock(mtx);
        if (state != State::Running || width <= 0 || height <= 0) {
            return false;
        }
        outWidth = width;
        outHeight = height;
        return true;
    }

    bool dispose() override {
        {
            std::lock_guard lock(mtx);
            if (state == State::Disposed) {
                return true;
            }
            stopRequested.store(true);
        }
        cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        {
            std::lock_guard lock(mtx);
            state = State::Disposed;
            initialized = false;
            validFrame = false;
            if (!acquired) {
                tripleBuffer.reset();
            }
            cv.notify_all();
        }
        return true;
    }

private:
    bool launch(const bool monitorMode, const HWND hwnd, const int monitorIndex) {
        {
            std::unique_lock lock(mtx);
            if (state == State::Disposed || !initialized) {
                return false;
            }
            if (state == State::Starting || state == State::Running) {
                return false;
            }
            if (acquired) {
                return false;
            }
            if (worker.joinable()) {
                state = State::Starting;
                std::thread old = std::move(worker);
                lock.unlock();
                old.join();
                lock.lock();
            }
            stopRequested.store(false);
            targetClosed.store(false);
            validFrame = false;
            width = 0;
            height = 0;
            captureHwnd = monitorMode ? nullptr : hwnd;
            tripleBuffer.reset();
            state = State::Starting;
        }

        auto promise = std::make_shared<std::promise<bool>>();
        auto future = promise->get_future();
        try {
            worker = std::thread([this, monitorMode, hwnd, monitorIndex, promise]() {
                workerMain(monitorMode, hwnd, monitorIndex, promise);
            });
        } catch (...) {
            std::lock_guard lock(mtx);
            state = State::Idle;
            return false;
        }

        bool ok = false;
        try {
            ok = future.get();
        } catch (...) {
            ok = false;
        }
        if (!ok) {
            if (worker.joinable()) {
                worker.join();
            }
            std::lock_guard lock(mtx);
            if (state == State::Starting || state == State::Running) {
                state = State::Idle;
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
            std::lock_guard lock(mtx);
            if (!wasStarted || stopRequested.load()) {
                state = State::Idle;
            } else {
                state = State::Closed;
            }
            validFrame = false;
            cv.notify_all();
        };

        bool apartmentReady = false;
        bool started = false;
        const char* stage = "init_apartment";
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            apartmentReady = true;

            stage = "check_supported";
            if (!GraphicsCaptureSession::IsSupported()) {
                throw winrt::hresult_error(E_FAIL);
            }

            stage = "acquire_d3d_device";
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

            stage = "create_winrt_device";
            ComPtr<IDXGIDevice> dxgiDevice;
            winrt::check_hresult(device.As(&dxgiDevice));

            ComPtr<::IInspectable> inspectable;
            winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
                dxgiDevice.Get(), inspectable.GetAddressOf()));

            IDirect3DDevice winrtDev{ nullptr };
            winrt::check_hresult(inspectable->QueryInterface(
                winrt::guid_of<IDirect3DDevice>(),
                reinterpret_cast<void**>(winrt::put_abi(winrtDev))));

            stage = "create_capture_item";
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

            stage = "create_frame_pool";
            auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
                winrtDev, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, initialSize);
            stage = "create_capture_session";
            auto session = pool.CreateCaptureSession(item);

            auto closedRevoker = item.Closed(winrt::auto_revoke,
                [this](const GraphicsCaptureItem&, const winrt::Windows::Foundation::IInspectable&) {
                    {
                        // 与 cv.wait 共用锁，避免丢失唤醒
                        std::lock_guard lock(mtx);
                        targetClosed.store(true);
                    }
                    cv.notify_all();
                });

            stage = "create_staging_texture";
            ComPtr<ID3D11Texture2D> staging;
            winrt::check_hresult(wgc_detail::createStagingTexture(device.Get(), curW, curH, staging));

            auto tb = std::make_unique<TripleBuffer>(curW, curH);
            stage = "start_capture";
            session.StartCapture();
            {
                std::lock_guard lock(mtx);
                tripleBuffer = std::move(tb);
                width = curW;
                height = curH;
                validFrame = false;
                state = State::Running;
                cv.notify_all();
            }
            started = true;
            signal(true);

            while (!stopRequested.load() && !isTargetGone()) {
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

                    {
                        std::unique_lock lock(mtx);
                        curW = newW;
                        curH = newH;
                        width = newW;
                        height = newH;
                        validFrame = false;
                        cv.notify_all();

                        cv.wait(lock, [&] {
                            return !acquired || stopRequested.load() || isTargetGone();
                        });
                        if (stopRequested.load() || isTargetGone()) {
                            break;
                        }
                    }

                    // 重建帧池等操作不持有 mtx，避免阻塞 getFrame/dispose
                    pool.Recreate(winrtDev, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, frameSize);
                    winrt::check_hresult(wgc_detail::createStagingTexture(device.Get(), curW, curH, staging));
                    if (tripleBuffer) {
                        tripleBuffer->resize(curW, curH);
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

                    FrameBuffer* renderBuffer = tripleBuffer ? tripleBuffer->getRenderBuffer() : nullptr;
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

                if (tripleBuffer) {
                    tripleBuffer->commit();
                    std::lock_guard lock(mtx);
                    validFrame = true;
                    cv.notify_all();
                }
            }

            closedRevoker.revoke();
            session.Close();
            pool.Close();
            Log::info("WGC capture loop ended (stop=%b closed=%b)", stopRequested.load(), isTargetGone());
            setEndState(true);
        } catch (const winrt::hresult_error& e) {
            Log::error("WGC worker failed at %s: HRESULT %d", stage,
                       static_cast<int>(static_cast<HRESULT>(e.code())));
            setEndState(started);
            if (!started) {
                signal(false);
            }
        } catch (const std::exception& e) {
            Log::error("WGC worker failed at %s: %s", stage, e.what());
            setEndState(started);
            if (!started) {
                signal(false);
            }
        } catch (...) {
            Log::error("WGC worker failed at %s: unknown error", stage);
            setEndState(started);
            if (!started) {
                signal(false);
            }
        }

        // 进程级 MTA 由常驻线程保活，这里只需归还当前线程的初始化引用，
        // 不会触发套间销毁，因此无需清空 C++/WinRT 的激活工厂缓存
        if (apartmentReady) {
            winrt::uninit_apartment();
        }
    }
};

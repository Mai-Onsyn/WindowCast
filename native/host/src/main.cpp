// ============================================================================
// main.cpp — Windows.Graphics.Capture (WGC) 抓取指定窗口的最小示例
// ============================================================================
//
// 编译（VS 开发者命令提示符；需要 Windows 10 SDK 10.0.18362+，自带 C++/WinRT 头文件）：
//   cl /utf-8 /std:c++20 /EHsc main.cpp
//   （C++/WinRT 在 C++17 下会包含已废弃的 <experimental/coroutine>，新版 MSVC STL 直接报错，
//     所以用 /std:c++20；若坚持 C++17 需加 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS）
//   （d3d11.lib / dxgi.lib / user32.lib / windowsapp.lib 已在源码里用 #pragma comment 链接）
//
// 运行：
//   程序内用 FindWindow 找标题为 "WorkBuddy" 的顶层窗口，每秒保存一帧，共 10 帧
//   （frame_000.bmp ~ frame_009.bmp），保存到当前工作目录。
//
// ============================================================================
// 一、整体数据流（封装前先看这个）
// ============================================================================
//
//   HWND（要抓的窗口）
//    │  IGraphicsCaptureItemInterop::CreateForWindow
//    ▼
//   GraphicsCaptureItem item         窗口级：代表"要抓哪个窗口"
//    │  pool.CreateCaptureSession(item)
//    ▼
//   GraphicsCaptureSession session   窗口会话级：控制开始/停止，以及光标/边框等开关
//    │  session.StartCapture()
//    ▼
//   Direct3D11CaptureFramePool pool  窗口会话级：接收并缓冲帧；绑定 设备+像素格式+buffer数+尺寸
//    │  pool.TryGetNextFrame()
//    ▼
//   Direct3D11CaptureFrame frame     帧级（临时）：一帧的句柄，必须在当帧 Close() 归还
//    │  frame.Surface() → IDirect3DDxgiInterfaceAccess → ID3D11Texture2D tex（GPU 纹理）
//    ▼  ctx->CopyResource
//   ID3D11Texture2D staging          尺寸级：GPU 可写、CPU 可读的暂存纹理（尺寸变了要重建）
//    │  ctx->Map(D3D11_MAP_READ)
//    ▼
//   D3D11_MAPPED_SUBRESOURCE m       帧级（临时）：CPU 指针 pData + 行跨度 RowPitch
//    │  SaveBMP / memcpy / 编码 / 写共享内存 ...
//    ▼
//   你的数据（CPU 内存）
//
// 一句话理解 WGC：它不是"截图 API"，而是一条持续出帧的管道。
// 帧池里只有 2 块 GPU buffer 在轮转，你拿到 frame 后要么马上把内容拷走、要么 Close 归还；
// 拿着 frame 不还，池子很快就会"干涸"（TryGetNextFrame 一直返回 null）。
//
// ============================================================================
// 二、对象生命周期分类（封装时最重要的一张表）
// ============================================================================
//
// 类别         | 对象                          | 绑定关系                              | 创建 / 销毁时机
// -------------+-------------------------------+---------------------------------------+------------------------------------------
// 线程级       | COM 公寓 (init_apartment)     | 当前线程                               | 每个要调 WinRT 的线程调一次；线程退出自动释放
// 进程级(共享) | ID3D11Device dev              | 显卡 / 驱动                            | 启动时建一次，全局复用；DEVICE_REMOVED 时整体重建
// 进程级(共享) | ID3D11DeviceContext ctx       | dev 的立即上下文；【非线程安全】        | 随 dev；所有 CopyResource/Map 必须串行调用
// 进程级(共享) | IDirect3DDevice winrtDev      | dev（同一底层设备的 WinRT 包装）        | 随 dev；必须活得比所有 pool 久
// 进程级(共享) | IGraphicsCaptureItemInterop   | 无（无状态激活工厂）                    | 可全局缓存一次；不绑定窗口/设备
// 窗口级       | HWND hwnd                     | 目标窗口                               | 选定目标时 / 换目标时
// 窗口级       | GraphicsCaptureItem item      | hwnd（一个 item 只对应一个窗口/显示器）  | CreateForWindow 创建；窗口关闭或换目标时释放
// 窗口会话级   | GraphicsCaptureSession session| item + pool                            | StartCapture 前创建；停止时 Close()，关闭后不可重启
// 窗口会话级   | Direct3D11CaptureFramePool    | winrtDev + 像素格式 + buffer数 + 尺寸   | 与 session 配套；窗口关闭时 Close()；尺寸变化用 Recreate()
// 尺寸级       | ID3D11Texture2D staging       | dev + 当前尺寸 + 像素格式               | 尺寸变化时重建；平时每帧 Map/Unmap 反复复用
// 帧级(临时)   | Direct3D11CaptureFrame frame  | 占用 pool 的一个 buffer                 | TryGetNextFrame() 得到；当帧内必须 Close()
// 帧级(临时)   | IDirect3DDxgiInterfaceAccess  | frame.Surface()                        | 当帧内使用，随即释放
// 帧级(临时)   | ID3D11Texture2D tex           | frame 的底层纹理                        | 当帧内使用；frame.Close() 后内容不可依赖
// 帧级(临时)   | D3D11_MAPPED_SUBRESOURCE m    | staging 的一次映射                      | ctx->Map 到 ctx->Unmap 之间有效
// 示例逻辑     | idx / last                    | 无                                     | 仅用于"每秒存一帧"的节流，封装时按业务替换
//
// 记忆口诀：
//   * dev / ctx / winrtDev / interop  → 进程级，只建一次，别放进每个窗口对象里
//   * item / session / pool           → 窗口级，跟着"抓哪个窗口"走；换窗口整套重建
//   * pool 的尺寸、staging            → 尺寸级，窗口缩放时 Recreate / 重建，不要重建整个 session
//   * frame / access / tex / m        → 帧级，出了当帧就作废，绝对不能存到成员变量里
//
// ============================================================================
// 三、封装时的状态机与需要处理的事件
// ============================================================================
//
// 1) 窗口尺寸变化（用户拖拽改变窗口大小）
//    - 判断依据：每帧的 frame.ContentSize()（或轮询 item.Size()）与 pool 当前尺寸不一致。
//      item.Size() 是"查询时刻"的尺寸，不是常量；真正权威的是每帧的 ContentSize()。
//    - 处理：pool.Recreate(winrtDev, 像素格式, buffer数, newSize)
//            —— 同一个 pool 原地换 buffer，session 保持有效，不需要重建 item/session；
//            然后按 newSize 重建 staging（旧 staging 释放）。
//    - 注意：CopyResource 要求源/目标尺寸完全一致，staging 不跟着变会静默失败（黑帧/旧画面）。
//
// 2) 目标窗口被关闭 / 销毁
//    - 订阅 item.Closed 事件（C++/WinRT 里是 item.Closed({...})，返回 token 可用于 Revoke）。
//    - 触发后：session.Close() → pool.Close() → 释放 item → staging，然后通知上层"目标没了"。
//    - 之后 pool.TryGetNextFrame() 会一直返回 null（不会抛异常），所以要靠 Closed 事件或
//      定期 IsWindow(hwnd) 判断，别傻等。
//
// 3) 停止 / 重新开始抓同一个窗口
//    - session.Close() 之后 session 不可复用，必须 pool.CreateCaptureSession(item) 新建；
//      pool 本身可以保留（尺寸不变的话），也可以一起 Close 后重建。
//    - item 可以保留复用（同一个窗口），也可以释放后重新 CreateForWindow。
//
// 4) 设备丢失（驱动更新、GPU 重置、远程桌面切换等）
//    - 现象：D3D 调用返回 DXGI_ERROR_DEVICE_REMOVED / DEVICE_RESET，或 WinRT 调用抛异常。
//    - 处理：dev、ctx、winrtDev、所有 pool、staging、frame 全部作废，整体重建。
//      因为 pool 和资源都绑定在 dev 上，只重建其中一部分没有意义。
//
// 5) 封装推荐结构
//    CaptureEngine（进程级，单例或注入）：
//        ID3D11Device dev; ID3D11DeviceContext ctx;
//        IDirect3DDevice winrtDev;
//        com_ptr<IGraphicsCaptureItemInterop> interop;
//        Init() / Shutdown()
//    WindowCapture（窗口级，每个被捕获窗口一个实例）：
//        HWND hwnd;
//        GraphicsCaptureItem item;
//        GraphicsCaptureSession session;
//        Direct3D11CaptureFramePool pool;
//        SizeInt32 currentSize;
//        ComPtr<ID3D11Texture2D> staging;
//        event_token itemClosedToken;
//        Start(engine, hwnd) / OnResize(newSize) / Stop() / TryGrabFrame(out)
//    FrameData（帧级，按值/按需传递）：
//        由 Map 后的 pData + RowPitch 拷出来的 CPU 内存（或你自己的 GPU 纹理 / 编码器输入），
//        绝不要传递 frame 或 tex 本身。
//
// 6) 线程模型
//    - 每个要调用 WinRT API 的线程都应先调用一次 init_apartment()（已初始化过 COM 的线程
//      再调可能抛 RPC_E_CHANGED_MODE，库代码要能容忍或让宿主负责初始化）。
//    - CreateFreeThreaded 的帧池可以从任意线程轮询 TryGetNextFrame()，不依赖消息泵；
//      但 D3D11 立即上下文 ctx 不是线程安全的：CopyResource / Map / Unmap 必须串行
//      （固定在同一个采集线程，或自己加锁）。dev 本身创建资源是线程安全的，但也别混用。
//    - 如果改用普通 Create 帧池 + FrameArrived 事件，则要创建 DispatcherQueue / 消息循环，
//      事件在 UI 线程回调；本示例选了 FreeThreaded + 轮询，所以没这些负担。
//
// 7) 会话级开关（StartCapture 前后设置均可，按需）
//    - session.IsCursorCaptureEnabled(true/false)：帧里是否画入鼠标光标，默认 true（画入）。
//    - session.IsBorderRequired(false)：Win11 上关掉抓取时的黄色边框；需要系统版本支持，
//      且通常要先通过 GraphicsCaptureAccess.RequestAccessAsync(GraphicsCaptureAccessKind::Border)
//      拿到授权，否则调用可能抛异常（用 try/catch 包起来）。
//    - session.IncludeSecondaryWindows(true)：Win11 22H2+，同时抓取该窗口的弹出菜单/工具提示等。
//
// 8) 运行注意
//    - 必须在交互式桌面会话里运行；目标窗口必须可见且未最小化。
//    - WGC 抓的是目标窗口自身内容，不包含遮挡在它上面的其他窗口。
//    - 目标窗口若设置了 WDA_EXCLUDEFROMCAPTURE 或受保护内容，会抓不到（黑帧/报错）。
//    - Win11 上抓取期间目标窗口会出现黄色边框，这是系统默认行为。
//    - 抓取到的 BGRA8 帧 alpha 字节一般为 255；32bpp BMP 的 alpha 字节在部分查看器里会被
//      当作透明度处理，若遇到图片显示异常，保存前把每像素第 4 字节强制写 255 即可。
//
// ============================================================================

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

// interop / ABI 头文件（提供 IGraphicsCaptureItemInterop、IDirect3DDxgiInterfaceAccess、
// CreateDirect3D11DeviceFromDXGIDevice 等 C++/WinRT 投影里没有的接口）
//   - winrt/Windows.Graphics.Capture.h 只有 WinRT 投影类（item/pool/session），
//     "从 HWND 创建 item" 的接口只在 interop 头里；
//   - windows.graphics.directx.direct3d11.interop.h 里是普通 COM 风格的函数/接口，
//     需要和 C++/WinRT 投影配合使用。
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>

// 用 #pragma comment 让 MSVC 自动链接，省得命令行手写 /link 参数：
//   d3d11.lib     : D3D11CreateDevice、CreateDirect3D11DeviceFromDXGIDevice
//   dxgi.lib      : IDXGIDevice 相关
//   user32.lib    : FindWindow / IsWindow 等窗口 API
//   windowsapp.lib: C++/WinRT 的 WinRT 激活、RoInitialize 等（WinRT API 的统一导入库）
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")

// 注意必须写 winrt:: 前缀：interop 头文件在全局命名空间里也声明了
// ::Windows::Graphics::DirectX::Direct3D11（IDirect3DDxgiInterfaceAccess），
// 直接 using namespace Windows::... 会与 winrt::Windows 产生二义性。
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
using Microsoft::WRL::ComPtr;

// 把 BGRA 像素写成 32 位 BMP（自顶向下，无额外依赖）。
// 参数：
//   px    : Map 返回的 m.pData（CPU 可见内存，仅 Map~Unmap 期间有效）
//   w, h  : 图像宽高（像素）
//   pitch : 每行字节数，必须是 m.RowPitch 而不是 w*4
//           —— D3D 的 RowPitch 可能因驱动/对齐大于 w*4，必须逐行写 w*4 字节，不能整块 fwrite
//   path  : 输出文件路径
static bool SaveBMP(const void* px, int w, int h, int pitch, const char* path)
{
    if (!px || w <= 0 || h <= 0 || pitch < w * 4) return false;

    // BMP 每行按 4 字节对齐；32bpp 时每行正好 w*4，天然满足
    const DWORD rowBytes = static_cast<DWORD>(w) * 4u;

    BITMAPFILEHEADER fh{};   // 14 字节文件头
    BITMAPINFOHEADER ih{};   // 40 字节信息头
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;        // 负值 = 自顶向下存储（与 D3D 的行顺序一致，不用翻转）
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;                    // 不压缩
    ih.biSizeImage = rowBytes * static_cast<DWORD>(h);

    fh.bfType = 0x4D42;                           // "BM"
    fh.bfOffBits = sizeof(fh) + sizeof(ih);       // 像素数据起始偏移
    fh.bfSize = fh.bfOffBits + ih.biSizeImage;

    FILE* f = nullptr;
    if (fopen_s(&f, path, "wb") != 0 || !f) return false;

    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);

    // 逐行拷贝：跳过每行末尾 RowPitch 里的 padding
    const auto* src = static_cast<const unsigned char*>(px);
    for (int y = 0; y < h; ++y)
        fwrite(src + static_cast<size_t>(y) * static_cast<size_t>(pitch), 1, rowBytes, f);

    fclose(f);
    return true;
}

int main() {
    // FindWindow(nullptr, "WorkBuddy")：
    //   - 第一个参数 nullptr 表示不限制窗口类名；第二个参数是窗口标题，必须精确匹配；
    //   - 只查找顶层窗口；找不到返回 nullptr；同名窗口有多个时返回其中一个（不保证是你要的那个）。
    //   - 生产代码更可靠的做法：由调用方传入 HWND，或用 EnumWindows + GetWindowThreadProcessId
    //     按进程 PID / 类名筛选可见顶层窗口。
    //   - 如果 hwnd 为空，后面 CreateForWindow 会失败并抛 hresult_error，不会崩溃。
    HWND hwnd = FindWindow(nullptr, "WorkBuddy");
    std::cout << hwnd << std::endl;   // 打印的是 HWND 指针地址（调试用）；endl 顺带 flush

    try {
        // ---------- 1. 初始化 COM 公寓 ----------
        // init_apartment() 默认就是 MTA，内部已调用 CoInitializeEx，
        // 不要再手动 CoInitializeEx(COINIT_MULTITHREADED)，否则返回 RPC_E_CHANGED_MODE。
        // 作用域：线程级。每个要调用 WinRT API 的线程都必须初始化一次。
        // 如果宿主（比如 Qt/其他框架）已经初始化过 COM，这里可能抛异常，封装成库时要容忍。
        init_apartment();

        // 静态能力检测：Win10 1903+ 才有完整的 WGC（本示例用到的 CreateFreeThreaded 也是）。
        // 不支持的旧系统上直接返回，避免后面抛出难以理解的 HRESULT。
        if (!GraphicsCaptureSession::IsSupported())
        {
            std::fprintf(stderr, "Windows.Graphics.Capture is not supported on this system\n");
            return 1;
        }

        // ---------- 2. D3D11 设备（进程级，封装时应全局只建一次） ----------
        // 参数逐个说明：
        //   nullptr                  : 用默认显卡适配器（不指定 DXGI 适配器）
        //   D3D_DRIVER_TYPE_HARDWARE : 硬件驱动（WGC 要求 GPU 设备；软件驱动不适合）
        //   nullptr                  : 硬件驱动时 Software 模块句柄传 nullptr
        //   D3D11_CREATE_DEVICE_BGRA_SUPPORT : 【必须】支持 BGRA 资源。
        //        WGC 帧纹理是 BGRA8，且 D3D 与 WinRT(Direct2D/Composition) interop 都要求这个标志，
        //        漏掉会导致后续创建/拷贝失败。
        //   nullptr, 0               : 不指定特性级别列表，让系统用默认的级别集合
        //   D3D11_SDK_VERSION        : 固定传这个宏
        //   dev.GetAddressOf()       : 输出 ID3D11Device*
        //   &featureLevel            : 输出实际选中的特性级别（示例不用，仅接收）
        //   ctx.GetAddressOf()       : 输出 ID3D11DeviceContext*（立即上下文）
        // 性质：
        //   - dev 创建开销大，内部线程安全（创建资源可以多线程），引用计数管理，应全局复用。
        //   - ctx 是 dev 的默认立即上下文，【非线程安全】，CopyResource/Map/Unmap 必须串行。
        //   - dev 与 ctx 的存活时间必须覆盖所有由它们创建的资源（staging）和 pool。
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
        D3D_FEATURE_LEVEL featureLevel{};
        check_hresult(D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
            D3D11_SDK_VERSION,
            dev.GetAddressOf(), &featureLevel, ctx.GetAddressOf()));

        // ---------- 3. DXGI 设备 -> WinRT IDirect3DDevice ----------
        // dev.As(&dxgiDev)：QueryInterface 到 IDXGIDevice，因为下面的导出函数只收 IDXGIDevice*。
        // dxgiDev 只是同一设备的另一个接口视图，不拥有设备，用完即可释放（临时桥接）。
        ComPtr<IDXGIDevice> dxgiDev;
        check_hresult(dev.As(&dxgiDev));

        // CreateDirect3D11DeviceFromDXGIDevice：
        //   - 这是 d3d11.dll 导出的普通 COM 函数（声明在 interop 头里），不是 WinRT 激活类；
        //   - 作用是把 DXGI 设备包装成 WinRT 投影的 IDirect3DDevice（IInspectable），
        //     两者共享同一个底层 D3D11 设备，不会复制资源、也不会新建设备；
        //   - 帧池（Direct3D11CaptureFramePool）只认这个 WinRT 包装，所以必须做这一步。
        // inspectable 是临时容器：接收 IInspectable*，随后 QI 成 IDirect3DDevice 即可释放。
        ComPtr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
            dxgiDev.Get(), inspectable.GetAddressOf()));

        // 把 IInspectable* QI 成 C++/WinRT 投影接口 IDirect3DDevice。
        // put_abi(winrtDev) 拿到输出槽（void** 语义），QueryInterface 直接写入 winrtDev。
        // 性质：winrtDev 是进程级共享对象，必须活得比所有 frame pool 久（pool 内部引用它）。
        IDirect3DDevice winrtDev{ nullptr };
        check_hresult(inspectable->QueryInterface(
            guid_of<IDirect3DDevice>(),
            reinterpret_cast<void**>(put_abi(winrtDev))));

        // ---------- 4. HWND -> GraphicsCaptureItem（窗口级） ----------
        // 为什么这么调：
        //   - GraphicsCaptureItem 没有公开构造函数，只能由系统给；
        //   - 对 Win32 窗口，唯一途径是拿到 GraphicsCaptureItem 的"激活工厂"，
        //     并把它 QI 成 interop 接口 IGraphicsCaptureItemInterop，再调 CreateForWindow。
        //   - interop 无状态，理论上可以全局缓存一次复用；这里局部创建也不贵。
        //   - 参数：hwnd = 目标顶层窗口；guid_of<IGraphicsCaptureItem>() = 请求返回的接口 IID；
        //     put_abi(item) = 输出槽，函数会把 item 指针写进去。
        // 性质：
        //   - item 是【窗口级】对象，一个 item 绑定一个窗口（或一个显示器，用 CreateForMonitor）；
        //     换窗口必须重新创建 item，不能复用。
        //   - 目标窗口关闭时 item 会触发 Closed 事件并失效；封装时在这里挂事件清理资源。
        //   - 创建失败常见原因：hwnd 无效/已销毁、窗口最小化、跨会话/权限不足等，会抛 hresult_error。
        GraphicsCaptureItem item{ nullptr };
        auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        check_hresult(interop->CreateForWindow(
            hwnd, guid_of<IGraphicsCaptureItem>(),
            reinterpret_cast<void**>(put_abi(item))));

        // item.Size()：当前捕获内容区的尺寸（物理像素）。
        // 注意它只是"此刻"的尺寸快照，不是常量；窗口缩放后尺寸会变。
        // 这里做防御性检查：窗口最小化/无效时可能为 0，0 尺寸无法创建纹理和帧池。
        const auto sz = item.Size();
        if (sz.Width <= 0 || sz.Height <= 0)
        {
            std::fprintf(stderr, "capture item has empty size (window minimized?)\n");
            return 1;
        }

        // ---------- 5. 帧池 + 捕获会话（窗口会话级） ----------
        // Direct3D11CaptureFramePool::CreateFreeThreaded：
        //   - 参数 1 winrtDev      : 上面包装出的 WinRT 设备（决定帧纹理在哪个设备上）；
        //   - 参数 2 像素格式      : B8G8R8A8UIntNormalized，对应 DXGI_FORMAT_B8G8R8A8_UNORM，
        //                            这是 WGC 窗口捕获最常用、也最容易直接给 CPU/BMP 用的格式；
        //   - 参数 3 buffer 数量   : 2 是常用最小值（文档要求至少 2）。帧池里就是 2 块 GPU buffer
        //                            在轮转：每帧你不 Close，就占掉一块；2 块都被占住后
        //                            TryGetNextFrame() 会一直返回 null，直到你归还。
        //   - 参数 4 sz            : 初始尺寸。pool 绑定尺寸：窗口缩放后要 pool.Recreate(...) 换尺寸，
        //                            而不是只改 staging 就完事（源纹理大小变了）。
        //   - 为什么用 FreeThreaded 而不是 Create：
        //       CreateFreeThreaded 不依赖创建线程的 DispatcherQueue/消息泵，可从任意线程轮询
        //       TryGetNextFrame() 取帧（FrameArrived 事件这条路不适用于 free-threaded 池）；
        //       普通 Create 需要 UI 线程/消息循环，事件在 UI 线程回调。
        // 性质：pool 属于【窗口会话级】——绑定 设备 + 像素格式 + buffer 数 + 尺寸，
        //       与 session 配套使用，窗口关闭时一起 Close()；尺寸变化用 Recreate() 原地更新。
        auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrtDev, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, sz);

        // CreateCaptureSession(item)：把帧池和捕获目标绑在一起，得到会话。
        // session 属于【窗口会话级】，绑定 pool + item。
        // 会话级开关（默认值即可用）：IsCursorCaptureEnabled（默认 true，帧里画鼠标）、
        //   IsBorderRequired（Win11 黄框开关）、IncludeSecondaryWindows（Win11 22H2+ 抓弹出菜单）。
        auto session = pool.CreateCaptureSession(item);

        // StartCapture()：真正开始出帧。
        // 之后帧会异步到达帧池；我们用轮询 TryGetNextFrame() 取。
        // 停止时 session.Close()（Close 后 session 不可复用，要重新 CreateCaptureSession）。
        session.StartCapture();

        // ---------- 6. CPU 可读的 staging 纹理（尺寸级） ----------
        // 为什么需要它：WGC 给的帧纹理是 GPU 资源（默认 usage，CPU 不能直接读），
        // 要拿到 CPU 内存必须：GPU 帧纹理 --CopyResource--> staging 纹理 --Map--> CPU 指针。
        // 各字段含义：
        //   Width/Height : 必须等于当前帧尺寸（sz），尺寸变了必须重建
        //   MipLevels=1, ArraySize=1, SampleDesc.Count=1 : staging 纹理的硬性要求
        //   Format       : 必须与帧池像素格式一致（B8G8R8A8_UNORM），
        //                  CopyResource 要求源/目标同类型、同尺寸、兼容格式
        //   Usage=STAGING + CPUAccessFlags=READ :
        //                  staging 纹理只能用于 GPU↔CPU 传输，不能绑定到管线做渲染/采样；
        //                  允许 ctx->Map(D3D11_MAP_READ) 读取。BindFlags 保持 0 即可。
        // 性质：staging 绑定【设备 + 尺寸 + 格式】，每帧重复 Map/Unmap 复用；
        //       属于窗口级对象里的"尺寸级资源"，窗口缩放时随尺寸重建。
        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(sz.Width);
        td.Height = static_cast<UINT>(sz.Height);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // 必须与帧池像素格式一致
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

        ComPtr<ID3D11Texture2D> staging;
        check_hresult(dev->CreateTexture2D(&td, nullptr, staging.GetAddressOf()));

        // ---------- 7. 主循环：每秒取一帧，拷到 staging 再写 BMP，共 10 帧 ----------
        // idx  : 示例用计数器，决定保存的文件名和退出条件（封装时换成你的帧回调/队列）
        // last : 节流用的上次保存时间；steady_clock 是单调时钟，不受系统时间调整影响
        int idx = 0;
        auto last = std::chrono::steady_clock::now();
        while (idx < 10)
        {
            // TryGetNextFrame()：非阻塞取一帧。
            //   - 没有新帧（窗口没重绘/帧都被占用）时返回空对象，不抛异常；
            //   - 返回的 frame 占用帧池里的一块 buffer，用完必须 Close() 归还；
            //   - frame 是【帧级临时对象】，不能存到成员变量里跨帧使用。
            auto frame = pool.TryGetNextFrame();
            if (!frame)
            {
                Sleep(5);   // 没帧时小睡一下，避免空转占满 CPU
                continue;
            }

            // 节流：距离上次保存不足 1 秒就丢弃这一帧（先 Close 归还 buffer 再 continue，
            // 否则每丢一帧就少一块 buffer，2 帧之后帧池就枯竭了）。
            auto now = std::chrono::steady_clock::now();
            if (now - last < std::chrono::seconds(1))
            {
                frame.Close();
                continue;
            }
            last = now;

            // 帧表面 -> ID3D11Texture2D：
            //   - frame.Surface() 返回 WinRT 的 IDirect3DSurface，底层是 DXGI surface，
            //     不能直接当 ID3D11Texture2D 用；
            //   - IDirect3DDxgiInterfaceAccess 是 interop 提供的桥接接口，GetInterface 拿底层纹理；
            //   - 该接口在全局命名空间 ::Windows::Graphics::DirectX::Direct3D11 下（不是 winrt 投影），
            //     必须全限定，否则和 using namespace winrt 冲突/找不到。
            //   - tex 是【帧级临时对象】：只保证在 frame.Close() 之前有效，之后 buffer 会被池回收复用，
            //     所以 Close 后不要再读 tex 的内容，也不要把它存起来。
            ComPtr<ID3D11Texture2D> tex;
            auto access = frame.Surface().as<
                ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            check_hresult(access->GetInterface(IID_PPV_ARGS(tex.GetAddressOf())));

            // CopyResource(staging, tex)：GPU 内部整张纹理拷贝（同设备、同尺寸、同格式）。
            //   - 必须在 frame.Close() 之前做：Close 之后帧 buffer 可能立刻被下一帧覆写；
            //   - CopyResource 只是提交 GPU 命令，异步执行；随后的 ctx->Map(READ) 会等待拷贝完成，
            //     所以这里不需要额外 Flush/Query 同步；
            //   - 目标 staging 尺寸必须与源一致，否则拷贝不生效（窗口缩放后要先重建 staging）。
            // frame.Close()：归还 buffer 给帧池。这是 WGC 最容易踩的坑：
            //   拿到 frame 后任何分支（continue / 异常 / 正常处理完）都必须 Close。
            //   封装时建议用 RAII 包装 frame，避免异常路径漏 Close 导致帧池枯竭。
            ctx->CopyResource(staging.Get(), tex.Get());
            frame.Close();

            // Map(staging, 0, D3D11_MAP_READ, 0, &m)：把 staging 映射到 CPU 可读内存。
            //   - 只能对 staging 纹理用 READ 映射；映射期间不能再对 staging 做 CopyResource；
            //   - m.pData   : CPU 内存首地址，指向第一行第一个像素（BGRA 顺序）；
            //   - m.RowPitch: 每行字节数，可能大于 w*4（驱动对齐），必须按它算行偏移；
            //   - m 是【帧级临时对象】，只在 Map~Unmap 之间有效，Unmap 后 pData 立即失效，
            //     要保留像素必须在 Unmap 前拷走（SaveBMP 内部已完成拷贝/写盘）。
            D3D11_MAPPED_SUBRESOURCE m{};
            check_hresult(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m));

            char name[32];
            sprintf_s(name, "frame_%03d.bmp", idx++);
            const bool ok = SaveBMP(
                m.pData, sz.Width, sz.Height, static_cast<int>(m.RowPitch), name);

            // Unmap：结束映射，之后 staging 才能用于下一次 CopyResource。
            // 任何分支都要 Unmap，封装时同样建议 RAII 或 try/catch 保证配对。
            ctx->Unmap(staging.Get(), 0);

            if (ok)
                std::printf("saved %s\n", name);
            else
                std::fprintf(stderr, "failed to save %s\n", name);
        }

        // 收尾顺序：先停会话（停止出帧）再关帧池，最后离开作用域释放 staging/item/winrtDev/dev。
        // 显式 Close 比等析构更及时（析构也会释放，但明确语义更清楚）。
        session.Close();
        pool.Close();
    }
    catch (const hresult_error& e)
    {
        // C++/WinRT 的 API 失败时抛 hresult_error（check_hresult 也一样），
        // e.code() 是 HRESULT，可对照 winerror.h / 文档排查。
        // 常见：E_INVALIDARG（hwnd 无效/尺寸为 0）、E_ACCESSDENIED（受保护内容）、
        //       DXGI_ERROR_DEVICE_REMOVED（设备丢失，需要整体重建）。
        const HRESULT hr = e.code();
        std::fprintf(stderr, "HRESULT 0x%08X\n", static_cast<unsigned>(hr));
        return 1;
    }
    return 0;
}

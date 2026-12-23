module;
#include <Windows.h>
export module win.ScreenCapture;
export import buffer.FrameBuffer;

export enum class CaptureResult {
    SUCCESS,
    OLD_FRAME,
    INVALID_STATUS,
    CLOSED
};

export class ScreenCapture {
public:
    virtual ~ScreenCapture() = default;

    /**
     * 该对象的初始化
     * @return 是否成功
     */
    virtual bool initialize() = 0;

    /**
     * 开始捕获窗口
     * @return 是否成功
     */
    virtual bool startWindowCapture(HWND hwnd) = 0;

    /**
     * 全屏捕获（按 EnumDisplayMonitors 0-based 顺序）
     * @return 是否成功
     */
    virtual bool startScreenCapture(int idx) = 0;

    /**
     * 停止捕获
     * @return 是否成功
     */
    virtual bool stop() = 0;

    /**
     * 获取一帧
     * result: 输出本次获取状态
     * @return 仅 result == SUCCESS 时返回非空帧指针并标记为正在使用，使用完必须调用 releaseFrame()；
     *         其他状态返回 nullptr
     */
    virtual const FrameBuffer* getFrame(CaptureResult& result) = 0;

    /**
     * 释放 getFrame 获取的帧
     * @return 是否成功
     */
    virtual bool releaseFrame() = 0;

    /**
     * 查询当前捕获尺寸
     * @return 是否成功
     */
    virtual bool getSize(int& width, int& height) = 0;

    /**
     * 释放该对象的资源
     * @return 是否成功
     */
    virtual bool dispose() = 0;
};

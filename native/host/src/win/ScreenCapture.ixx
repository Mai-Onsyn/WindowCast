module;
#include <Windows.h>
export module win.ScreenCapture;
export import buffer.FrameBuffer;

export enum class CaptureResult {
    SUCCESS,
    OLD_FRAME,
    INVALID_STATUS,
    RESOLUTION_CHANGE,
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
     * 仅 SUCCESS 时返回有效 frame 且标记为正在使用，使用完必须调用 releaseFrame()
     * @return SUCCESS 新帧; OLD_FRAME 没有新帧; RESOLUTION_CHANGE 需先调用 getSize 确认;
     *         CLOSED 捕获源已关闭; INVALID_STATUS 状态不合法
     */
    virtual CaptureResult getFrame(const FrameBuffer*& frame) = 0;

    /**
     * 释放 getFrame 获取的帧
     * @return 是否成功
     */
    virtual bool releaseFrame() = 0;

    /**
     * 查询当前捕获尺寸，并确认尺寸变化
     * @return 是否成功
     */
    virtual bool getSize(int& width, int& height) = 0;

    /**
     * 释放该对象的资源
     * @return 是否成功
     */
    virtual bool dispose() = 0;
};

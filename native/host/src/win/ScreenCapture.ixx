module;
#include <Windows.h>
export module win.ScreenCapture;
import buffer.FrameBuffer;

enum class CaptureResult {
    SUCCESS, INVAlID_STATUS, RESOLUTION_CHANGE, CLOSED, NO_FRAMES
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
     * 开始捕获
     * @return 是否成功
     */
    virtual bool startWindowCapture(HWND hwnd) = 0;

    /**
     * 全屏捕获
     */
    virtual bool startScreenCapture(int idx) = 0;

    /**
     * 停止捕获
     * @return 是否成功
     */
    virtual bool stop() = 0;

    /**
     * 获取一帧
     * @return 是否成功, 检查尺寸
     */
    virtual bool getFrame(FrameBuffer& fb) = 0;

    /**
     * 释放该对象的资源
     * @return 是否成功
     */
    virtual bool dispose() = 0;
};
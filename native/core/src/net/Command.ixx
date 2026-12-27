module;
export module net.Command;

export enum Command {
    CLOSE,
    REQUEST_HWND_LIST,  // 无参；返回json
    QUERY_HWND,         // 8字节大端序hwnd值；返回json
    QUERY_ACTIVE,       // 8字节大端序hwnd值；返回json
    START_WINDOW_CAST,  // 8字节大端序hwnd值；返回0=成功，1=失败
    REQUEST_FRAME,      // 8字节大端序hwnd值；data里前4字节为json长度，json内包含帧大小，json后面根据情况紧跟帧字节
    STOP_WINDOW_CAST,   // 8字节大端序hwnd值；返回0=成功，1=失败
    CONTROL,            // UTF-8 JSON 控制指令（鼠标/键盘/窗口布局）；无响应
};
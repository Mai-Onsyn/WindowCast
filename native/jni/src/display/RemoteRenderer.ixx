module;
export module display.RemoteRenderer;
import client.SocketClient;
import buffer.TripleBuffer;
import buffer.FrameBuffer;

export class RemoteRenderer {
    SocketClient* client = nullptr;
    TripleBuffer buffer;
public:
};
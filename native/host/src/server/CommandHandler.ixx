module;
#include <cstdint>
#include <string>
#include <winsock2.h>
export module server.CommandHandler;
import net.Command;
import stream.OutputStream;
import stream.DataInputStream;
import util.Logger;

export class CommandHandler {
    OutputStream* os;
    uint8_t buffer[256]{};
public:
    explicit CommandHandler(OutputStream* s): os(s) {}

    void handleCommand(Command cmd, DataInputStream* dataStream) {
        dataStream->readExact(buffer, dataStream->available());

        std::string command{reinterpret_cast<char*>(buffer), reinterpret_cast<char*>(buffer + dataStream->totalLength())};

        Log::info("Received command: %d, content: %s", cmd, command);
    }
};

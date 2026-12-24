module;
#include <winsock2.h>
export module server.CommandHandler;
import net.Command;

export class CommandHandler {
    SOCKET socket = INVALID_SOCKET;
public:
    explicit CommandHandler(const SOCKET s): socket(s) {}

    void handleCommand(Command cmd) {

    }
};

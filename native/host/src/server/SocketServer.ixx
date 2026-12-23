module;
#include <string>
#include <iostream>
export module server.SocketServer;
import net.socket.SocketConnection;
import util.Thread;
import util.Logger;

using std::string;

constexpr size_t BUFFER_SIZE = 1024 * 64;

export class SocketServer {
    SocketConnection conn;

    Thread* receiveThread = nullptr;
    uint8_t* buffer = nullptr;

    bool running = false;
public:
    SocketServer(const string& host, const uint16_t port): conn(host, port) {}

    ~SocketServer() {
        stop();
    }

    bool start() {
        if (!SocketConnection::GLOBAL_INITIALIZED) {
            if (!SocketConnection::initializeWinSocks()) return false;
        }
        if (!conn.listen()) return false;
        buffer = new uint8_t[BUFFER_SIZE];

        receiveThread = new BasicThread([this](const StopToken& st) { receiveBody(st); });
        receiveThread->start();

        Log::info("Server started");
        running = true;
        return true;
    }

    void receiveBody(const StopToken& st) {
        while (!st.stop_requested()) {
            SocketConnection client;
            if (!conn.accept(client, st)) break;

            bool closeRequested = false;
            while (!closeRequested) {
                int read = client.inputStream().read(buffer, BUFFER_SIZE, st);
                if (read >= BUFFER_SIZE && !client.inputStream().touchEnd()) {
                    Log::error("Invalid command, buffer over flow: %d", BUFFER_SIZE);
                    closeRequested = true;
                }
                if (read < 0) { break; }
                if (read == 0) continue;
                string command{reinterpret_cast<char*>(buffer), reinterpret_cast<char*>(buffer + read)};
                Log::info("Received command: %s", command);

                if (command == "close") {
                    closeRequested = true;
                    receiveThread->interrupt();
                    running = false;
                }
            }
        }
    }

    bool isRunning() const { return running; }

    void stop() {
        if (receiveThread) {
            receiveThread->interrupt();
            receiveThread->join();
            delete receiveThread;
            receiveThread = nullptr;
        }
        conn.close();
        delete[] buffer;
        buffer = nullptr;
        running = false;
    }
};
module;
#include <string>
#include <iostream>
#include <cstdint>
#include <bit>
export module server.SocketServer;
import net.socket.SocketConnection;
import util.Thread;
import util.Logger;
import stream.DataInputStream;
import server.CommandHandler;
import stream.OutputStream;
import net.Package;
import net.Command;

using std::string;

constexpr size_t BUFFER_SIZE = 1024 * 64;

export class SocketServer {
    SocketConnection conn;

    Thread* receiveThread = nullptr;
    uint8_t* buffer = nullptr;

    bool running = false;
public:
    SocketServer(const string& host, const uint16_t port): conn(host, port) {}
    explicit SocketServer(const uint16_t port): conn("0.0.0.0", port) {}

    ~SocketServer() { stop(); }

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
        conn.setStopToken(st);

        while (!st.stop_requested()) {
            SocketConnection client;
            if (!conn.accept(client)) break;
            client.setStopToken(st);

            CommandHandler handler{&client.outputStream()};

            bool closeRequested = false;
            while (!closeRequested && !st.stop_requested()) {
                Package pkg = PackageDecoder::decodePackage(client.inputStream());
                if (!pkg.dataInput) {
                    Log::error("Failed to decode package");
                    closeRequested = true;
                    continue;
                }

                if (pkg.cmd == CLOSE) {
                    closeRequested = true;
                    continue;
                }

                if (!handler.handleCommand(pkg.cmd, pkg.dataInput.get())) {
                    closeRequested = true;
                }
            }
            client.close();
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
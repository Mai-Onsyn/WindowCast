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
        conn.setStopToken(st);

        while (!st.stop_requested()) {
            SocketConnection client;
            if (!conn.accept(client)) break;
            client.setStopToken(st);


            bool closeRequested = false;
            while (!closeRequested && !st.stop_requested()) {
                uint8_t lenBuffer[4];
                if (!client.inputStream().readExact(lenBuffer, 4)) {
                    Log::error("Unable to receive data from client: Length Unavailable");
                    closeRequested = true;
                    continue;
                }
                int32_t len;
                memcpy(&len, lenBuffer, sizeof(int32_t));
                if constexpr (std::endian::native == std::endian::little) {
                    len = std::byteswap(len);
                }
                Log::debug("Received data from client: %d bytes", len);
                DataInputStream dis{client.inputStream(), len};
                if (dis.totalLength() > BUFFER_SIZE) {
                    Log::error("Buffer too small");
                    dis.skip(dis.available());
                    continue;
                }

                if (!dis.readExact(buffer, dis.available())) {
                    dis.skip(dis.available());
                    continue;
                }

                string command{reinterpret_cast<char*>(buffer), reinterpret_cast<char*>(buffer + dis.totalLength())};
                Log::info("Received command: %s", command);

                if (command == "close") {
                    closeRequested = true;
                    // receiveThread->interrupt();
                    // running = false;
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
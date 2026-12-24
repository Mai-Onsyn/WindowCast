module;
#include <iostream>
#include <mutex>
export module util.Logger;
import util.Time;
import util.Format;

using std::cout;
using std::cerr;
using std::endl;
using std::string;

std::mutex mtx;
std::condition_variable cv;

enum class LogLevel {
    DEBUG,
    INFO,
    WARN,
    ERROR
};

string toString(const LogLevel level) {
    switch (level) {
        case LogLevel::DEBUG:
            return "DEBUG";
        case LogLevel::INFO:
            return "INFO";
        case LogLevel::WARN:
            return "WARN";
        case LogLevel::ERROR:
            return "ERROR";
    }
    return "LOG";
}

export class Log {
    template<typename... Args>
    static void log(const string& msg, const LogLevel level, Args&&... args) {
        {
            std::lock_guard lock(mtx);
            std::ostream* out;
            if (level == LogLevel::ERROR) out = &cerr;
            else out = &cout;
            *out << formatTimeMillis(millisTime(), "[HH:mm:ss] [")
                << toString(level)
                << "] ";
            const string formatted = format(msg, args...);
            *out << formatted;
            *out << endl;
        }
        cv.notify_all();
    }
public:
    template<typename... Args>
    static void debug(const string& msg, Args&&... args) {
        log(msg, LogLevel::DEBUG, args...);
    }

    template<typename... Args>
    static void info(const string& msg, Args&&... args) {
        log(msg, LogLevel::INFO, args...);
    }

    template<typename... Args>
    static void warn(const string& msg, Args&&... args) {
        log(msg, LogLevel::WARN, args...);
    }

    template<typename... Args>
    static void error(const string& msg, Args&&... args) {
        log(msg, LogLevel::ERROR, args...);
    }
};

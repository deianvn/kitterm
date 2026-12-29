#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

namespace kitterm {

// Cross-platform interactive PTY process wrapper (POSIX forkpty + background reader thread).
class PtyProcess {
public:
    using OutputCallback = std::function<void(std::string_view)>;

    PtyProcess() = default;
    ~PtyProcess();

    PtyProcess(const PtyProcess&) = delete;
    PtyProcess& operator=(const PtyProcess&) = delete;

    // Spawns an interactive shell inside a PTY. Empty shellPath defaults to $SHELL or /bin/sh.
    bool start(
        const std::string& workingDir,
        const std::string& shellPath,
        int cols,
        int rows,
        OutputCallback onOutput
    );

    void stop();
    bool isRunning() const noexcept { return running_.load(std::memory_order_acquire); }

    bool resize(int cols, int rows);
    bool write(std::string_view data);

private:
    void readerLoop();

    std::atomic<bool> running_ { false };
    int masterFd_ { -1 };
    int childPid_ { -1 };
    OutputCallback onOutput_;
    std::thread readerThread_;
};

} // namespace kitterm

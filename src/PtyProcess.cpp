#include "kitterm/PtyProcess.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif
#endif

namespace kitterm {
namespace {

std::string resolveDefaultShell() {
    if (const char* env = std::getenv("SHELL"); env && *env) {
        return std::string(env);
    }
    return "/bin/sh";
}

} // namespace

PtyProcess::~PtyProcess() {
    stop();
}

bool PtyProcess::start(
    const std::string& workingDir,
    const std::string& shellPath,
    int cols,
    int rows,
    OutputCallback onOutput
) {
    stop();
#if defined(_WIN32)
    (void)workingDir;
    (void)shellPath;
    (void)cols;
    (void)rows;
    (void)onOutput;
    return false;
#else
    const std::string shell = shellPath.empty() ? resolveDefaultShell() : shellPath;

    winsize ws {};
    ws.ws_row = static_cast<unsigned short>(std::clamp(rows, 4, 200));
    ws.ws_col = static_cast<unsigned short>(std::clamp(cols, 20, 300));

    int masterFd = -1;
    const pid_t pid = ::forkpty(&masterFd, nullptr, nullptr, &ws);
    if (pid < 0) {
        return false;
    }

    if (pid == 0) {
        if (!workingDir.empty()) {
            (void)::chdir(workingDir.c_str());
        }
        ::setenv("TERM", "xterm-256color", 1);
        ::setenv("COLORTERM", "truecolor", 1);
        ::setenv("CLICOLOR", "1", 1);
        ::execl(shell.c_str(), shell.c_str(), "-i", static_cast<char*>(nullptr));
        ::execl("/bin/sh", "/bin/sh", static_cast<char*>(nullptr));
        ::_exit(127);
    }

    const int flags = ::fcntl(masterFd, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(masterFd, F_SETFL, flags | O_NONBLOCK);
    }

    masterFd_ = masterFd;
    childPid_ = static_cast<int>(pid);
    onOutput_ = std::move(onOutput);
    running_.store(true, std::memory_order_release);
    readerThread_ = std::thread(&PtyProcess::readerLoop, this);
    return true;
#endif
}

void PtyProcess::stop() {
    running_.store(false, std::memory_order_release);
#if !defined(_WIN32)
    const int pid = childPid_;
    childPid_ = -1;
    if (pid > 0) {
        ::kill(-static_cast<pid_t>(pid), SIGHUP);
        ::kill(static_cast<pid_t>(pid), SIGHUP);
    }
    if (readerThread_.joinable()) {
        readerThread_.join();
    }
    if (masterFd_ >= 0) {
        ::close(masterFd_);
        masterFd_ = -1;
    }
    if (pid > 0) {
        int status = 0;
        if (::waitpid(static_cast<pid_t>(pid), &status, WNOHANG) == 0) {
            ::kill(-static_cast<pid_t>(pid), SIGKILL);
            ::kill(static_cast<pid_t>(pid), SIGKILL);
            bool reaped = false;
            for (int attempt = 0; attempt < 20; ++attempt) {
                if (::waitpid(static_cast<pid_t>(pid), &status, WNOHANG) != 0) {
                    reaped = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (!reaped) {
                std::thread([pid]() {
                    int s = 0;
                    ::waitpid(static_cast<pid_t>(pid), &s, 0);
                }).detach();
            }
        }
    }
#endif
}

bool PtyProcess::resize(int cols, int rows) {
#if defined(_WIN32)
    (void)cols;
    (void)rows;
    return false;
#else
    if (!running_.load(std::memory_order_acquire) || masterFd_ < 0) return false;
    winsize ws {};
    ws.ws_col = static_cast<unsigned short>(std::clamp(cols, 20, 300));
    ws.ws_row = static_cast<unsigned short>(std::clamp(rows, 4, 200));
    return ::ioctl(masterFd_, TIOCSWINSZ, &ws) == 0;
#endif
}

bool PtyProcess::write(std::string_view data) {
#if defined(_WIN32)
    (void)data;
    return false;
#else
    if (!running_.load(std::memory_order_acquire) || masterFd_ < 0 || data.empty()) return false;
    std::size_t off = 0;
    int retries = 0;
    while (off < data.size()) {
        const ssize_t n = ::write(masterFd_, data.data() + off, data.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (++retries > 8) return false;
                pollfd pfd {};
                pfd.fd = masterFd_;
                pfd.events = POLLOUT;
                (void)::poll(&pfd, 1, 25);
                continue;
            }
            return false;
        }
        retries = 0;
        off += static_cast<std::size_t>(n);
    }
    return true;
#endif
}

void PtyProcess::readerLoop() {
#if !defined(_WIN32)
    char buf[4096];
    while (running_.load(std::memory_order_acquire)) {
        pollfd pfd {};
        pfd.fd = masterFd_;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, 50);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) continue;
        if ((pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) && !(pfd.revents & POLLIN)) {
            break;
        }
        if (pfd.revents & POLLIN) {
            const ssize_t n = ::read(masterFd_, buf, sizeof(buf));
            if (n > 0) {
                if (onOutput_) {
                    onOutput_({ buf, static_cast<std::size_t>(n) });
                }
            } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
                break;
            }
        }
    }
    running_.store(false, std::memory_order_release);
#endif
}

} // namespace kitterm

#pragma once

#include "kitterm/Color.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace kitterm {

// Thread-safe VT100/xterm/ANSI/UTF-8 terminal screen buffer and escape-sequence parser.
// Zero UI dependencies — suitable for headless testing, remote shells, and UI renderers.
class TerminalBuffer {
public:
    TerminalBuffer() = default;

    // Feeds raw VT100/ANSI/UTF-8 bytes into the terminal state machine.
    void feed(std::string_view bytes);

    // Resizes the active terminal grid and resets scroll margins.
    // Returns true if dimensions actually changed.
    bool resize(int cols, int rows);

    void clear();
    void setMaxScrollback(std::size_t lines);

    std::vector<std::string> plainLines() const;

    // Atomic snapshot for lock-free rendering on the UI thread.
    struct Snapshot {
        std::vector<std::vector<TerminalCell>> lines;
        int cols { 100 };
        int rows { 24 };
        std::size_t cursorRow { 0 };
        std::size_t cursorCol { 0 };
        bool inAltScreen { false };
        bool cursorVisible { true };
        bool appCursorKeys { false };
    };
    Snapshot snapshot() const;

    bool appCursorKeys() const;
    bool inAltScreen() const;
    bool isActiveRecently(int windowMs = 1200) const noexcept;
    int cols() const;
    int rows() const;

    // Maps Unicode TUI symbols to ASCII fallback characters (for plainLines / export).
    static char mapUnicodeToAscii(std::uint32_t cp) noexcept;

private:
    void processByteLocked(char c);
    void handleCsiLocked(std::string_view params, char finalByte);
    void putCharLocked(char c, std::uint32_t cp = 0);
    std::vector<TerminalCell>& activeRowLocked(std::size_t screenRow);
    void trimScrollbackLocked();

    mutable std::mutex mutex_;
    std::deque<std::vector<TerminalCell>> lines_ { std::vector<TerminalCell> {} };
    std::deque<std::vector<TerminalCell>> savedNormalLines_;
    bool inAltScreen_ { false };
    bool cursorVisible_ { true };
    bool appCursorKeys_ { false }; // DECCKM (?1h / ?1l)

    int screenCols_ { 100 };
    int screenRows_ { 24 };
    std::size_t scrollTop_ { 0 };
    std::size_t scrollBottom_ { 23 };
    std::size_t cursorRow_ { 0 };
    std::size_t cursorCol_ { 0 };
    std::size_t savedCursorRow_ { 0 };
    std::size_t savedCursorCol_ { 0 };
    std::size_t maxScrollback_ { 2000 };
    char lastGraphicCh_ { ' ' };
    std::uint32_t lastGraphicCp_ { ' ' };

    Color currentFg_ { 241, 245, 249, 255 };
    Color currentBg_ { 0, 0, 0, 0 };
    bool currentHasBg_ { false };
    bool currentInverse_ { false };

    enum class ParseState { Normal, Esc, Csi, Osc, OscEsc };
    ParseState parseState_ { ParseState::Normal };
    std::string csiBuf_;
    std::uint32_t utf8Codepoint_ { 0 };
    int utf8Remaining_ { 0 };
    std::atomic<std::int64_t> lastOutputMs_ { 0 };
};

} // namespace kitterm

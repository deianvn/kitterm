#include "kitterm/TerminalBuffer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace kitterm {
namespace {

Color ansiColor(int code, bool bright) noexcept {
    static constexpr Color kNormal[8] = {
        { 30, 41, 59, 255 },    // black
        { 239, 68, 68, 255 },   // red
        { 74, 222, 128, 255 },  // green
        { 251, 191, 36, 255 },  // yellow
        { 96, 165, 250, 255 },  // blue
        { 192, 132, 252, 255 }, // magenta
        { 56, 189, 248, 255 },  // cyan
        { 226, 232, 240, 255 }, // white
    };
    static constexpr Color kBright[8] = {
        { 100, 116, 139, 255 },
        { 248, 113, 113, 255 },
        { 134, 239, 172, 255 },
        { 253, 224, 71, 255 },
        { 147, 197, 253, 255 },
        { 216, 180, 254, 255 },
        { 103, 232, 249, 255 },
        { 255, 255, 255, 255 },
    };
    const int idx = std::clamp(code, 0, 7);
    return bright ? kBright[idx] : kNormal[idx];
}

Color xterm256Color(int n) noexcept {
    if (n < 0) n = 0;
    if (n < 8) return ansiColor(n, false);
    if (n < 16) return ansiColor(n - 8, true);
    if (n < 232) {
        const int idx = n - 16;
        const int r = (idx / 36) % 6;
        const int g = (idx / 6) % 6;
        const int b = idx % 6;
        auto toByte = [](int v) -> std::uint8_t { return v == 0 ? 0 : static_cast<std::uint8_t>(55 + v * 40); };
        return { toByte(r), toByte(g), toByte(b), 255 };
    }
    const std::uint8_t gray = static_cast<std::uint8_t>(8 + std::clamp(n - 232, 0, 23) * 10);
    return { gray, gray, gray, 255 };
}

std::vector<int> parseCsiNumbers(std::string_view params) {
    std::vector<int> nums;
    std::size_t pos = 0;
    while (pos <= params.size()) {
        const auto semi = params.find(';', pos);
        const auto tok = (semi == std::string_view::npos) ? params.substr(pos) : params.substr(pos, semi - pos);
        nums.push_back(tok.empty() ? 0 : std::atoi(std::string(tok).c_str()));
        if (semi == std::string_view::npos) break;
        pos = semi + 1;
    }
    return nums;
}

std::string rowToPlainString(const std::vector<TerminalCell>& row) {
    std::string out;
    out.reserve(row.size());
    for (const auto& cell : row) out.push_back(cell.ch);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace

char TerminalBuffer::mapUnicodeToAscii(std::uint32_t cp) noexcept {
    if (cp >= 32 && cp <= 126) return static_cast<char>(cp);
    if (cp == 0x2500 || cp == 0x2501 || cp == 0x2550 || cp == 0x2014 || cp == 0x2013) return '-';
    if (cp == 0x2502 || cp == 0x2503 || cp == 0x2551) return '|';
    if (cp >= 0x250C && cp <= 0x257F) return '+';
    if (cp == 0x2588 || cp == 0x2589 || cp == 0x258A || cp == 0x258B || cp == 0x2593) return '#';
    if (cp == 0x258C || cp == 0x258D || cp == 0x258E || cp == 0x258F || cp == 0x2592) return '=';
    if (cp == 0x2591) return '.';
    if (cp >= 0x2580 && cp <= 0x259F) return '#';
    if (cp == 0x25CF || cp == 0x25C9 || cp == 0x2022 || cp == 0x25A0 || cp == 0x25AA) return '*';
    if (cp == 0x25CB || cp == 0x25EF || cp == 0x25A1 || cp == 0x25AB) return 'o';
    if (cp == 0x2713 || cp == 0x2714) return 'v';
    if (cp == 0x2715 || cp == 0x2716 || cp == 0x2717) return 'x';
    if (cp == 0x276F || cp == 0x25B6 || cp == 0x25B8 || cp == 0x2192) return '>';
    if (cp == 0x276E || cp == 0x25C0 || cp == 0x2190) return '<';
    if (cp == 0x2191 || cp == 0x25B2) return '^';
    if (cp == 0x2193 || cp == 0x25BC) return 'v';
    if (cp == 0x2026) return '.';
    if (cp >= 0x2800 && cp <= 0x28FF) return '*';
    return ' ';
}

void TerminalBuffer::feed(std::string_view bytes) {
    if (!bytes.empty()) {
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
        lastOutputMs_.store(nowMs, std::memory_order_relaxed);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const char c : bytes) {
        processByteLocked(c);
    }
}

bool TerminalBuffer::isActiveRecently(int windowMs) const noexcept {
    const std::int64_t last = lastOutputMs_.load(std::memory_order_relaxed);
    if (last <= 0) return false;
    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
    return (nowMs - last) <= static_cast<std::int64_t>(windowMs);
}

bool TerminalBuffer::resize(int cols, int rows) {
    cols = std::clamp(cols, 20, 300);
    rows = std::clamp(rows, 4, 200);
    std::lock_guard<std::mutex> lock(mutex_);
    if (cols == screenCols_ && rows == screenRows_) return false;
    screenCols_ = cols;
    screenRows_ = rows;
    scrollTop_ = 0;
    scrollBottom_ = static_cast<std::size_t>(std::max(1, screenRows_) - 1);
    if (cursorRow_ >= static_cast<std::size_t>(screenRows_)) {
        cursorRow_ = static_cast<std::size_t>(screenRows_ - 1);
    }
    if (cursorCol_ >= static_cast<std::size_t>(screenCols_)) {
        cursorCol_ = static_cast<std::size_t>(screenCols_ - 1);
    }
    return true;
}

void TerminalBuffer::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    lines_.clear();
    lines_.emplace_back();
    cursorRow_ = 0;
    cursorCol_ = 0;
    scrollTop_ = 0;
    scrollBottom_ = static_cast<std::size_t>(std::max(1, screenRows_) - 1);
}

void TerminalBuffer::setMaxScrollback(std::size_t lines) {
    std::lock_guard<std::mutex> lock(mutex_);
    maxScrollback_ = std::max<std::size_t>(lines, 100);
    trimScrollbackLocked();
}

std::vector<std::string> TerminalBuffer::plainLines() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    out.reserve(lines_.size());
    for (const auto& r : lines_) {
        out.push_back(rowToPlainString(r));
    }
    return out;
}

TerminalBuffer::Snapshot TerminalBuffer::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Snapshot s;
    s.lines.assign(lines_.begin(), lines_.end());
    s.cols = screenCols_;
    s.rows = screenRows_;
    s.cursorRow = cursorRow_;
    s.cursorCol = cursorCol_;
    s.inAltScreen = inAltScreen_;
    s.cursorVisible = cursorVisible_;
    s.appCursorKeys = appCursorKeys_;
    return s;
}

bool TerminalBuffer::appCursorKeys() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return appCursorKeys_;
}

bool TerminalBuffer::inAltScreen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return inAltScreen_;
}

int TerminalBuffer::cols() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return screenCols_;
}

int TerminalBuffer::rows() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return screenRows_;
}

void TerminalBuffer::trimScrollbackLocked() {
    const std::size_t limit = inAltScreen_ ? static_cast<std::size_t>(screenRows_) : maxScrollback_;
    while (lines_.size() > limit) {
        lines_.pop_front();
    }
}

std::vector<TerminalCell>& TerminalBuffer::activeRowLocked(std::size_t screenRow) {
    const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
    const std::size_t clampedRow = std::min(screenRow, visRows - 1);
    const std::size_t screenTop = (lines_.size() > visRows) ? (lines_.size() - visRows) : 0;
    const std::size_t targetIdx = screenTop + clampedRow;
    while (lines_.size() <= targetIdx) {
        lines_.emplace_back();
    }
    return lines_[targetIdx];
}

void TerminalBuffer::putCharLocked(char c, std::uint32_t cp) {
    if (cursorCol_ >= static_cast<std::size_t>(screenCols_)) {
        cursorCol_ = 0;
        if (cursorRow_ + 1 < static_cast<std::size_t>(screenRows_)) {
            ++cursorRow_;
        } else {
            lines_.emplace_back();
            trimScrollbackLocked();
        }
    }
    auto& row = activeRowLocked(cursorRow_);
    if (row.size() <= cursorCol_) {
        row.resize(cursorCol_ + 1);
    }
    const std::uint32_t effectiveCp = (cp != 0) ? cp : static_cast<std::uint32_t>(static_cast<unsigned char>(c));
    row[cursorCol_] = TerminalCell { c, effectiveCp, currentFg_, currentBg_, currentHasBg_, currentInverse_ };
    lastGraphicCh_ = c;
    lastGraphicCp_ = effectiveCp;
    ++cursorCol_;
}

void TerminalBuffer::handleCsiLocked(std::string_view params, char finalByte) {
    if (!params.empty() && (params.front() == '>' || params.front() == '<' || params.front() == '=')) {
        return;
    }

    if (!params.empty() && params.front() == '?') {
        const auto nums = parseCsiNumbers(params.substr(1));
        for (int n : nums) {
            if (n == 1) {
                if (finalByte == 'h') appCursorKeys_ = true;
                else if (finalByte == 'l') appCursorKeys_ = false;
            } else if (n == 25) {
                if (finalByte == 'h') cursorVisible_ = true;
                else if (finalByte == 'l') cursorVisible_ = false;
            } else if (n == 1049 || n == 1047 || n == 47) {
                if (finalByte == 'h' && !inAltScreen_) {
                    savedNormalLines_ = std::move(lines_);
                    savedCursorRow_ = cursorRow_;
                    savedCursorCol_ = cursorCol_;
                    lines_.assign(static_cast<std::size_t>(screenRows_), {});
                    cursorRow_ = 0;
                    cursorCol_ = 0;
                    scrollTop_ = 0;
                    scrollBottom_ = static_cast<std::size_t>(std::max(1, screenRows_) - 1);
                    inAltScreen_ = true;
                } else if (finalByte == 'l' && inAltScreen_) {
                    lines_ = std::move(savedNormalLines_);
                    if (lines_.empty()) lines_.emplace_back();
                    cursorRow_ = savedCursorRow_;
                    cursorCol_ = savedCursorCol_;
                    scrollTop_ = 0;
                    scrollBottom_ = static_cast<std::size_t>(std::max(1, screenRows_) - 1);
                    inAltScreen_ = false;
                }
            }
        }
        return;
    }

    const auto nums = parseCsiNumbers(params);
    auto arg = [&](std::size_t idx, int defVal) -> int {
        if (idx >= nums.size() || nums[idx] <= 0) return defVal;
        return nums[idx];
    };

    switch (finalByte) {
    case 'm': {
        if (params.empty()) {
            currentFg_ = { 241, 245, 249, 255 };
            currentHasBg_ = false;
            currentInverse_ = false;
            return;
        }
        for (std::size_t i = 0; i < nums.size(); ++i) {
            const int code = nums[i];
            if (code == 0) {
                currentFg_ = { 241, 245, 249, 255 };
                currentHasBg_ = false;
                currentInverse_ = false;
            } else if (code == 7) {
                currentInverse_ = true;
            } else if (code == 27) {
                currentInverse_ = false;
            } else if (code >= 30 && code <= 37) {
                currentFg_ = ansiColor(code - 30, false);
            } else if (code >= 90 && code <= 97) {
                currentFg_ = ansiColor(code - 90, true);
            } else if (code == 39) {
                currentFg_ = { 241, 245, 249, 255 };
            } else if (code >= 40 && code <= 47) {
                currentBg_ = ansiColor(code - 40, false);
                currentHasBg_ = true;
            } else if (code >= 100 && code <= 107) {
                currentBg_ = ansiColor(code - 100, true);
                currentHasBg_ = true;
            } else if (code == 49) {
                currentHasBg_ = false;
            } else if ((code == 38 || code == 48) && i + 2 < nums.size() && nums[i + 1] == 5) {
                const Color col = xterm256Color(nums[i + 2]);
                if (code == 38) currentFg_ = col;
                else { currentBg_ = col; currentHasBg_ = true; }
                i += 2;
            } else if ((code == 38 || code == 48) && i + 4 < nums.size() && nums[i + 1] == 2) {
                const Color col {
                    static_cast<std::uint8_t>(std::clamp(nums[i + 2], 0, 255)),
                    static_cast<std::uint8_t>(std::clamp(nums[i + 3], 0, 255)),
                    static_cast<std::uint8_t>(std::clamp(nums[i + 4], 0, 255)),
                    255
                };
                if (code == 38) currentFg_ = col;
                else { currentBg_ = col; currentHasBg_ = true; }
                i += 4;
            }
        }
        break;
    }
    case 'H':
    case 'f': {
        const std::size_t r = static_cast<std::size_t>(std::max(1, arg(0, 1)) - 1);
        const std::size_t c = static_cast<std::size_t>(std::max(1, arg(1, 1)) - 1);
        cursorRow_ = std::min(r, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
        cursorCol_ = std::min(c, static_cast<std::size_t>(std::max(1, screenCols_) - 1));
        (void)activeRowLocked(cursorRow_);
        break;
    }
    case 'A': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorRow_ = (cursorRow_ > n) ? (cursorRow_ - n) : 0;
        break;
    }
    case 'B':
    case 'e': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorRow_ = std::min(cursorRow_ + n, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
        (void)activeRowLocked(cursorRow_);
        break;
    }
    case 'C':
    case 'a': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorCol_ = std::min(cursorCol_ + n, static_cast<std::size_t>(std::max(1, screenCols_) - 1));
        break;
    }
    case 'D': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorCol_ = (cursorCol_ > n) ? (cursorCol_ - n) : 0;
        break;
    }
    case 'G':
    case '`': {
        const std::size_t c = static_cast<std::size_t>(std::max(1, arg(0, 1)) - 1);
        cursorCol_ = std::min(c, static_cast<std::size_t>(std::max(1, screenCols_) - 1));
        break;
    }
    case 'b': {
        const std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(arg(0, 1)),
                                                    static_cast<std::size_t>(std::max(1, screenCols_) * 2));
        for (std::size_t k = 0; k < n; ++k) {
            putCharLocked(lastGraphicCh_, lastGraphicCp_);
        }
        break;
    }
    case 'r': {
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t top = static_cast<std::size_t>(std::max(1, arg(0, 1)) - 1);
        const std::size_t bot = static_cast<std::size_t>(std::max(1, arg(1, static_cast<int>(visRows))) - 1);
        if (top < bot && bot < visRows) {
            scrollTop_ = top;
            scrollBottom_ = bot;
        } else {
            scrollTop_ = 0;
            scrollBottom_ = visRows - 1;
        }
        cursorRow_ = 0;
        cursorCol_ = 0;
        break;
    }
    case 'd': {
        const std::size_t r = static_cast<std::size_t>(std::max(1, arg(0, 1)) - 1);
        cursorRow_ = std::min(r, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
        (void)activeRowLocked(cursorRow_);
        break;
    }
    case 'E': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorRow_ = std::min(cursorRow_ + n, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
        cursorCol_ = 0;
        (void)activeRowLocked(cursorRow_);
        break;
    }
    case 'F': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        cursorRow_ = (cursorRow_ > n) ? (cursorRow_ - n) : 0;
        cursorCol_ = 0;
        break;
    }
    case 'X': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        auto& row = activeRowLocked(cursorRow_);
        const std::size_t end = std::min(cursorCol_ + n, row.size());
        for (std::size_t i = cursorCol_; i < end; ++i) row[i] = TerminalCell {};
        break;
    }
    case 'P': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        auto& row = activeRowLocked(cursorRow_);
        if (cursorCol_ < row.size()) {
            const std::size_t del = std::min(n, row.size() - cursorCol_);
            row.erase(
                row.begin() + static_cast<std::ptrdiff_t>(cursorCol_),
                row.begin() + static_cast<std::ptrdiff_t>(cursorCol_ + del)
            );
        }
        break;
    }
    case '@': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        auto& row = activeRowLocked(cursorRow_);
        if (cursorCol_ <= row.size()) {
            row.insert(row.begin() + static_cast<std::ptrdiff_t>(cursorCol_), n, TerminalCell {});
            if (row.size() > static_cast<std::size_t>(screenCols_)) {
                row.resize(static_cast<std::size_t>(screenCols_));
            }
        }
        break;
    }
    case 'L': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t regTop = std::min(scrollTop_, visRows - 1);
        const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
        if (cursorRow_ < regTop || cursorRow_ > regBot) break;
        while (lines_.size() < visRows) lines_.emplace_back();
        const std::size_t screenTop = lines_.size() - visRows;
        const std::size_t insertPos = screenTop + cursorRow_;
        const std::size_t botPos = screenTop + regBot;
        const std::size_t count = std::min(n, regBot - cursorRow_ + 1);
        for (std::size_t k = 0; k < count; ++k) {
            lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(botPos));
            lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(insertPos), std::vector<TerminalCell> {});
        }
        break;
    }
    case 'M': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t regTop = std::min(scrollTop_, visRows - 1);
        const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
        if (cursorRow_ < regTop || cursorRow_ > regBot) break;
        while (lines_.size() < visRows) lines_.emplace_back();
        const std::size_t screenTop = lines_.size() - visRows;
        const std::size_t delPos = screenTop + cursorRow_;
        const std::size_t botPos = screenTop + regBot;
        const std::size_t count = std::min(n, regBot - cursorRow_ + 1);
        for (std::size_t k = 0; k < count; ++k) {
            lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(delPos));
            lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(botPos), std::vector<TerminalCell> {});
        }
        break;
    }
    case 'S': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t regTop = std::min(scrollTop_, visRows - 1);
        const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
        if (regTop == 0 && regBot == visRows - 1) {
            for (std::size_t k = 0; k < n; ++k) {
                lines_.emplace_back();
                trimScrollbackLocked();
            }
        } else {
            while (lines_.size() < visRows) lines_.emplace_back();
            const std::size_t screenTop = lines_.size() - visRows;
            const std::size_t count = std::min(n, regBot - regTop + 1);
            for (std::size_t k = 0; k < count; ++k) {
                lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regTop));
                lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regBot), std::vector<TerminalCell> {});
            }
        }
        break;
    }
    case 'T': {
        const std::size_t n = static_cast<std::size_t>(arg(0, 1));
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t regTop = std::min(scrollTop_, visRows - 1);
        const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
        while (lines_.size() < visRows) lines_.emplace_back();
        const std::size_t screenTop = lines_.size() - visRows;
        const std::size_t count = std::min(n, regBot - regTop + 1);
        for (std::size_t k = 0; k < count; ++k) {
            lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regBot));
            lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regTop), std::vector<TerminalCell> {});
        }
        break;
    }
    case 's': {
        savedCursorRow_ = cursorRow_;
        savedCursorCol_ = cursorCol_;
        break;
    }
    case 'u': {
        cursorRow_ = std::min(savedCursorRow_, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
        cursorCol_ = std::min(savedCursorCol_, static_cast<std::size_t>(std::max(1, screenCols_) - 1));
        break;
    }
    case 'J': {
        const int mode = nums.empty() ? 0 : nums[0];
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t screenTop = (lines_.size() > visRows) ? (lines_.size() - visRows) : 0;
        if (mode == 2) {
            for (std::size_t idx = screenTop; idx < lines_.size(); ++idx) {
                lines_[idx].clear();
            }
        } else if (mode == 3) {
            lines_.clear();
            lines_.assign(visRows, {});
        } else if (mode == 1) {
            auto& cur = activeRowLocked(cursorRow_);
            const std::size_t endCol = std::min(cursorCol_ + 1, cur.size());
            for (std::size_t c = 0; c < endCol; ++c) cur[c] = TerminalCell {};
            const std::size_t curAbs = screenTop + std::min(cursorRow_, visRows - 1);
            for (std::size_t idx = screenTop; idx < curAbs && idx < lines_.size(); ++idx) {
                lines_[idx].clear();
            }
        } else if (mode == 0) {
            auto& cur = activeRowLocked(cursorRow_);
            if (cursorCol_ < cur.size()) cur.resize(cursorCol_);
            for (std::size_t idx = screenTop + cursorRow_ + 1; idx < lines_.size(); ++idx) {
                lines_[idx].clear();
            }
        }
        break;
    }
    case 'K': {
        const int mode = nums.empty() ? 0 : nums[0];
        auto& row = activeRowLocked(cursorRow_);
        if (mode == 0) {
            if (cursorCol_ < row.size()) row.resize(cursorCol_);
        } else if (mode == 1) {
            const std::size_t end = std::min(cursorCol_ + 1, row.size());
            for (std::size_t i = 0; i < end; ++i) row[i] = TerminalCell {};
        } else if (mode == 2) {
            row.clear();
        }
        break;
    }
    default:
        break;
    }
}

void TerminalBuffer::processByteLocked(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    switch (parseState_) {
    case ParseState::Esc:
        if (c == '[') {
            csiBuf_.clear();
            parseState_ = ParseState::Csi;
        } else if (c == ']') {
            parseState_ = ParseState::Osc;
        } else if (c == 'M') {
            const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
            const std::size_t regTop = std::min(scrollTop_, visRows - 1);
            const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
            if (cursorRow_ == regTop) {
                while (lines_.size() < visRows) lines_.emplace_back();
                const std::size_t screenTop = lines_.size() - visRows;
                lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regBot));
                lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regTop), std::vector<TerminalCell> {});
            } else if (cursorRow_ > 0) {
                --cursorRow_;
            }
            parseState_ = ParseState::Normal;
        } else if (c == '7') {
            savedCursorRow_ = cursorRow_;
            savedCursorCol_ = cursorCol_;
            parseState_ = ParseState::Normal;
        } else if (c == '8') {
            cursorRow_ = std::min(savedCursorRow_, static_cast<std::size_t>(std::max(1, screenRows_) - 1));
            cursorCol_ = std::min(savedCursorCol_, static_cast<std::size_t>(std::max(1, screenCols_) - 1));
            parseState_ = ParseState::Normal;
        } else {
            parseState_ = ParseState::Normal;
        }
        return;
    case ParseState::Csi:
        if (u >= 0x40 && u <= 0x7e) {
            handleCsiLocked(csiBuf_, c);
            csiBuf_.clear();
            parseState_ = ParseState::Normal;
        } else if (csiBuf_.size() < 64) {
            csiBuf_.push_back(c);
        }
        return;
    case ParseState::Osc:
        if (u == 0x07) {
            parseState_ = ParseState::Normal;
        } else if (u == 0x1b) {
            parseState_ = ParseState::OscEsc;
        }
        return;
    case ParseState::OscEsc:
        parseState_ = ParseState::Normal;
        return;
    case ParseState::Normal:
        break;
    }

    if (utf8Remaining_ > 0) {
        if ((u & 0xC0) == 0x80) {
            utf8Codepoint_ = (utf8Codepoint_ << 6) | (u & 0x3F);
            --utf8Remaining_;
            if (utf8Remaining_ == 0) {
                putCharLocked(mapUnicodeToAscii(utf8Codepoint_), utf8Codepoint_);
            }
            return;
        }
        utf8Remaining_ = 0;
    }
    if (u >= 0xC0) {
        if ((u & 0xE0) == 0xC0) { utf8Codepoint_ = u & 0x1F; utf8Remaining_ = 1; return; }
        if ((u & 0xF0) == 0xE0) { utf8Codepoint_ = u & 0x0F; utf8Remaining_ = 2; return; }
        if ((u & 0xF8) == 0xF0) { utf8Codepoint_ = u & 0x07; utf8Remaining_ = 3; return; }
        return;
    }

    if (u == 0x1b) {
        parseState_ = ParseState::Esc;
        return;
    }
    if (c == '\r') {
        cursorCol_ = 0;
        return;
    }
    if (c == '\n') {
        const std::size_t visRows = static_cast<std::size_t>(std::max(1, screenRows_));
        const std::size_t regTop = std::min(scrollTop_, visRows - 1);
        const std::size_t regBot = std::min(scrollBottom_, visRows - 1);
        if (cursorRow_ == regBot) {
            if (regTop == 0 && regBot == visRows - 1) {
                lines_.emplace_back();
                trimScrollbackLocked();
            } else {
                while (lines_.size() < visRows) lines_.emplace_back();
                const std::size_t screenTop = lines_.size() - visRows;
                lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regTop));
                lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(screenTop + regBot), std::vector<TerminalCell> {});
            }
        } else if (cursorRow_ + 1 < visRows) {
            ++cursorRow_;
            (void)activeRowLocked(cursorRow_);
        }
        return;
    }
    if (c == '\b' || u == 0x7f) {
        if (cursorCol_ > 0) --cursorCol_;
        return;
    }
    if (c == '\t') {
        const std::size_t spaces = 4 - (cursorCol_ % 4);
        for (std::size_t i = 0; i < spaces; ++i) putCharLocked(' ');
        return;
    }
    if (u >= 32 && u <= 126) {
        putCharLocked(c);
    }
}

} // namespace kitterm

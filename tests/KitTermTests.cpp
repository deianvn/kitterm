#include "kitterm/KitTerm.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#define REQUIRE(cond)                                                                              \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__ << ": " << #cond << "\n";       \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace {

void testVtAnsiRepAndScrollRegions() {
    kitterm::TerminalBuffer buf;
    buf.resize(60, 10);

    // SGR colors + CSI b (REP) + Unicode block elements
    buf.feed("\x1b[32m\xe2\x96\x88\x1b[4b\x1b[0m 93.99%");
    const auto snap = buf.snapshot();
    REQUIRE(!snap.lines.empty());
    REQUIRE(snap.lines[0].size() >= 12);
    for (int i = 0; i < 5; ++i) {
        REQUIRE(snap.lines[0][i].cp == 0x2588); // █ repeated 5 times total
    }
    const auto plain = buf.plainLines();
    REQUIRE(plain[0].find("##### 93.99%") != std::string::npos);

    // CSI 2 J must clear screen WITHOUT resetting cursor position
    buf.feed("\x1b[3;5Hhello\x1b[2J!");
    const auto s2 = buf.snapshot();
    REQUIRE(s2.cursorRow == 2);
    REQUIRE(s2.cursorCol == 10);

    // DECSTBM scroll region (rows 2..4)
    buf.clear();
    buf.feed("HEADER\r\nLINE1\r\nLINE2\r\nLINE3\r\nFOOTER");
    buf.feed("\x1b[2;4r\x1b[4;1H\nLINE4");
    const auto p2 = buf.plainLines();
    REQUIRE(p2[0] == "HEADER");
    REQUIRE(p2[1] == "LINE2");
    REQUIRE(p2[2] == "LINE3");
    REQUIRE(p2[3] == "LINE4");
    REQUIRE(p2[4] == "FOOTER");

    // Alt-screen switch & restore + DECCKM
    buf.feed("\x1b[?1049h\x1b[?1hALT");
    REQUIRE(buf.inAltScreen());
    REQUIRE(buf.appCursorKeys());
    buf.feed("\x1b[?1l\x1b[?1049l");
    REQUIRE(!buf.inAltScreen());
    REQUIRE(!buf.appCursorKeys());
    REQUIRE(buf.plainLines()[0] == "HEADER");
}

void testPtyProcessEcho() {
#if !defined(_WIN32)
    kitterm::TerminalBuffer buf;
    kitterm::PtyProcess pty;
    REQUIRE(pty.start("", "/bin/sh", 80, 24, [&](std::string_view chunk) {
        buf.feed(chunk);
    }));
    REQUIRE(pty.isRunning());
    REQUIRE(pty.write("echo KITTERM_OK\r"));

    bool found = false;
    for (int i = 0; i < 40 && !found; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        for (const auto& line : buf.plainLines()) {
            if (line.find("KITTERM_OK") != std::string::npos) {
                found = true;
                break;
            }
        }
    }
    pty.stop();
    REQUIRE(found);
#endif
}

} // namespace

int main() {
    testVtAnsiRepAndScrollRegions();
    testPtyProcessEcho();
    std::cout << "kitterm_tests: ALL PASSED\n";
    return 0;
}

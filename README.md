# KitTerm

Embeddable C++20 PTY and VT100/xterm terminal engine (`KitTerm::core`) with an optional KitUI renderer widget (`KitTerm::ui`).

## Architecture
- **`KitTerm::core`** — Zero UI dependencies. Provides `kitterm::PtyProcess` (POSIX PTY lifecycle, `TIOCSWINSZ` resize, non-blocking I/O) and `kitterm::TerminalBuffer` (thread-safe VT100/xterm/ANSI/UTF-8 parser with 256/truecolor SGR, alternate screen buffers, DECCKM, `CSI b` REP, `CSI r` DECSTBM scroll regions, and scrollback).
- **`KitTerm::ui`** — Optional KitUI widget (`kitterm::ui::TerminalView`) with theme integration, crisp vector rendering of Unicode block elements, box-drawing lines, and braille spinners, smooth scrolling, and full TUI keyboard forwarding.

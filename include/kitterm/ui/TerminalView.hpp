#pragma once

#include "kitterm/PtyProcess.hpp"
#include "kitterm/TerminalBuffer.hpp"

#include "kitui/SmoothScroll.hpp"
#include "kitui/Theme.hpp"
#include "kitui/Types.hpp"

#include <kit2d/core/Events.hpp>
#include <kit2d/core/Graphics.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace kitterm::ui {

// Interactive KitUI terminal widget backed by KitTerm::core (PtyProcess + TerminalBuffer).
// Supports 2D cursor addressing, alternate screen buffers, SGR 256/truecolor, reverse video,
// scroll regions, crisp vector block/box-drawing/braille glyphs, smooth scroll, and TUI keys.
class TerminalView {
public:
    TerminalView() = default;
    ~TerminalView();

    TerminalView(const TerminalView&) = delete;
    TerminalView& operator=(const TerminalView&) = delete;

    bool start(const std::string& workingDir = "", const std::string& shellPath = "");
    void stop();
    bool isRunning() const noexcept { return pty_.isRunning(); }
    bool isBusy() const noexcept { return pty_.isRunning() && buffer_.isActiveRecently(1200); }

    bool writeInput(std::string_view data);
    void feedOutput(std::string_view bytes);

    void clear();
    std::vector<std::string> plainLines() const;

    TerminalBuffer& buffer() noexcept { return buffer_; }
    const TerminalBuffer& buffer() const noexcept { return buffer_; }

    bool handleFrame(kitui::RectF viewport, const kit2d::EventFrame& frame, bool hasFocus);
    void render(kit2d::Graphics& g, const kitui::Theme& theme, kitui::RectF viewport, bool hasFocus) const;

private:
    void updatePtySize(int cols, int rows);

    TerminalBuffer buffer_;
    PtyProcess pty_;
    kitui::SmoothScroll scrollFromBottom_;
    bool ctrlHeld_ { false };
    bool shiftHeld_ { false };
};

} // namespace kitterm::ui

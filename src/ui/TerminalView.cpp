#include "kitterm/ui/TerminalView.hpp"

#include "kitui/TextRenderer.hpp"
#include "kitui/Widgets.hpp"

#include <algorithm>
#include <cmath>

namespace kitterm::ui {
namespace {

kit2d::Color toKit2d(Color c) noexcept {
    return { c.r, c.g, c.b, c.a };
}

void setColor(kit2d::Graphics& g, kit2d::Color c) {
    g.setColor(c.r, c.g, c.b, c.a);
}

bool isVectorGlyph(std::uint32_t cp) noexcept {
    return (cp >= 0x2500 && cp <= 0x259F) || // Box Drawing + Block Elements
           (cp >= 0x2800 && cp <= 0x28FF) || // Braille Patterns (CLI spinners)
           cp == 0x25A0 || cp == 0x25AA || cp == 0x25CF || cp == 0x2022;
}

void drawVectorGlyph(kit2d::Graphics& g, std::uint32_t cp, float x, float y, float cw, float lh, kit2d::Color fg) {
    using kitui::draw::toIntRect;

    // 1. Block Elements (U+2580..U+259F)
    if (cp == 0x2588) {
        setColor(g, fg);
        g.fillRect(toIntRect({ x, y, cw + 0.5f, lh }));
        return;
    }
    if (cp >= 0x2589 && cp <= 0x258F) {
        const float frac = static_cast<float>(8 - (cp - 0x2588)) / 8.0f;
        setColor(g, fg);
        g.fillRect(toIntRect({ x, y, std::max(1.0f, cw * frac), lh }));
        return;
    }
    if (cp >= 0x2581 && cp <= 0x2587) {
        const float frac = static_cast<float>(cp - 0x2580) / 8.0f;
        const float bh = std::max(1.0f, lh * frac);
        setColor(g, fg);
        g.fillRect(toIntRect({ x, y + lh - bh, cw + 0.5f, bh }));
        return;
    }
    if (cp == 0x2580) {
        setColor(g, fg);
        g.fillRect(toIntRect({ x, y, cw + 0.5f, lh * 0.5f }));
        return;
    }
    if (cp == 0x2590) {
        setColor(g, fg);
        g.fillRect(toIntRect({ x + cw * 0.5f, y, cw * 0.5f + 0.5f, lh }));
        return;
    }
    if (cp == 0x2591 || cp == 0x2592 || cp == 0x2593) {
        const float alphaScale = (cp == 0x2591) ? 0.22f : ((cp == 0x2592) ? 0.48f : 0.76f);
        setColor(g, { fg.r, fg.g, fg.b, static_cast<std::uint8_t>(std::round(static_cast<float>(fg.a) * alphaScale)) });
        g.fillRect(toIntRect({ x, y, cw + 0.5f, lh }));
        return;
    }
    if (cp == 0x25A0 || cp == 0x25AA) {
        const float sz = std::max(3.0f, std::min(cw, lh) * (cp == 0x25AA ? 0.45f : 0.65f));
        setColor(g, fg);
        g.fillRect(toIntRect({ x + (cw - sz) * 0.5f, y + (lh - sz) * 0.5f, sz, sz }));
        return;
    }
    if (cp == 0x25CF || cp == 0x2022) {
        const float sz = std::max(3.0f, std::min(cw, lh) * (cp == 0x25CF ? 0.5f : 0.36f));
        setColor(g, fg);
        g.fillRect(toIntRect({ x + (cw - sz) * 0.5f, y + (lh - sz) * 0.5f, sz, sz }));
        return;
    }

    // 2. Braille Patterns (U+2800..U+28FF)
    if (cp >= 0x2800 && cp <= 0x28FF) {
        const std::uint32_t bits = cp - 0x2800;
        const float dot = std::max(1.5f, std::min(cw * 0.24f, lh * 0.14f));
        const float colX[2] = { x + cw * 0.22f, x + cw * 0.58f };
        const float rowY[4] = { y + lh * 0.14f, y + lh * 0.36f, y + lh * 0.58f, y + lh * 0.80f };
        static constexpr int kBitCol[8] = { 0, 0, 0, 1, 1, 1, 0, 1 };
        static constexpr int kBitRow[8] = { 0, 1, 2, 0, 1, 2, 3, 3 };
        setColor(g, fg);
        for (int b = 0; b < 8; ++b) {
            if (bits & (1u << b)) {
                g.fillRect(toIntRect({ colX[kBitCol[b]], rowY[kBitRow[b]], dot, dot }));
            }
        }
        return;
    }

    // 3. Box Drawing (U+2500..U+257F)
    const float mx = std::floor(x + cw * 0.5f);
    const float my = std::floor(y + lh * 0.5f);
    const float thick = (cp == 0x2501 || cp == 0x2503) ? 2.0f : 1.0f;
    bool left = false, right = false, up = false, down = false;
    switch (cp) {
    case 0x2500: case 0x2501: case 0x2550: case 0x2504: case 0x2508: left = right = true; break;
    case 0x2502: case 0x2503: case 0x2551: case 0x2506: case 0x250A: up = down = true; break;
    case 0x250C: case 0x250F: case 0x2554: case 0x256D: right = down = true; break;
    case 0x2510: case 0x2513: case 0x2557: case 0x256E: left = down = true; break;
    case 0x2514: case 0x2517: case 0x255A: case 0x2570: right = up = true; break;
    case 0x2518: case 0x251B: case 0x255D: case 0x256F: left = up = true; break;
    case 0x251C: case 0x2523: case 0x2560: up = down = right = true; break;
    case 0x2524: case 0x252B: case 0x2563: up = down = left = true; break;
    case 0x252C: case 0x2533: case 0x2566: left = right = down = true; break;
    case 0x2534: case 0x253B: case 0x2569: left = right = up = true; break;
    case 0x253C: case 0x254B: case 0x256C: left = right = up = down = true; break;
    case 0x2574: case 0x2578: left = true; break;
    case 0x2575: case 0x2579: up = true; break;
    case 0x2576: case 0x257A: right = true; break;
    case 0x2577: case 0x257B: down = true; break;
    default: left = right = true; break;
    }
    setColor(g, fg);
    if (left)  g.fillRect(toIntRect({ x, my, (mx - x) + thick, thick }));
    if (right) g.fillRect(toIntRect({ mx, my, (x + cw - mx) + 0.5f, thick }));
    if (up)    g.fillRect(toIntRect({ mx, y, thick, (my - y) + thick }));
    if (down)  g.fillRect(toIntRect({ mx, my, thick, (y + lh - my) + 0.5f }));
}

} // namespace

TerminalView::~TerminalView() {
    stop();
}

bool TerminalView::start(const std::string& workingDir, const std::string& shellPath) {
    return pty_.start(
        workingDir,
        shellPath,
        buffer_.cols(),
        buffer_.rows(),
        [this](std::string_view bytes) { feedOutput(bytes); }
    );
}

void TerminalView::stop() {
    pty_.stop();
}

bool TerminalView::writeInput(std::string_view data) {
    return pty_.write(data);
}

void TerminalView::feedOutput(std::string_view bytes) {
    buffer_.feed(bytes);
    scrollFromBottom_.jumpTo(0.0f);
}

void TerminalView::clear() {
    buffer_.clear();
    scrollFromBottom_.jumpTo(0.0f);
}

std::vector<std::string> TerminalView::plainLines() const {
    return buffer_.plainLines();
}

void TerminalView::updatePtySize(int cols, int rows) {
    if (buffer_.resize(cols, rows)) {
        pty_.resize(cols, rows);
    }
}

bool TerminalView::handleFrame(kitui::RectF viewport, const kit2d::EventFrame& frame, bool hasFocus) {
    bool consumed = false;

    auto& tr = kitui::TextRenderer::instance();
    const float termPx = std::max(10.0f, tr.baseCodeFontPx() - 0.5f);
    const float lineH = std::max(14.0f, std::round(tr.monoLineHeight(termPx) * tr.lineHeightMultiplier()));
    const float charW = std::max(6.0f, tr.monoCharWidth(termPx));
    if (viewport.w > 40.0f && viewport.h > 40.0f) {
        const int cols = std::max(20, static_cast<int>(std::floor((viewport.w - 20.0f) / charW)));
        const int rows = std::max(4, static_cast<int>(std::floor((viewport.h - 14.0f) / lineH)));
        updatePtySize(cols, rows);
    }

    const auto snap = buffer_.snapshot();
    const float totalH = static_cast<float>(snap.lines.size()) * lineH;
    const float maxScroll = snap.inAltScreen ? 0.0f : std::max(0.0f, totalH - (viewport.h - 14.0f));
    scrollFromBottom_.step(maxScroll);

    for (const auto& ptrInput : frame.pointerEvents) {
        if (const auto* ptr = std::get_if<kit2d::PointerEvent>(&ptrInput)) {
            if (viewport.contains(ptr->x, ptr->y) && (ptr->scrollY != 0 || std::fabs(ptr->scrollDeltaY) > 1e-4f)) {
                if (snap.inAltScreen) {
                    const float dy = std::fabs(ptr->scrollDeltaY) > 1e-4f ? ptr->scrollDeltaY : static_cast<float>(ptr->scrollY);
                    writeInput(dy > 0.0f ? "\x1b[A" : "\x1b[B");
                } else {
                    scrollFromBottom_.addWheelDelta(ptr->scrollDeltaY, ptr->scrollY, lineH * 1.1f, /*invert=*/true);
                }
                consumed = true;
            }
        }
    }

    if (!hasFocus) return consumed;

    for (const auto& ctrlEv : frame.controls) {
        const auto* keyEv = std::get_if<kit2d::KeyEvent>(&ctrlEv);
        if (!keyEv) continue;

        if (keyEv->key == kit2d::Key::ControlLeft || keyEv->key == kit2d::Key::ControlRight) {
            ctrlHeld_ = keyEv->pressed;
            continue;
        }
        if (keyEv->key == kit2d::Key::ShiftLeft || keyEv->key == kit2d::Key::ShiftRight) {
            shiftHeld_ = keyEv->pressed;
            continue;
        }
        if (!keyEv->pressed) continue;

        if (ctrlHeld_) {
            if (keyEv->key == kit2d::Key::C) { writeInput("\x03"); consumed = true; continue; }
            if (keyEv->key == kit2d::Key::D) { writeInput("\x04"); consumed = true; continue; }
            if (keyEv->key == kit2d::Key::L) { clear(); writeInput("\x0c"); consumed = true; continue; }
            if (keyEv->key == kit2d::Key::Z) { writeInput("\x1a"); consumed = true; continue; }
            if (keyEv->key == kit2d::Key::A) { writeInput("\x01"); consumed = true; continue; }
            if (keyEv->key == kit2d::Key::E) { writeInput("\x05"); consumed = true; continue; }
            continue;
        }

        const bool appCursor = buffer_.appCursorKeys();
        switch (keyEv->key) {
        case kit2d::Key::Enter:
        case kit2d::Key::KeypadEnter:
            writeInput("\r");
            consumed = true;
            break;
        case kit2d::Key::Space:
            writeInput(" ");
            consumed = true;
            break;
        case kit2d::Key::Escape:
            writeInput("\x1b");
            consumed = true;
            break;
        case kit2d::Key::Backspace:
            writeInput("\x7f");
            consumed = true;
            break;
        case kit2d::Key::Delete:
            writeInput("\x1b[3~");
            consumed = true;
            break;
        case kit2d::Key::Tab:
            writeInput(shiftHeld_ ? "\x1b[Z" : "\t");
            consumed = true;
            break;
        case kit2d::Key::Up:
            writeInput(appCursor ? "\x1bOA" : "\x1b[A");
            consumed = true;
            break;
        case kit2d::Key::Down:
            writeInput(appCursor ? "\x1bOB" : "\x1b[B");
            consumed = true;
            break;
        case kit2d::Key::Right:
            writeInput(appCursor ? "\x1bOC" : "\x1b[C");
            consumed = true;
            break;
        case kit2d::Key::Left:
            writeInput(appCursor ? "\x1bOD" : "\x1b[D");
            consumed = true;
            break;
        case kit2d::Key::Home:
            writeInput(appCursor ? "\x1bOH" : "\x1b[H");
            consumed = true;
            break;
        case kit2d::Key::End:
            writeInput(appCursor ? "\x1bOF" : "\x1b[F");
            consumed = true;
            break;
        case kit2d::Key::PageUp:
            writeInput("\x1b[5~");
            consumed = true;
            break;
        case kit2d::Key::PageDown:
            writeInput("\x1b[6~");
            consumed = true;
            break;
        default:
            if (keyEv->text >= 32 && keyEv->text <= 126) {
                char ch = keyEv->text;
                writeInput({ &ch, 1 });
                consumed = true;
            }
            break;
        }
    }
    return consumed;
}

void TerminalView::render(kit2d::Graphics& g, const kitui::Theme& theme, kitui::RectF viewport, bool hasFocus) const {
    if (viewport.w <= 0.0f || viewport.h <= 0.0f) return;

    using kitui::draw::toIntRect;
    const kit2d::Rect clip = toIntRect(viewport);
    g.setClipRect(&clip);

    const kit2d::Color defaultBg = theme.background;
    setColor(g, defaultBg);
    g.fillRect(clip);

    setColor(g, theme.panelBorder);
    g.fillRect(toIntRect({ viewport.x, viewport.y, 1.0f, viewport.h }));
    g.fillRect(toIntRect({ viewport.right() - 1.0f, viewport.y, 1.0f, viewport.h }));
    g.fillRect(toIntRect({ viewport.x, viewport.bottom() - 1.0f, viewport.w, 1.0f }));

    auto& tr = kitui::TextRenderer::instance();
    const float termPx = std::max(10.0f, tr.baseCodeFontPx() - 0.5f);
    const float lineH = std::max(14.0f, std::round(tr.monoLineHeight(termPx) * tr.lineHeightMultiplier()));
    const float charW = std::max(6.0f, tr.monoCharWidth(termPx));

    const auto snap = buffer_.snapshot();
    const std::size_t visRows = static_cast<std::size_t>(std::max(1, snap.rows));
    const std::size_t screenTop = (snap.lines.size() > visRows) ? (snap.lines.size() - visRows) : 0;

    const float totalH = static_cast<float>(snap.lines.size()) * lineH;
    const float bottomOffset = snap.inAltScreen
        ? 0.0f
        : std::max(0.0f, totalH - (viewport.h - 14.0f) - scrollFromBottom_.offset());
    const std::size_t firstLine = snap.inAltScreen
        ? 0
        : static_cast<std::size_t>(std::max(0.0f, std::floor(bottomOffset / lineH)));
    const std::size_t visCount = static_cast<std::size_t>(std::ceil(viewport.h / lineH)) + 2;
    const std::size_t endLine = std::min(snap.lines.size(), firstLine + visCount);

    for (std::size_t i = firstLine; i < endLine; ++i) {
        const float y = viewport.y + 8.0f + static_cast<float>(i) * lineH - bottomOffset;
        const auto& row = snap.lines[i];

        std::size_t c = 0;
        while (c < row.size()) {
            const auto& first = row[c];
            if (isVectorGlyph(first.cp)) {
                const float rx = viewport.x + 10.0f + static_cast<float>(c) * charW;
                if (rx <= viewport.right()) {
                    kit2d::Color fg = toKit2d(first.fg);
                    if (theme.isLight && fg.r > 200 && fg.g > 200 && fg.b > 200) fg = theme.textPrimary;
                    kit2d::Color bg = first.hasBg ? toKit2d(first.bg) : defaultBg;
                    if (first.inverse) {
                        std::swap(fg, bg);
                        setColor(g, bg);
                        g.fillRect(toIntRect({ rx, y - 1.0f, charW + 0.5f, lineH }));
                    } else if (first.hasBg) {
                        setColor(g, bg);
                        g.fillRect(toIntRect({ rx, y - 1.0f, charW + 0.5f, lineH }));
                    }
                    drawVectorGlyph(g, first.cp, rx, y - 1.0f, charW, lineH, fg);
                }
                ++c;
                continue;
            }

            std::size_t runEnd = c + 1;
            while (runEnd < row.size() &&
                   !isVectorGlyph(row[runEnd].cp) &&
                   row[runEnd].inverse == first.inverse &&
                   row[runEnd].hasBg == first.hasBg &&
                   row[runEnd].fg == first.fg &&
                   row[runEnd].bg == first.bg) {
                ++runEnd;
            }

            std::string runText;
            runText.reserve(runEnd - c);
            for (std::size_t k = c; k < runEnd; ++k) runText.push_back(row[k].ch);

            const float rx = viewport.x + 10.0f + static_cast<float>(c) * charW;
            const float rw = static_cast<float>(runEnd - c) * charW;
            if (rx <= viewport.right()) {
                kit2d::Color fg = toKit2d(first.fg);
                if (theme.isLight && fg.r > 200 && fg.g > 200 && fg.b > 200) fg = theme.textPrimary;
                kit2d::Color bg = first.hasBg ? toKit2d(first.bg) : defaultBg;

                if (first.inverse) {
                    std::swap(fg, bg);
                    setColor(g, bg);
                    g.fillRect(toIntRect({ rx, y - 1.0f, rw, lineH }));
                } else if (first.hasBg) {
                    setColor(g, bg);
                    g.fillRect(toIntRect({ rx, y - 1.0f, rw, lineH }));
                }

                tr.drawMonoText(g, runText, rx, y, termPx, fg);
            }
            c = runEnd;
        }

        if (hasFocus && snap.cursorVisible && i == screenTop + snap.cursorRow) {
            const float cx = viewport.x + 10.0f + static_cast<float>(snap.cursorCol) * charW;
            setColor(g, theme.focusRing);
            g.fillRect(toIntRect({ cx, y, charW, lineH - 2.0f }));
        }
    }

    g.setClipRect(nullptr);
}

} // namespace kitterm::ui

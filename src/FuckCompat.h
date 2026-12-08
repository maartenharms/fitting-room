#pragma once

#include "FUCK/FUCK_API.h"
#include <imgui.h>  // ImVec2/ImVec4, ImGuiCol_/ImGuiStyleVar_, ColorConvertFloat4ToU32

#include <algorithm>  // std::max/std::min - HatchRect solves segments against a rect
#include <cmath>      // std::round - TriangleMark's whole pixels
#include <cstdarg>    // va_list - FUCK::SetTooltip is not variadic
#include <cstdio>     // vsnprintf
#include <string>     // ModalName builds the name both halves of a modal share

namespace OS::ui {
    // ImGui::GetFontSize() == the current font's pixel size == text line height.
    inline float FontSize() { return FUCK::GetTextLineHeight(); }

    // ImGui::GetStyle().<member> replacements (FUCK exposes style vars, not the struct).
    inline ImVec2 FramePadding() { return FUCK::GetStyleVarVec(ImGuiStyleVar_FramePadding); }
    inline ImVec2 ItemSpacing() { return FUCK::GetStyleVarVec(ImGuiStyleVar_ItemSpacing); }
    inline ImVec2 WindowPadding() { return FUCK::GetStyleVarVec(ImGuiStyleVar_WindowPadding); }
    inline float  FrameRounding() { return FUCK::GetStyleVar(ImGuiStyleVar_FrameRounding); }

    // How far a nested block steps in from whatever it sits under
    inline float NestIndent() {
        const float theme  = FUCK::GetStyleVar(ImGuiStyleVar_IndentSpacing);
        const float gutter = ItemSpacing().x;
        if (!(theme > 0.0f)) {
            return 0.0f;  // a theme that indents nothing is left indenting nothing
        }
        return (theme > gutter) ? gutter : theme;
    }

    // The gap a control keeps from the right edge of whatever contains it
    inline float EdgeClearance() { return FramePadding().x; }

    // FUCK's ImGuiCol_ enum is two higher than ours from ImGuiCol_WindowBg on
    inline ImGuiCol FuckCol(ImGuiCol a_idx) {
        return a_idx >= ImGuiCol_WindowBg ? static_cast<ImGuiCol>(a_idx + 2) : a_idx;
    }

    // Push/read a style colour by our enum value, translated to FUCK's. Prefer
    // these over the raw FUCK:: calls anywhere the index is >= ImGuiCol_WindowBg.
    inline void PushStyleColor(ImGuiCol idx, const ImVec4& col) {
        FUCK::PushStyleColor(FuckCol(idx), col);
    }
    inline ImVec4 StyleColor(ImGuiCol idx) { return FUCK::GetStyleColorVec4(FuckCol(idx)); }

    // ImGui::GetColorU32(...) - FUCK returns ImVec4; pack to U32 for draw calls.
    inline ImU32 Col(ImGuiCol idx) { return ImGui::ColorConvertFloat4ToU32(StyleColor(idx)); }
    inline ImU32 Col(const ImVec4& v) { return ImGui::ColorConvertFloat4ToU32(v); }

    inline void SetTooltipF(const char* fmt, ...) {
        va_list args;
        va_start(args, fmt);
        char buf[4096];
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        FUCK::SetTooltip(buf);
    }

    inline std::string FormatF(const char* fmt, ...) {
        va_list args;
        va_start(args, fmt);
        char buf[1024];
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        return std::string(buf);
    }

    inline void RectFilled(const ImVec2& a, const ImVec2& b, ImU32 col, float rounding = 0.0f) {
        FUCK::DrawRectFilled(a, b, ImGui::ColorConvertU32ToFloat4(col), rounding);
    }

    // A frame-shaped fill, cut the theme's way: inverted corners under a theme that uses them
    inline void FrameFilled(const ImVec2& a, const ImVec2& b, ImU32 col) {
        FUCK::DrawThemedRectFilled(a, b, ImGui::ColorConvertU32ToFloat4(col), FrameRounding());
    }

    // ImDrawList::AddImage replacement, and the image sibling of RectFilled: absolute screen rect, straight onto the
    // window draw list
    inline void ImageAt(ImTextureID tex, const ImVec2& a, const ImVec2& b, ImU32 col,
                        bool mirror = false) {
        FUCK::AddImage(tex, a, b, ImVec2(mirror ? 1.0f : 0.0f, 0.0f),
                       ImVec2(mirror ? 0.0f : 1.0f, 1.0f),
                       ImGui::ColorConvertU32ToFloat4(col));
    }

    inline void TextAt(const ImVec2& pos, ImU32 col, const char* text, const char* text_end = nullptr,
                       bool restore = true) {
        [[maybe_unused]] const ImVec2 saved = FUCK::GetCursorScreenPos();
        FUCK::SetCursorScreenPos(pos);
        FUCK::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col));
        FUCK::TextUnformatted(text, text_end);
        FUCK::PopStyleColor();
        if (restore) {
            FUCK::SetCursorScreenPos(saved);
        }
    }

    // FUCK::CalcTextSize takes a label and returns a size; this is the half
    // every caller here wants, and it keeps the button-measuring maths short.
    [[nodiscard]] inline float CalcTextWidth(const char* a_text) {
        return FUCK::CalcTextSize(a_text).x;
    }

    // ---- small marks drawn from primitives, not set as glyphs -------------
    inline void HatchRect(const ImVec2& a_min, const ImVec2& a_max, ImU32 a_col,
                          float a_spacing, float a_thickness) {
        const float in = a_thickness * 0.5f;
        const float x0 = a_min.x + in;
        const float x1 = a_max.x - in;
        const float y0 = a_min.y + in;
        const float y1 = a_max.y - in;
        if (x1 <= x0 || y1 <= y0 || a_spacing <= 0.0f) {
            return;
        }
        const ImVec4 col  = ImGui::ColorConvertU32ToFloat4(a_col);
        const float  step = a_spacing * 1.41421356f;
        for (float c = x0 + y0 + step; c < x1 + y1; c += step) {
            const float xa = std::max(x0, c - y1);
            const float xb = std::min(x1, c - y0);
            if (xb <= xa) {
                continue;
            }
            FUCK::DrawLine(ImVec2(xa, c - xa), ImVec2(xb, c - xb), col, a_thickness);
        }
    }

    // A filled rect whose left edge fades out, drawn as vertical bands
    inline void FadeRectLeft(const ImVec2& a_min, const ImVec2& a_max,
                             const ImVec4& a_col, float a_knee) {
        const float w = a_max.x - a_min.x;
        if (w <= 0.0f || a_max.y <= a_min.y) {
            return;
        }
        const float knee = std::clamp(a_knee, 0.0f, 1.0f) * w;
        if (knee > 0.0f) {
            const int bands = std::clamp(static_cast<int>(knee), 1, 2048);
            for (int i = 0; i < bands; ++i) {
                const float t0 = static_cast<float>(i) / bands;
                const float t1 = static_cast<float>(i + 1) / bands;
                const float t  = (t0 + t1) * 0.5f;
                ImVec4      c  = a_col;
                // smoothstep, so the fade starts and ends without a corner in it.
                c.w *= t * t * (3.0f - 2.0f * t);
                RectFilled(ImVec2(a_min.x + knee * t0, a_min.y),
                           ImVec2(a_min.x + knee * t1, a_max.y), Col(c));
            }
        }
        if (knee < w) {
            RectFilled(ImVec2(a_min.x + knee, a_min.y), a_max, Col(a_col));
        }
    }

    // A solid triangle centred in a rect, pointing left or right. Clockwise in screen space, as only that winding
    // gets the antialiased edge on the outside
    inline void TriangleMark(const ImVec2& a_min, const ImVec2& a_max, ImU32 a_col,
                             float a_height, bool a_right) {
        // Whole pixels, as a fractional edge spreads over two rows, which at this size is most of the mark
        const float  cx   = std::round((a_min.x + a_max.x) * 0.5f);
        const float  cy   = std::round((a_min.y + a_max.y) * 0.5f);
        const float  h    = a_height * 0.5f;
        const float  w    = a_height * 0.42f;
        const float  tip  = a_right ? cx + w : cx - w;
        const float  back = a_right ? cx - w : cx + w;
        const ImVec4 col  = ImGui::ColorConvertU32ToFloat4(a_col);
        if (a_right) {
            FUCK::DrawTriangleFilled(ImVec2(back, cy - h), ImVec2(tip, cy),
                                     ImVec2(back, cy + h), col);
        } else {
            FUCK::DrawTriangleFilled(ImVec2(back, cy + h), ImVec2(tip, cy),
                                     ImVec2(back, cy - h), col);
        }
    }

    // Disabled-colour prose that wraps
    inline void TextDisabledWrapped(const char* a_text) {
        PushStyleColor(ImGuiCol_Text, StyleColor(ImGuiCol_TextDisabled));
        FUCK::TextWrapped("%s", a_text);
        FUCK::PopStyleColor();
    }

    inline std::string ModalName(const char* a_id) { return std::string("##") + a_id; }

    // Ask for a modal
    inline void OpenModal(const char* a_id) { FUCK::OpenPopup(ModalName(a_id).c_str()); }

    // Every modal in this editor goes through here so they cannot drift apart
    [[nodiscard]] inline bool BeginModal(const char* a_id) {
        return FUCK::BeginPopupModal(ModalName(a_id).c_str(), nullptr,
                                     FUCK::WindowFlags::kAutoResize);
    }

    // Fix the next modal's width, and let its height follow its content
    inline void NextModalWidth(float a_width) {
        FUCK::SetNextWindowSize(ImVec2(a_width, 0.0f));
    }

    inline std::string ContextMenuName(const char* a_id) {
        return std::string("##ctx_") + a_id;
    }

    // Ask for a menu.  Call at window scope, from a flag the item set.
    inline void OpenContextMenu(const char* a_id) {
        FUCK::OpenPopup(ContextMenuName(a_id).c_str());
    }

    [[nodiscard]] inline bool BeginContextMenu(const char* a_id) {
        return FUCK::BeginPopup(ContextMenuName(a_id).c_str());
    }

    // One row of a menu
    [[nodiscard]] inline bool ContextMenuItem(const char* a_label) {
        if (FUCK::Selectable(a_label)) {
            FUCK::CloseCurrentPopup();
            return true;
        }
        return false;
    }

    inline void EndContextMenu() { FUCK::EndPopup(); }

    // True on the frame the item just submitted was right-clicked
    [[nodiscard]] inline bool ItemRightClicked() {
        return FUCK::IsItemHovered() && FUCK::IsMouseClicked(1);
    }

    // Put the cursor where a row of two buttons will sit centred
    inline void CentreTwoButtons(const char* a_first, const char* a_second) {
        const float pad   = FramePadding().x * 2.0f;
        const float total = CalcTextWidth(a_first) + CalcTextWidth(a_second) + pad * 2.0f +
                            ItemSpacing().x;
        const float avail = FUCK::GetContentRegionAvail().x;
        if (avail > total) {
            FUCK::SetCursorPosX(FUCK::GetCursorPos().x + (avail - total) * 0.5f);
        }
    }

    // The three-button sibling, for a Back / Next / Skip row
    inline void CentreThreeButtons(const char* a_first, const char* a_second,
                                   const char* a_third) {
        const float pad   = FramePadding().x * 2.0f;
        const float total = CalcTextWidth(a_first) + CalcTextWidth(a_second) +
                            CalcTextWidth(a_third) + pad * 3.0f + ItemSpacing().x * 2.0f;
        const float avail = FUCK::GetContentRegionAvail().x;
        if (avail > total) {
            FUCK::SetCursorPosX(FUCK::GetCursorPos().x + (avail - total) * 0.5f);
        }
    }

    // Centres a row of mixed items. Its width is measured as it's drawn and
    // used on the next frame, so the caller keeps a_width between frames
    class CentredRow {
    public:
        explicit CentredRow(float& a_width) : width_(a_width) {
            const float avail = FUCK::GetContentRegionAvail().x;
            if (width_ > 0.0f && avail > width_) {
                FUCK::SetCursorPosX(FUCK::GetCursorPos().x + (avail - width_) * 0.5f);
            }
            startX_ = FUCK::GetCursorScreenPos().x;
        }
        // Call right after the row's last item
        void End() { width_ = FUCK::GetItemRectMax().x - startX_; }

    private:
        float& width_;
        float  startX_ = 0.0f;
    };

    // FLICK's own text size for the scope it lives in, for tabs and the rail,
    // so they match other FLICK menus rather than the editor's smaller text
    struct FullSizeFont {
        FullSizeFont() { FUCK::PushFontScaled(FUCK::GetFont(FUCK::Font::kRegular), 1.0f); }
        ~FullSizeFont() { FUCK::PopFont(); }
        FullSizeFont(const FullSizeFont&)            = delete;
        FullSizeFont& operator=(const FullSizeFont&) = delete;
    };

    // A section's rows indented under its header, as FLICK's sticky lists do,
    // for the scope it lives in
    struct HeaderIndent {
        HeaderIndent() { FUCK::Indent(); }
        ~HeaderIndent() { FUCK::Unindent(); }
        HeaderIndent(const HeaderIndent&)            = delete;
        HeaderIndent& operator=(const HeaderIndent&) = delete;
    };

    // A FUCK button that reports its own hover and rect, for a tooltip or a tutorial anchor
    struct ButtonResult {
        bool   clicked{ false };
        bool   hovered{ false };
        ImVec2 min{};
        ImVec2 max{};
    };

    namespace detail {
        inline float g_buttonHeight = 0.0f;
        // What the last fitted footer came to, which a page's first frame starts from, as every page's row is alike
        inline float g_footerHeight = 0.0f;
        inline float g_footerRow    = 0.0f;
    }

    [[nodiscard]] inline ButtonResult Button(const char* a_label, bool a_disabled = false, float a_minTextWidth = 0.0f) {
        FUCK::BeginDisabled(a_disabled);
        const bool pressed = FUCK::Button(a_label, false, a_minTextWidth);
        FUCK::EndDisabled();
        ButtonResult r;
        r.clicked              = pressed && !a_disabled;
        r.hovered              = FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
        r.min                  = FUCK::GetItemRectMin();
        r.max                  = FUCK::GetItemRectMax();
        detail::g_buttonHeight = r.max.y - r.min.y;
        return r;
    }

    // A FUCK button's height, as last drawn, for lining something else up with one
    [[nodiscard]] inline float ButtonHeight() {
        return detail::g_buttonHeight > 0.0f ? detail::g_buttonHeight : FUCK::GetFrameHeight();
    }

    // The room kept under a page's panes for the button row beneath them. It's fitted to the row as drawn, so a
    // separator or a taller button can't push the row off the bottom
    class FooterFit {
    public:
        // What to take off the panes' height. Until this page's row has drawn once, what another page's came to, so it opens
        // already in place rather than settling
        [[nodiscard]] float Height() {
            _used  = _height > 0.0f                 ? _height :
                     detail::g_footerHeight > 0.0f ? detail::g_footerHeight :
                                                     FUCK::GetFrameHeightWithSpacing() * 2.0f;
            _asked = true;
            return _used;
        }

        // Before the row, in the window the panes are in: moves it down to end at the window's bottom, whatever the panes above
        // came to, so every page's row sits at the same level
        void Pin() {
            const float top  = FUCK::GetCursorPos().y;
            const float rowH = _rowH > 0.0f ? _rowH : detail::g_footerRow;
            const float y    = top + FUCK::GetContentRegionAvail().y - rowH;
            _gap             = rowH > 0.0f && y > top ? y - top : 0.0f;
            FUCK::SetCursorPosY(top + _gap);
            _rowTop       = top + _gap;
            _rowTopScreen = FUCK::GetCursorScreenPos().y;
            _pinned       = true;
        }

        // After the row, in the window the panes are in. A pinned row's gap goes back to the panes
        void Fit() {
            if (_pinned) {
                _pinned = false;
                // The lower of where the cursor ended and the last item's bottom plus spacing, as a row that ends on a
                // SameLine leaves the cursor up at its top
                const float byCursor = FUCK::GetCursorPos().y - _rowTop;
                const float byItem   = FUCK::GetItemRectMax().y - _rowTopScreen + OS::ui::ItemSpacing().y;
                _rowH                = (std::max)(byCursor, byItem);
                detail::g_footerRow  = _rowH;
            }
            if (_asked) {
                _asked      = false;
                const float left = FUCK::GetContentRegionAvail().y;
                // Whole pixels, as the panes' edges snap to them: a fractional height chased the snap and the row shook
                _height     = std::max(1.0f, std::ceil(_used - left - _gap));
                detail::g_footerHeight = _height;
            }
            _gap = 0.0f;
        }

    private:
        float _height{ 0.0f };
        float _used{ 0.0f };
        float _rowH{ 0.0f };
        float _rowTop{ 0.0f };
        float _rowTopScreen{ 0.0f };
        float _gap{ 0.0f };
        bool  _asked{ false };
        bool  _pinned{ false };
    };
}  // namespace OS::ui

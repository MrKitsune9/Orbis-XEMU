/*
 * Orbis XEMU: the look of the PS4 frontend's screens (ps4-launcher.cc, ps4-hud.cc). The layout
 * follows the Orbis Eden / Orbis Kyty menus (a title bar with an accent stripe, a list with a
 * highlighted row, a footer with the buttons and the credits) in the original Xbox's greens.
 * Everything is drawn with ImGui's draw lists, laid out for 1920x1080 and scaled by the height.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef UI_PS4_PS4_THEME_H
#define UI_PS4_PS4_THEME_H

#include "ps4-frontend.h"

#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <string>
#include <vector>

namespace ps4theme
{
constexpr ImU32 kBgTop = IM_COL32(2, 8, 3, 255);
constexpr ImU32 kBgBottom = IM_COL32(4, 30, 8, 255);
constexpr ImU32 kGreen = IM_COL32(16, 124, 16, 255);        // the Xbox green
constexpr ImU32 kLime = IM_COL32(155, 240, 11, 255);        // the dashboard's lime
constexpr ImU32 kText = IM_COL32(232, 240, 232, 255);
constexpr ImU32 kDim = IM_COL32(140, 175, 140, 255);
constexpr ImU32 kSoft = IM_COL32(200, 255, 170, 255);
constexpr ImU32 kWarn = IM_COL32(255, 200, 80, 255);
constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);

// 1.0 at 1080 lines
inline float Scale(const ImVec2 &screen)
{
    return screen.y / 1080.0f;
}

inline ImFont *BigFont()
{
    return ps4_font_title ? ps4_font_title : ImGui::GetFont();
}

inline ImFont *SmallFont()
{
    return ps4_font_small ? ps4_font_small : ImGui::GetFont();
}

inline float BigSize()
{
    return ps4_font_title ? ps4_font_title->FontSize : ImGui::GetFontSize();
}

inline float SmallSize()
{
    return ps4_font_small ? ps4_font_small->FontSize : ImGui::GetFontSize();
}

inline float TextWidth(ImFont *font, float size, const char *text)
{
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

// The text, cut with "..." to fit a width
inline std::string Fit(ImFont *font, float size, const std::string &text, float maxWidth)
{
    if (TextWidth(font, size, text.c_str()) <= maxWidth) {
        return text;
    }
    std::string s = text;
    while (s.size() > 1 && TextWidth(font, size, (s + "...").c_str()) > maxWidth) {
        s.pop_back();
    }
    return s + "...";
}

// The text broken into lines no wider than maxWidth (at spaces)
inline std::vector<std::string> Wrap(ImFont *font, float size, const std::string &text, float maxWidth)
{
    std::vector<std::string> lines;
    std::string line, word;
    for (size_t i = 0; i <= text.size(); i++) {
        if (i < text.size() && text[i] != ' ') {
            word += text[i];
            continue;
        }
        const std::string next = line.empty() ? word : line + " " + word;
        if (!line.empty() && TextWidth(font, size, next.c_str()) > maxWidth) {
            lines.push_back(line);
            line = word;
        } else {
            line = next;
        }
        word.clear();
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

// The dashboard's glow: a soft green disc made of rings
inline void Glow(ImDrawList *dl, ImVec2 center, float radius, ImU32 rgb, float alpha)
{
    for (int i = 12; i >= 1; i--) {
        const float t = i / 12.0f;
        dl->AddCircleFilled(center, radius * t, (rgb & 0x00FFFFFF) | ((ImU32)(alpha * (1.0f - t) * 40.0f) << 24),
                            64);
    }
}

// The x in a circle
inline void Logo(ImDrawList *dl, ImVec2 c, float r)
{
    dl->AddCircleFilled(c, r, kGreen, 48);
    dl->AddCircle(c, r, kLime, 48, r * 0.075f);
    const float k = r * 0.45f;
    dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), kWhite, r * 0.2f);
    dl->AddLine(ImVec2(c.x + k, c.y - k), ImVec2(c.x - k, c.y + k), kWhite, r * 0.2f);
}

// The screen's background: black to deep green with the dashboard's wire grid and glow; over a
// running game (translucent) a dark veil instead
inline void Backdrop(ImDrawList *dl, ImVec2 screen, bool translucent)
{
    if (translucent) {
        dl->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(3, 12, 4, 236));
        return;
    }
    const float s = Scale(screen);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), screen, kBgTop, kBgTop, kBgBottom, kBgBottom);
    Glow(dl, ImVec2(screen.x * 0.5f, screen.y * 0.46f), screen.y * 0.75f, kGreen, 1.0f);
    const float step = 90.0f * s;
    for (float x = 0.0f; x < screen.x; x += step) {
        dl->AddLine(ImVec2(x, 0.0f), ImVec2(x, screen.y), IM_COL32(40, 150, 40, 18), 1.0f);
    }
    for (float y = 0.0f; y < screen.y; y += step) {
        dl->AddLine(ImVec2(0.0f, y), ImVec2(screen.x, y), IM_COL32(40, 150, 40, 18), 1.0f);
    }
}

// Title bar: the accent stripe, "ORBIS XEMU" and a line under it
inline void Header(ImDrawList *dl, ImVec2 screen, const char *subtitle, float left)
{
    const float s = Scale(screen);
    ImFont *big = BigFont();
    const float bs = BigSize() * 1.25f;
    const float x = left + 36.0f * s;
    dl->AddRectFilled(ImVec2(left, 62.0f * s), ImVec2(left + 10.0f * s, 168.0f * s), kLime);
    dl->AddText(big, bs, ImVec2(x, 50.0f * s), kText, "ORBIS");
    dl->AddText(big, bs, ImVec2(x + TextWidth(big, bs, "ORBIS "), 50.0f * s), kLime, "XEMU");
    dl->AddText(SmallFont(), SmallSize() * 1.2f, ImVec2(x, 50.0f * s + bs + 4.0f * s), kDim, subtitle);
    dl->AddRectFilled(ImVec2(left, 190.0f * s), ImVec2(screen.x - left, 193.0f * s), kGreen);
}

// Bottom: what the buttons do, and the credits
inline void Footer(ImDrawList *dl, ImVec2 screen, float left, const char *controls)
{
    const float s = Scale(screen);
    const float y = screen.y - 150.0f * s;
    dl->AddRectFilled(ImVec2(left, y), ImVec2(screen.x - left, y + 3.0f * s), kGreen);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(left, y + 18.0f * s), kText, controls);
    dl->AddText(SmallFont(), SmallSize(), ImVec2(left, y + 70.0f * s), kDim,
                "PS4 port: Mr.Kitsune9   -   Based on xemu-ps4 v00.27 (iHaiDeeZ) and xemu (GPLv3)");
    dl->AddText(SmallFont(), SmallSize(), ImVec2(left, y + 98.0f * s), kDim,
                "Not affiliated with Microsoft or the xemu project.");
}

// A list row: the label (and a small note after it) on the left, the value on the right; the
// selected one on the green bar with the lime stripe
inline void Row(ImDrawList *dl, float x, float y, float w, float h, const std::string &label,
                const std::string &note, const std::string &value, bool selected, ImU32 valueColor)
{
    ImFont *font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float s = h / 56.0f;
    const float bar = h - 4.0f * s;
    if (selected) {
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + bar), kGreen, 4.0f);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 10.0f * s, y + bar), kLime);
    }
    const float ty = y + (bar - fs) * 0.5f;
    const float vw = value.empty() ? 0.0f : TextWidth(font, fs, value.c_str());
    const float maxLabel = w - 60.0f * s - (vw > 0.0f ? vw + 40.0f * s : 0.0f);
    const std::string shown = Fit(font, fs, label, maxLabel);
    dl->AddText(font, fs, ImVec2(x + 30.0f * s, ty), selected ? kWhite : kText, shown.c_str());
    if (!note.empty()) {
        const float lw = TextWidth(font, fs, shown.c_str());
        dl->AddText(SmallFont(), SmallSize(), ImVec2(x + 30.0f * s + lw + 14.0f * s, ty + (fs - SmallSize()) * 0.5f),
                    selected ? kSoft : kDim, note.c_str());
    }
    if (vw > 0.0f) {
        dl->AddText(font, fs, ImVec2(x + w - 30.0f * s - vw, ty), selected ? kWhite : valueColor, value.c_str());
    }
}

// A group's name in the list, with a thin line after it
inline void Heading(ImDrawList *dl, float x, float y, float w, float h, const char *text)
{
    const float s = h / 56.0f;
    const float ty = y + (h - SmallSize()) * 0.5f + 8.0f * s;
    dl->AddText(SmallFont(), SmallSize(), ImVec2(x + 10.0f * s, ty), kLime, text);
    const float tw = TextWidth(SmallFont(), SmallSize(), text);
    const float ly = ty + SmallSize() * 0.55f;
    dl->AddRectFilled(ImVec2(x + 10.0f * s + tw + 18.0f * s, ly), ImVec2(x + w, ly + 2.0f * s), IM_COL32(16, 124, 16, 150));
}

// One-time ImGui colours: the windows that are still ImGui's own (notifications, BIOS help)
inline void ApplyTheme()
{
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    ImVec4 *c = ImGui::GetStyle().Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.02f, 0.07f, 0.03f, 0.94f);
    c[ImGuiCol_Border] = ImVec4(0.06f, 0.49f, 0.06f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.04f, 0.30f, 0.04f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.06f, 0.49f, 0.06f, 1.0f);
    c[ImGuiCol_TitleBgCollapsed] = ImVec4(0.04f, 0.30f, 0.04f, 0.8f);
}
} // namespace ps4theme

#endif

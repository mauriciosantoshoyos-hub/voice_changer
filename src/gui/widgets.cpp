// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/widgets.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace vc::ui {
namespace {

constexpr float kKnobStart = 0.75f * std::numbers::pi_v<float>;  // the lower left
constexpr float kKnobSweep = 1.5f * std::numbers::pi_v<float>;

ImVec2 onCircle(ImVec2 c, float r, float angle) { return ImVec2(c.x + r * std::cos(angle), c.y + r * std::sin(angle)); }

void arc(ImDrawList* dl, ImVec2 c, float r, float from, float to, ImU32 color, float thickness) {
    if (std::fabs(to - from) < 0.01f) return;
    dl->PathArcTo(c, r, std::min(from, to), std::max(from, to), 32);
    dl->PathStroke(color, 0, thickness);
}

/// Return where `value` sits on the knob's travel, 0..1.
float toTravel(const KnobSpec& k, float value) {
    const float v = std::clamp(value, k.min, k.max);
    if (k.logarithmic) return std::log(v / k.min) / std::log(k.max / k.min);
    return (v - k.min) / (k.max - k.min);
}

float fromTravel(const KnobSpec& k, float t) {
    const float c = std::clamp(t, 0.f, 1.f);
    if (k.logarithmic) return k.min * std::pow(k.max / k.min, c);
    return k.min + (k.max - k.min) * c;
}

/// Turn mouse movement into a new value. The exact position lives in ImGui's storage while dragging.
std::optional<float> turn(const Style& s, const KnobSpec& k, float value, ImGuiID id) {
    ImGuiStorage* store = ImGui::GetStateStorage();
    if (ImGui::IsItemActivated()) store->SetFloat(id, toTravel(k, value));
    if (!ImGui::IsItemActive()) return std::nullopt;
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    if (d.x == 0.f && d.y == 0.f) return std::nullopt;
    const float fine = ImGui::GetIO().KeyShift ? 0.1f : 1.f;
    const float travel = std::clamp(store->GetFloat(id) + (d.x - d.y) * fine / (9.f * s.px), 0.f, 1.f);
    store->SetFloat(id, travel);
    return fromTravel(k, travel);
}

void drawKnob(const Style& s, ImVec2 c, float r, const KnobSpec& k, float value, bool hot) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Theme& t = s.theme;
    const float at = kKnobStart + kKnobSweep * toTravel(k, value);
    // A control that goes both ways lights up from its middle.
    const bool twoSided = k.min < 0.f && k.max > 0.f;
    const float zero = kKnobStart + kKnobSweep * (twoSided ? toTravel(k, 0.f) : 0.f);
    const float line = std::max(1.5f, r * 0.17f);
    dl->AddCircleFilled(c, r * 0.74f, packColor(hot ? t.controlHover : t.knobFace), 32);
    arc(dl, c, r - line * 0.5f, kKnobStart, kKnobStart + kKnobSweep, packColor(t.knobTrack), line);
    arc(dl, c, r - line * 0.5f, zero, at, packColor(t.accent), line);
    dl->AddLine(onCircle(c, r * 0.28f, at), onCircle(c, r * 0.66f, at), packColor(t.text), std::max(1.5f, r * 0.13f));
}

}  // namespace

void hint(const std::string& text) {
    if (text.empty() || !ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(24.f * ImGui::GetFontSize());
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void textAt(ImFont* font, ImVec2 pos, float maxWidth, float align, ImU32 color, const std::string& full) {
    const auto width = [&](const std::string& t) {
        return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.f, t.c_str(), t.c_str() + t.size()).x;
    };
    std::string text = full;
    while (!text.empty() && width(text) > maxWidth + 0.5f) {
        const auto continuation = [](char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; };
        std::string cut = text;
        if (cut.size() >= 3 && cut.compare(cut.size() - 3, 3, "…") == 0) cut.resize(cut.size() - 3);
        while (!cut.empty() && continuation(cut.back())) cut.pop_back();
        if (!cut.empty()) cut.pop_back();
        text = cut.empty() ? cut : cut + "…";
    }
    const ImVec2 at(std::floor(pos.x + (maxWidth - width(text)) * align), std::floor(pos.y));
    ImGui::GetWindowDrawList()->AddText(font, font->FontSize, at, color, text.c_str());
}

void flow(float nextWidth) {
    const float space = ImGui::GetStyle().ItemSpacing.x;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + space + nextWidth <= right + 0.5f) ImGui::SameLine(0, space);
}

bool button(const Style& s, const char* label, bool active, ImVec2 size) {
    return litButton(label, active, s.theme.accent, s.theme.onAccent, size);
}

bool litButton(const char* label, bool on, ImVec4 color, ImVec4 ink, ImVec2 size) {
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, color);
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
    }
    const bool hit = ImGui::Button(label, size);
    if (on) ImGui::PopStyleColor(4);
    return hit;
}

bool toggle(const Style& s, const char* id, bool on) {
    const ImVec2 size = s.size(2.7f, 1.45f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id, size);
    const Theme& t = s.theme;
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, packColor(on ? t.accent : (hot ? t.controlHover : t.control)), size.y * 0.5f);
    if (!on || hot) dl->AddRect(p, q, packColor(on ? t.text : t.muted, 0.6f), size.y * 0.5f, 0, std::max(1.f, 0.06f * s.px));
    textAt(s.small, ImVec2(p.x, p.y + (size.y - s.small->FontSize) * 0.5f), size.x, 0.5f, packColor(on ? t.onAccent : t.text),
           on ? "On" : "Off");
    return hit;
}

std::optional<float> knob(const Style& s, const KnobSpec& k, float value) {
    const ImVec2 cell = s.size(kKnobW, kKnobH);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    std::optional<float> changed;
    ImGui::PushID(k.id);
    ImGui::InvisibleButton("knob", cell);
    const ImGuiID id = ImGui::GetItemID();
    changed = turn(s, k, value, id);
    const float shownValue = changed.value_or(value);
    const std::string shown = k.text(shownValue);
    const float r = 1.35f * s.px;
    drawKnob(s, ImVec2(p.x + cell.x * 0.5f, p.y + r), r, k, shownValue, ImGui::IsItemHovered() || ImGui::IsItemActive());
    textAt(ImGui::GetFont(), ImVec2(p.x, p.y + 2.75f * s.px), cell.x, 0.5f, packColor(s.theme.text), shown);
    textAt(s.small, ImVec2(p.x, p.y + 4.f * s.px), cell.x, 0.5f, packColor(s.theme.muted), k.name);

    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
        changed = k.fallback;
        ImGui::GetStateStorage()->SetFloat(id, toTravel(k, k.fallback));
    }
    if (ImGui::IsItemActive()) {
        ImGui::SetTooltip("%s", shown.c_str());
    } else {
        hint(std::string(k.name) + ": " + shown + "\n" + k.help + "\n\n" + k.text(k.min) + " to " + k.text(k.max) +
             ". Drag to change, Shift for fine steps.\nDouble-click: back to " + k.text(k.fallback) + ". Right-click: type a value.");
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("type");
    if (ImGui::BeginPopup("type")) {
        char text[32]{};
        ImGui::TextUnformatted(k.name);
        ImGui::SetNextItemWidth(8 * s.px);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextWithHint("##value", shown.c_str(), text, sizeof text, ImGuiInputTextFlags_EnterReturnsTrue)) {
            char* end = nullptr;
            const float typed = std::strtof(text, &end);
            if (end != text && std::isfinite(typed)) changed = std::clamp(typed, k.min, k.max);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

void meter(const Style& s, const char* label, float peak, float width) {
    const Theme& t = s.theme;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    // The bars of meters stacked one under another line up, unless a label is too long for the column.
    ImGui::SameLine(std::max(4.f * s.px, ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(width, 0.7f * s.px);
    const float y = p.y + (ImGui::GetFrameHeight() - size.y) * 0.5f;
    ImGui::Dummy(ImVec2(width, ImGui::GetFrameHeight()));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float db = peak > 1e-6f ? 20.f * std::log10(peak) : -120.f;
    const float fill = std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
    const float round = 0.25f * s.px;
    dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + size.x, y + size.y), packColor(t.graph), round);
    const ImVec4 color = db > -1.f ? t.record : db > -12.f ? t.accent : t.modulation;
    if (fill > 0.f) dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + size.x * fill, y + size.y), packColor(color), round);
}

std::optional<double> waveform(const Style& s, const char* id, const WaveOverview* wave, ImVec2 size, double at, ImVec4 ink, bool seek) {
    const Theme& t = s.theme;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    std::optional<double> moved;
    if (seek) {
        ImGui::InvisibleButton(id, size);
        if (ImGui::IsItemActive() && size.x > 0.f)
            moved = std::clamp(static_cast<double>((ImGui::GetIO().MousePos.x - p.x) / size.x), 0.0, 1.0);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    } else {
        ImGui::Dummy(size);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = std::min(0.25f * s.px, size.y * 0.3f);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), packColor(t.graph), round);
    const float mid = p.y + size.y * 0.5f, half = size.y * 0.5f - 1.f;
    if (!wave) {
        dl->AddLine(ImVec2(p.x + 2.f, mid), ImVec2(p.x + size.x - 2.f, mid), packColor(t.graphGrid));
        if (size.y >= ImGui::GetTextLineHeight())
            dl->AddText(ImVec2(p.x + 0.4f * s.px, mid - ImGui::GetTextLineHeight() * 0.5f), packColor(t.muted), "reading\u2026");
        return moved;
    }
    // One column per one or two pixels; each shows the loudest peak it covers, on a dB scale against the
    // file's own loudest peak, so a faint file still shows its shape: that peak fills the height, 40 dB
    // below it is the centre line. How loud the file is shows as text where it matters.
    const float top = wave->peak > 1e-6f ? 20.f * std::log10(wave->peak) : 0.f;
    const float step = size.x > 300.f ? 1.f : 2.f;
    const ImU32 color = packColor(ink);
    for (float x = 0.f; x < size.x; x += step) {
        const float peak = peakBetween(*wave, x / size.x, (x + step) / size.x);
        const float db = peak > 1e-6f ? 20.f * std::log10(peak) : -120.f;
        const float h = std::max(0.5f, half * std::clamp((db - top + 40.f) / 40.f, 0.f, 1.f));
        dl->AddRectFilled(ImVec2(p.x + x, mid - h), ImVec2(p.x + x + std::max(1.f, step - 0.5f), mid + h), color);
    }
    if (at >= 0.0) {
        const float x = p.x + static_cast<float>(std::clamp(at, 0.0, 1.0)) * size.x;
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, p.y + size.y), packColor(t.text), std::max(1.f, 0.1f * s.px));
    }
    return moved;
}

void badge(const Style& s, const char* text, ImVec4 ink) {
    const ImVec2 pad(0.35f * s.px, 0.05f * s.px);
    const ImVec2 textSize = ImGui::CalcTextSize(text);
    const ImVec2 size(textSize.x + 2.f * pad.x, std::min(ImGui::GetFrameHeight(), textSize.y + 2.f * pad.y));
    const float y = (ImGui::GetFrameHeight() - size.y) * 0.5f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(size.x, ImGui::GetFrameHeight()));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 fill(ink.x, ink.y, ink.z, 0.18f);
    dl->AddRectFilled(ImVec2(p.x, p.y + y), ImVec2(p.x + size.x, p.y + y + size.y), ImGui::ColorConvertFloat4ToU32(fill), size.y * 0.5f);
    dl->AddText(ImVec2(p.x + pad.x, p.y + y + (size.y - textSize.y) * 0.5f), packColor(ink), text);
}

void beginCard(const Style& s, const char* id, const char* title, CardKind kind, float height) {
    const CardColors& c = s.theme.card(kind);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.fill);
    ImGui::PushStyleColor(ImGuiCol_Border, c.border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, std::max(1.f, 0.06f * s.px));
    ImGui::BeginChild(id, ImVec2(0, std::max(height, 0.f)),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | (height == 0.f ? ImGuiChildFlags_AutoResizeY : 0));
    ImGui::PushFont(s.bold);
    ImGui::PushStyleColor(ImGuiCol_Text, c.title);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void endCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

}  // namespace vc::ui

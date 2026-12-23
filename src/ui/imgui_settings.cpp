#include "ui/imgui_settings.hpp"
#include "input/input_manager.hpp"
#include "core/display_settings.hpp"
#include "render/ui_layout.hpp"
#include "systems/audio_system.hpp"
#include "systems/music_system.hpp"

#include "ui/imgui_theme.hpp"
#include "imgui.h"
#include <raylib.h>

#include <algorithm>
#include <string>
#include <vector>

ImGuiSettings gImGuiSettings;

void ImGuiSettings::show() {
    if (open_)
        return;
    audioDirty_ = false;
    masterVol_ = GetMasterVolumeLevel();
    sfxVol_ = GetSfxVolumeLevel();
    musicVol_ = GetMusicVolumeLevel();
    displayMode_ = static_cast<int>(LoadDisplayMode());
    open_ = true;
}

void ImGuiSettings::hide() {
    if (!open_)
        return;
    if (audioDirty_) {
        SaveAudioSettings();
        audioDirty_ = false;
    }
    open_ = false;
    wasJustClosed_ = true;
}

void ImGuiSettings::draw() {
    if (!open_)
        return;
    UiTheme::ScreenTransition transition("settings");
    bool close = gInputManager.isActionPressed(VirtualAction::Back) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    {
        UiTheme::Canvas c("##settings", .50f);
        using namespace UiTheme;
        c.title("Settings", "Audio, display and flight controls.");
        c.text(42, 133, 23, Paper, "Audio", 0, true);
        c.line(42, 174, 682, 174, IM_COL32(97, 117, 139, 255));
        const char* labels[] = {"Master volume", "Sound effects", "Music"};
        float* values[] = {&masterVol_, &sfxVol_, &musicVol_};
        for (int i = 0; i < 3; i++) {
            const float y = static_cast<float>(190 + i * 76);
            c.text(42, y + 19, 17, Paper, labels[i]);
            ImGui::SetCursorScreenPos(c.point(371, y + 14));
            ImGui::SetNextItemWidth(245 * c.layout.scale);
            ImGui::PushID(i);
            if (ImGui::SliderFloat("##volume", values[i], 0.f, 1.f, "")) {
                SetMasterVolumeLevel(masterVol_);
                SetSfxVolumeLevel(sfxVol_);
                SetMusicVolumeLevel(musicVol_);
                audioDirty_ = true;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                SaveAudioSettings();
                audioDirty_ = false;
            }
            ImGui::PopID();
            c.text(650, y + 14, 22, Amber, TextFormat("%.0f", *values[i] * 100), 0, true);
            c.line(42, y + 71, 682, y + 71, IM_COL32(66, 87, 108, 255));
        }
        c.text(42, 446, 23, Paper, "Display", 0, true);
        c.line(42, 487, 682, 487, IM_COL32(97, 117, 139, 255));
        c.text(42, 524, 17, Paper, "Display mode");
        int change = 0;
        if (c.button("##display-prev", "<", 406, 514, 44, 44))
            change = -1;
        const char* modes[] = {"Windowed", "Borderless", "Fullscreen"};
        c.text(483, 524, 19, Paper, modes[displayMode_], 0, true);
        if (c.button("##display-next", ">", 638, 514, 44, 44))
            change = 1;
        if (change) {
            displayMode_ = (displayMode_ + change + 3) % 3;
            const auto mode = static_cast<DisplayMode>(displayMode_);
            RequestDisplayMode(mode);
            SaveDisplayMode(mode);
        }
        c.line(42, 574, 682, 574, IM_COL32(66, 87, 108, 255));
        c.text(742, 133, 23, Paper, "Flight controls", 0, true);
        c.line(742, 174, 1238, 174, IM_COL32(97, 117, 139, 255));
        const char* actions[] = {"Move", "Dash", "Ship ability", "Pause / back", "Choose upgrade", "Confirm"};
        const char* keys[] = {"WASD / Arrows", "Space", "E", "Esc", "1 / 2 / 3", "Enter"};
        for (int i = 0; i < 6; i++) {
            const float y = static_cast<float>(199 + i * 59);
            c.text(742, y, 15, Paper, actions[i]);
            c.text(1124, y, 13, Paper, keys[i]);
            c.line(742, y + 42, 1238, y + 42, IM_COL32(66, 87, 108, 255));
        }
        c.text(742, 562, 14, Muted, "Weapons fire automatically.");
        close = c.back() || c.rimClicked() || close;
    }
    if (close)
        hide();
}

#pragma once

#include "BasePanel.hpp"
#include <string>

namespace Diligent {

    class AudioMixerPanel : public BasePanel
    {
    public:
        AudioMixerPanel(const std::string& name = "Audio Mixer");
        ~AudioMixerPanel() override = default;

        void Draw() override;

    private:
        void DrawBusStrip(int busId, const char* label);
    };
}
#include "AudioMixerPanel.hpp"
#include "../../Audio/AudioManager.hpp"
#include "../../Asset/ProjectLoader.hpp"

#include <imgui.h>
#include "misc/cpp/imgui_stdlib.h"

namespace Diligent {

    AudioMixerPanel::AudioMixerPanel(const std::string& name) 
        : BasePanel(name) 
    {
        m_IsVisible = false;
    }

    void AudioMixerPanel::Draw()
    {
        if (!m_IsVisible) return;

        if (ImGui::Begin(m_Name.c_str(), &m_IsVisible, ImGuiWindowFlags_HorizontalScrollbar)) 
        {
            if (ImGui::Button("Add Bus")) {
                std::string newBusName = "New Bus";
                int suffix = 2;
                while (AudioManager::GetInstance().BusNameExists(newBusName)) {
                    newBusName = "New Bus " + std::to_string(suffix++);
                }

                int parentBusId = AudioManager::MasterId; // master default
                if (AudioManager::GetInstance().AddBus(newBusName, parentBusId) == AudioManager::NoId) {
                    std::cerr << "Failed to add new bus." << std::endl;
                } else {
                    ProjectLoader::SaveProject();
                }
            }

            DrawBusStrip(AudioManager::MasterId, "Master");

            ImGui::SameLine();
            ImVec2 linePos = ImGui::GetCursorScreenPos();
            float lineHeight = ImGui::GetItemRectSize().y; // strip height
            ImGui::GetWindowDrawList()->AddLine(ImVec2(linePos.x + 4.0f, linePos.y), ImVec2(linePos.x + 4.0f, linePos.y + lineHeight), ImGui::GetColorU32(ImGuiCol_Separator), 1.0f);
            ImGui::Dummy(ImVec2(8.0f, 0.0f)); // spacing

            for (const auto& [busId, busName] : AudioManager::GetInstance().GetAudioBuses()) 
            {
                ImGui::SameLine();
                DrawBusStrip(busId, busName.c_str());
            }

            
        }

        ImGui::End();
    }

    void AudioMixerPanel::DrawBusStrip(int busId, const char* label)
    {
        ImGui::BeginGroup();
        ImGui::PushID(busId);

        ImGui::TextUnformatted(label);

        static int renameBusId = AudioManager::NoId;
        static std::string newName;
        static bool openRenamePopup = false;

        if(ImGui::BeginPopupContextItem("Bus Options")) {
            bool locked = AudioManager::GetInstance().IsLocked(busId);

            if (ImGui::MenuItem("Rename", nullptr, false, !locked)) {
                renameBusId = busId;
                newName = label;
                openRenamePopup = true;
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
        
        if (renameBusId == busId && openRenamePopup) {
            ImGui::OpenPopup("Rename Bus");
            openRenamePopup = false;
        }

        if (renameBusId == busId) {
            if (ImGui::BeginPopup("Rename Bus")) {
                if (ImGui::InputText("Enter New Name", &newName, ImGuiInputTextFlags_EnterReturnsTrue)) {
                    if (AudioManager::GetInstance().RenameBus(busId, newName)) ProjectLoader::SaveProject();
                    
                    renameBusId = AudioManager::NoId;
                    ImGui::CloseCurrentPopup();
                }

                if (ImGui::Button("Cancel")) {
                    renameBusId = AudioManager::NoId;
                    ImGui::CloseCurrentPopup();
                }

                ImGui::EndPopup();
            } else if (!openRenamePopup) {
                renameBusId = AudioManager::NoId;
            }
        }

        float volume = AudioManager::GetInstance().GetBusVolume(busId);
        if (ImGui::VSliderFloat("##volume", ImVec2(28, 130), &volume, AudioManager::MinVolume, AudioManager::MaxVolume, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        {
            AudioManager::GetInstance().SetBusVolume(busId, volume);
            auto& audioSettings = ProjectLoader::GetProjectSettings().audio;

            switch (busId) {
                case AudioManager::MasterId:
                    audioSettings.master_volume = volume;
                    break;
                case AudioManager::BGMId:
                    audioSettings.bgm_volume = volume;
                    break;
                case AudioManager::SFXId:
                    audioSettings.sfx_volume = volume;
                    break;
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (!ProjectLoader::GetCurrentProjectFile().empty() && !ProjectLoader::SaveProject()) {
                std::cerr << "Failed to save project settings." << std::endl;
            }
        }

        bool mute = AudioManager::GetInstance().GetBusMute(busId);
        if (mute) 
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.9f, 0.3f, 0.3f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.7f, 0.1f, 0.1f, 1.0f));
        }
        if (ImGui::Button("M")) 
        {
            AudioManager::GetInstance().SetBusMute(busId, !mute);
        }
        if (mute) ImGui::PopStyleColor(3);

        if (busId != AudioManager::MasterId) {
            ImGui::SameLine();

            bool solo = AudioManager::GetInstance().GetBusSolo(busId);
            if (solo) 
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.9f, 0.75f, 0.2f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.85f, 0.3f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.8f, 0.65f, 0.1f, 1.0f));
            }
            if (ImGui::Button("S")) 
            {
                AudioManager::GetInstance().SetBusSolo(busId, !solo);
            }
            if (solo) ImGui::PopStyleColor(3);
        }

        ImGui::PopID();
        ImGui::EndGroup();
    }
}
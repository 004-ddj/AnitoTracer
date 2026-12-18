#pragma once

#include <iostream>
#include "AudioClip.hpp"
#include "AssetLoading/AssetLoader.hpp"
#include "miniaudio.h"
#include "ma_reverb_node.h"

#include <glm/glm.hpp>
#include <algorithm>
#include <vector>
#include <string_view>
#include <unordered_set>
#include <string>
#include <memory>
#include <unordered_map>

class AudioManager : public gbe::AssetLoader<AudioClip> {
public:
    static AudioManager& GetInstance() {
        static AudioManager instance;
        instance.AssignSelfAsLoader();
        return instance;
    }

    enum class AudioGroupType {
        BGM = 0,
        SFX = 1
    };

    static constexpr int BGMId = 0;
    static constexpr int SFXId = 1;
    static constexpr int MasterId = 2;
    static constexpr int FirstCustomBusId = 3;
    static constexpr int NoId = -1;

    static_assert(static_cast<int>(AudioGroupType::BGM) == BGMId);
    static_assert(static_cast<int>(AudioGroupType::SFX) == SFXId);

    struct AudioBus {
        int id = -1;
        std::string name = "";
        int parent = NoId;
        float volume = 100.0f;
        bool mute = false;
        bool solo = false;
        bool defaultSpatial = false;
        bool stream = false;    
        ma_sound_group soundGroup;
    };

    struct CustomBusData {
        int id = -1;
        std::string name = "";
        int parent = NoId;
        float volume = 100.0f;
        bool stream = false;
        bool defaultSpatial = false;
    };

    // Bus functions
    std::vector<std::pair<int, std::string>> GetAudioBuses() const;
    bool GetBusDefaultSpatialization(int busId) const;
    int GetNextBusId() const { return m_NextBusId; }
    void SetNextBusId(int nextBusId) { m_NextBusId = std::max(nextBusId, FirstCustomBusId); }

    void SetBusVolume(int busId, float volume);
    float GetBusVolume(int busId) const;
    void SetBusMute(int busId, bool mute);
    bool GetBusMute(int busId) const;
    void SetBusSolo(int busId, bool solo);
    bool GetBusSolo(int busId) const;

    bool IsLocked(int busId) const;
    int AddBus(const std::string& name, int parent = MasterId);
    bool RenameBus(int busId, const std::string& newName);
    std::vector<CustomBusData> GetCustomBuses() const;
    void ReplaceCustomBuses(const std::vector<CustomBusData>& newBuses);
    bool BusNameExists(const std::string& name, int excludeId = NoId) const;

    // Returns a pointer to the cached clip, or loads it if not present
    AudioClip* LoadClip(const std::string& filepath);

    // Create audio clip and assign sound ID
    uint64_t CreateClip(AudioClip* audioClip, AudioGroupType groupType = AudioGroupType::SFX);
    uint64_t CreateClip(AudioClip* audioClip, int busId);

    // Start or stop given clip
    void StartClip(uint64_t soundID);
    void StopClip(uint64_t soundID);

    void PushMusic(uint64_t ownerID, AudioClip* ownerClip, uint64_t fadeLength, float volume = 100.0f);
    void PopMusic(uint64_t ownerID, uint64_t fadeLength);

    // True if the sound still exists in the manager (silent check)
    bool IsValidClip(uint64_t soundID) const { return m_PlayingSounds.find(soundID) != m_PlayingSounds.end(); }

    // Releases ownership; the manager frees the sound once it finishes playing
    void DetachClip(uint64_t soundID);

    // Set group volume
    static constexpr float MinVolume = 0.0f;
    static constexpr float MaxVolume = 100.0f;

    void SetMasterGroupVolume(float volume);
    void SetAudioGroupVolume(AudioGroupType groupType, float volume);
    void ApplyVolumes(float masterVolume, float bgmVolume, float sfxVolume);

    // SFX reverb settings
    void UpdateSfxReverb(float deltaTime);
    void SetSfxReverbWet(float target, uint64_t rampMs);
    void ResetSfxReverb();
    void SetSfxReverbRoomSize(float roomSize);
    void SetSfxReverbDamping(float damping);

    // Set audio source position
    void SetSoundPosition(uint64_t soundID, glm::vec3 position);

    // Audio source settings
    static constexpr float MinPitch = 0.5f;
    static constexpr float MaxPitch = 2.0f;

    static constexpr float MinDistanceLimit = 0.1f;
    static constexpr float MaxDistanceLimit = 100.0f; // Adjust based on scale of scene
    static constexpr float DistanceGap = 0.1f;

    void SetSoundVolume(uint64_t soundID, float volume);
    void SetSoundLoop(uint64_t soundID, bool loop);
    void SetSoundPitch(uint64_t soundID, float pitch);
    void SetSoundSpatialized(uint64_t soundID, bool spatialized);
    void SetSoundDistance(uint64_t soundID, float minDistance, float maxDistance);

    static bool GetDefaultSpatialization(AudioGroupType groupType);

    // Set/Get audio listener position and direction
    void SetListenerPosition(glm::vec3 position);
    void SetListenerDirection(glm::vec3 direction);

    glm::vec3 GetListenerPosition() const { return m_ListenerPosition; }

    // Clears the cache
    void ClearCache();

    void ClearAudio();

private:
    AudioManager() {
        ma_engine_config engineConfig = ma_engine_config_init();
        engineConfig.channels = 2;
        ma_result engineResult = ma_engine_init(&engineConfig, &m_AudioEngine);

        if (engineResult != MA_SUCCESS) {
            std::cerr << "Failed to initialize audio engine." << std::endl;
        } else {
            m_AudioEngineInitialized = true;
            if (CreateBus(MasterId, "Master", NoId, false)) {
                if (!CreateBus(BGMId, "BGM", MasterId, GetDefaultSpatialization(AudioGroupType::BGM), true)) {
                    std::cerr << "Failed to initialize BGM group." << std::endl;
                }

                if (!CreateBus(SFXId, "SFX", MasterId, GetDefaultSpatialization(AudioGroupType::SFX), false)) {
                    std::cerr << "Failed to initialize SFX group." << std::endl;
                }

                ma_uint32 channels = ma_engine_get_channels(&m_AudioEngine);
                ma_uint32 sampleRate = ma_engine_get_sample_rate(&m_AudioEngine);
                ma_node_graph* pNodeGraph = ma_engine_get_node_graph(&m_AudioEngine);
                ma_reverb_node_config reverbConfig = ma_reverb_node_config_init(channels, sampleRate);
                ma_result reverbResult = ma_reverb_node_init(pNodeGraph, &reverbConfig, nullptr, &m_SfxReverb);

                if (reverbResult != MA_SUCCESS) {
                    std::cerr << "Failed to initialize SFX reverb." << std::endl;
                } else {
                    m_SfxReverbInitialized = true;

                    verblib_set_dry(&m_SfxReverb.reverb, 0.5f);
                    verblib_set_wet(&m_SfxReverb.reverb, 0.0f);
                    verblib_set_room_size(&m_SfxReverb.reverb, 0.9f);
                    verblib_set_damping(&m_SfxReverb.reverb, 0.2f);
                    verblib_set_width(&m_SfxReverb.reverb, 1.0f);

                    ma_sound_group* masterGroup = GetBusGroup(MasterId);
                    ma_sound_group* sfxGroup = GetBusGroup(SFXId);

                    if (masterGroup != nullptr && sfxGroup != nullptr) {
                        ma_result reverbToMaster = ma_node_attach_output_bus(&m_SfxReverb, 0, masterGroup, 0);
                        if (reverbToMaster != MA_SUCCESS) {
                            std::cerr << "Failed to attach reverb to Master." << std::endl;
                        } else {
                            ma_result sfxToReverb = ma_node_attach_output_bus(sfxGroup, 0, &m_SfxReverb, 0);
                            if (sfxToReverb != MA_SUCCESS) {
                                std::cerr << "Failed to attach SFX to reverb." << std::endl;
                            }
                        }
                    } else {
                        std::cerr << "SFX group not initialized; reverb wiring skipped." << std::endl;
                    }
                }
            } else {
                std::cerr << "Failed to initialize master audio group." << std::endl;
            }
        }
    }
    ~AudioManager() { 
        ClearCustomBuses();
        ClearCache(); 

        if (m_SfxReverbInitialized) {
            ma_reverb_node_uninit(&m_SfxReverb, nullptr);
            m_SfxReverbInitialized = false;
        }

        for (auto& [id, bus] : m_AudioBuses) {
            if (bus && bus->parent != NoId) {
                ma_sound_group_uninit(&bus->soundGroup);
            }
        }

        auto masterIt = m_AudioBuses.find(MasterId);
        if (masterIt != m_AudioBuses.end() && masterIt->second) {
            ma_sound_group_uninit(&masterIt->second->soundGroup);
        }
        m_AudioBuses.clear();   

        if (m_AudioEngineInitialized) {
            ma_engine_uninit(&m_AudioEngine);
            m_AudioEngineInitialized = false;
        }
    }
    AudioManager(const AudioManager&) = delete;
    AudioManager& operator=(const AudioManager&) = delete;  

    struct AudioSoundDeleter {
        void operator()(ma_sound* sound) const;
    };

    struct MusicEntry {
        uint64_t ownerID;
        AudioClip* ownerClip;
        uint64_t fadeLength;
        float volume;
    };

    ma_engine m_AudioEngine;
    bool m_AudioEngineInitialized = false;

    ma_reverb_node m_SfxReverb;
    bool m_SfxReverbInitialized = false;

    // Reverb Control
    float m_SfxReverbWetTarget = 0.0f;
    float m_SfxReverbWetCurrent = 0.0f;
    uint64_t m_SfxReverbWetRamp = 0;

    uint64_t m_NextSoundID = 1;
    std::unordered_map<uint64_t, std::unique_ptr<ma_sound, AudioSoundDeleter>> m_PlayingSounds;
    std::unordered_set<uint64_t> m_DetachedSounds;
    std::unordered_map<uint64_t, uint64_t> m_FadingOutSounds;
    std::vector<MusicEntry> m_MusicStack;

    int m_NextBusId = FirstCustomBusId;
    std::unordered_map<int, std::unique_ptr<AudioBus>> m_AudioBuses;
    std::unordered_map<uint64_t, int> m_SoundBusMap;

    uint64_t m_CurrentSoundID = 0;
    AudioClip* m_CurrentAudioClip = nullptr;

    std::unordered_map<std::string, std::unique_ptr<AudioClip>> m_AudioCache;

    // Engine, groups, & sound checks
    bool EngineReady(std::string_view action) const;
    bool GroupsReady(std::string_view action) const;
    bool CreateBus(int id, const std::string& name, int parent, bool defaultSpatial, bool stream = false);
    void ClearCustomBuses();
    ma_sound* FindSound(uint64_t soundID, std::string_view action);

    ma_sound_group* GetGroup(AudioGroupType groupType);
    ma_sound_group* GetBusGroup(int busId);
    ma_uint32 GetBusSoundFlag(int busId) const;
    ma_uint32 GetSoundFlag(AudioGroupType groupType);

    void RefreshBusVolumes();
    bool InSoloPath(int busId) const;

    glm::vec3 m_ListenerPosition = glm::vec3(0.0f, 0.0f, 0.0f);

    // Convert the engine's left-handed space to miniaudio's right-handed space
    static glm::vec3 ConvertHandedness (const glm::vec3& v) { return glm::vec3(v.x, v.y, -v.z); }

    void SwitchMusic(AudioClip* newClip, uint64_t fadeLength, float volume);

    void ForgetSound(uint64_t soundID) { m_SoundBusMap.erase(soundID); }

    void RemoveFadingSounds();
    void ClearClips();
};
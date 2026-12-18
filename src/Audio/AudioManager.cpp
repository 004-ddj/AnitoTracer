#include "AudioManager.hpp"

bool AudioManager::EngineReady(std::string_view action) const {
    if (!m_AudioEngineInitialized) 
        std::cerr << action << " failed: audio engine not initialized." << std::endl;

    return m_AudioEngineInitialized;
}

bool AudioManager::GroupsReady(std::string_view action) const {
    if (!EngineReady(action)) return false;

    if (m_AudioBuses.find(MasterId) == m_AudioBuses.end() || m_AudioBuses.find(BGMId) == m_AudioBuses.end() || m_AudioBuses.find(SFXId) == m_AudioBuses.end()) {
        std::cerr << action << " failed: one or more audio groups are not initialized." << std::endl;
        return false;        
    }

    return true;
}

bool AudioManager::CreateBus(int id, const std::string& name, int parent, bool defaultSpatial, bool stream) {
    if (!EngineReady("Create bus")) return false;
    
    if (m_AudioBuses.find(id) != m_AudioBuses.end()) {
        std::cerr << "Create bus failed: ID already exists." << std::endl;
        return false;
    }

    auto it = m_AudioBuses.find(parent);
    if (it == m_AudioBuses.end() && parent != NoId) {
        std::cerr << "Create bus failed: parent buses must be created before children buses." << std::endl;
        return false;
    }

    ma_sound_group* parentGroup = nullptr;

    if (parent != NoId)
        parentGroup = &it->second->soundGroup;

    auto bus = std::make_unique<AudioBus>();

    bus->id = id;
    bus->name = name;
    bus->parent = parent;
    bus->defaultSpatial = defaultSpatial;
    bus->stream = stream;
    ma_result result = ma_sound_group_init(&m_AudioEngine, 0, parentGroup, &bus->soundGroup);

    if (result != MA_SUCCESS) {
        std::cerr << "Create bus failed: could not initialize sound group." << std::endl;
        return false;
    }

    m_AudioBuses.emplace(id, std::move(bus));
    RefreshBusVolumes();
    return true;
}

void AudioManager::ClearCustomBuses() {
    ClearClips();

    std::vector<int> busIds;

    for (const auto& [id, bus] : m_AudioBuses) {
        if (id >= FirstCustomBusId && bus)
            busIds.push_back(id);
    }

    std::sort(busIds.begin(), busIds.end(), std::greater<int>());

    for (int id : busIds) {
        auto it = m_AudioBuses.find(id);
        if (it == m_AudioBuses.end()) continue;

        ma_sound_group_uninit(&it->second->soundGroup);
        m_AudioBuses.erase(it);
    }

    m_NextBusId = FirstCustomBusId;
    RefreshBusVolumes();
}

ma_sound* AudioManager::FindSound(uint64_t soundID, std::string_view action) {
    if (!GroupsReady(action)) return nullptr;

    auto it = m_PlayingSounds.find(soundID);
    if (it == m_PlayingSounds.end()) {
        std::cerr << action << " failed: audio source not found. ID: " << soundID << std::endl;
        return nullptr;
    }

    return it->second.get();
}

std::vector<std::pair<int, std::string>> AudioManager::GetAudioBuses() const {
    std::vector<std::pair<int, std::string>> busList;
    for (const auto& [id, bus] : m_AudioBuses) {
        if (!bus) continue;
        if (id == MasterId) continue;

        busList.emplace_back(id, bus->name);
    }

    std::sort(busList.begin(), busList.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    
    return busList;
}

void AudioManager::SetBusVolume(int busId, float volume) {
    auto it = m_AudioBuses.find(busId); 
    if (it == m_AudioBuses.end()) {
        std::cerr << "Set Bus volume failed: audio bus not found. ID: " << busId << std::endl;
        return;
    }

    AudioBus* bus = it->second.get();

    volume = std::clamp(volume, MinVolume, MaxVolume);
    bus->volume = volume;

    RefreshBusVolumes();    
}

float AudioManager::GetBusVolume(int busId) const {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Get Bus volume failed: audio bus not found. ID: " << busId << std::endl;
        return 0.0f;
    }

    return it->second->volume; 
}

void AudioManager::SetBusMute(int busId, bool mute) {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Set Bus mute failed: audio bus not found. ID: " << busId << std::endl;
        return;
    }

    it->second->mute = mute;

    RefreshBusVolumes();
}

bool AudioManager::GetBusMute(int busId) const {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Get Bus mute failed: audio bus not found. ID: " << busId << std::endl;
        return false;
    }

    return it->second->mute;
}

void AudioManager::SetBusSolo(int busId, bool solo) {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Set Bus solo failed: audio bus not found. ID: " << busId << std::endl;
        return;
    }

    it->second->solo = solo;

    RefreshBusVolumes();
}

bool AudioManager::GetBusSolo(int busId) const {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Get Bus solo failed: audio bus not found. ID: " << busId << std::endl;
        return false;
    }

    return it->second->solo;
}

bool AudioManager::IsLocked(int busId) const {
    return busId == MasterId || busId == BGMId || busId == SFXId;
}

int AudioManager::AddBus(const std::string& name, int parent) {
    if (parent == NoId) {
        std::cerr << "Add bus failed: parent cannot be NoId." << std::endl;
        return NoId;
    }

    if (name.empty()) {
        std::cerr << "Add bus failed: name cannot be empty." << std::endl;
        return NoId;
    }

    if (BusNameExists(name)) {
        std::cerr << "Add bus failed: bus name already exists." << std::endl;
        return NoId;
    }

    int newBusId = m_NextBusId;

    if (!CreateBus(newBusId, name, parent, false, false)) {
        std::cerr << "Add bus failed: could not create bus." << std::endl;
        return NoId;
    }

    m_NextBusId++;
    return newBusId;
}

bool AudioManager::RenameBus(int busId, const std::string& newName) {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        std::cerr << "Rename bus failed: audio bus not found. ID: " << busId << std::endl;
        return false;
    }

    if (IsLocked(busId)) {
        std::cerr << "Rename bus failed: cannot rename locked bus. ID: " << busId << std::endl;
        return false;
    }

    if (newName.empty()) {
        std::cerr << "Rename bus failed: new name cannot be empty." << std::endl;
        return false;
    }

    if (BusNameExists(newName, busId)) {
        std::cerr << "Rename bus failed: bus name already exists. Name: " << newName << std::endl;
        return false;
    }

    it->second->name = newName;
    return true;
}

std::vector<AudioManager::CustomBusData> AudioManager::GetCustomBuses() const {
    std::vector<CustomBusData> buses;

    for (const auto& [id, bus] : m_AudioBuses) {
        if (!bus || id < FirstCustomBusId) continue;

        CustomBusData data;
        data.id = bus->id;
        data.name = bus->name;
        data.parent = bus->parent;
        data.volume = bus->volume;
        data.stream = bus->stream;
        data.defaultSpatial = bus->defaultSpatial;

        buses.push_back(data);
    }

    std::sort(buses.begin(), buses.end(), [](const CustomBusData& a, const CustomBusData& b) {
        return a.id < b.id;
    });

    return buses;
}

void AudioManager::ReplaceCustomBuses(const std::vector<CustomBusData>& buses) {
    ClearCustomBuses();

    std::vector<CustomBusData> sortedBuses = buses; // work on a copy to not modify the original

    std::sort(sortedBuses.begin(), sortedBuses.end(), [](const CustomBusData& a, const CustomBusData& b) {
        return a.id < b.id;
    });

    int highestId = FirstCustomBusId - 1;

    for (const auto& bus : sortedBuses) {
        highestId = std::max(highestId, bus.id);

        if (bus.id < FirstCustomBusId) {
            std::cerr << "Load bus skipped: invalid custom bus ID: " << bus.id << std::endl;
            continue;
        }

        if (m_AudioBuses.find(bus.parent) == m_AudioBuses.end()) {
            std::cerr << "Load bus skipped: parent bus not found. ID: " << bus.id << ", Parent: " << bus.parent << std::endl;
            continue;
        }

        if (!CreateBus(bus.id, bus.name, bus.parent, bus.defaultSpatial, bus.stream)) {
            std::cerr << "Load bus skipped: failed to create bus. ID: " << bus.id << std::endl;
            continue;
        }

        SetBusVolume(bus.id, bus.volume);
    }

    if (highestId < std::numeric_limits<int>::max()) {
        m_NextBusId = std::max(FirstCustomBusId, highestId + 1);
    } else {
        std::cerr << "Warning: maximum bus ID reached." << std::endl;
        m_NextBusId = highestId;
    }
}

bool AudioManager::BusNameExists(const std::string& name, int excludeId) const {
    for (const auto& [id, bus] : m_AudioBuses) {
        if (id == excludeId || !bus || bus->name.size() != name.size()) continue;

        if (std::equal(bus->name.begin(), bus->name.end(), name.begin(), [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })) 
            return true;
    }

    return false;
}

AudioClip* AudioManager::LoadClip(const std::string& filepath) {
    // Check & return cache
    auto it = m_AudioCache.find(filepath);
    if (it != m_AudioCache.end()) {
        return it->second.get();
    }

    auto pAudioClip = std::make_unique<AudioClip>();

    AudioClip* rawPtr = pAudioClip.get();
    rawPtr->SetPath(filepath);

    // Optimized cache insertion
    m_AudioCache.emplace(filepath, std::move(pAudioClip));

    return rawPtr;
}

/*  Custom deleter for m_PlayingSounds; release miniaudio's internal
    resources before freeing the ma_sound itself.                       */   
void AudioManager::AudioSoundDeleter::operator()(ma_sound* sound) const {
    ma_sound_uninit(sound);
    delete sound;
}

ma_sound_group* AudioManager::GetGroup(AudioGroupType groupType) {
    switch (groupType) {
        case AudioGroupType::BGM:
            return GetBusGroup(BGMId);
        case AudioGroupType::SFX:
            return GetBusGroup(SFXId);
    }
    
    return nullptr;
}

ma_sound_group* AudioManager::GetBusGroup(int busId) {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        return nullptr;
    }

    return &it->second->soundGroup;
}

ma_uint32 AudioManager::GetBusSoundFlag(int busId) const {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        return 0;
    }

    return it->second->stream ? MA_SOUND_FLAG_STREAM : 0;
}

bool AudioManager::GetBusDefaultSpatialization(int busId) const {
    auto it = m_AudioBuses.find(busId);
    if (it == m_AudioBuses.end()) {
        return false;
    }

    return it->second->defaultSpatial;
}

// Stream BGM sound sources else load entire source
ma_uint32 AudioManager::GetSoundFlag(AudioGroupType groupType) {
    return GetBusSoundFlag(static_cast<int>(groupType));
}

bool AudioManager::GetDefaultSpatialization(AudioGroupType groupType) {
    switch (groupType) {
        case AudioGroupType::BGM:
            return false;
        case AudioGroupType::SFX:
            return true;
    }

    return true;
} 

void AudioManager::RefreshBusVolumes() {
    bool anySolo = false;
    for (const auto& [id, bus] : m_AudioBuses) {
        if (bus && bus->solo) {
            anySolo = true;
            break;
        }
    }

    for (auto& [id, bus] : m_AudioBuses) {
        if (!bus) continue;

        bool silent = bus->mute || (anySolo && !InSoloPath(id));
        float effectiveVolume = silent ? 0.0f : bus->volume / 100.0f;

        ma_sound_group_set_volume(&bus->soundGroup, effectiveVolume);
    }
}

bool AudioManager::InSoloPath(int busId) const {
    for (const auto& [id, bus] : m_AudioBuses) {
        if (!bus || !bus->solo) continue;

        if (id == busId) return true;

        int parentId = bus->parent;
        while (parentId != NoId) {
            if (parentId == busId) return true;

            auto parentIt = m_AudioBuses.find(parentId);
            if (parentIt == m_AudioBuses.end() || !parentIt->second) break;

            parentId = parentIt->second->parent;
        }

        parentId = busId;
        while (parentId != NoId) {
            if (parentId == id) return true;

            auto parentIt = m_AudioBuses.find(parentId);
            if (parentIt == m_AudioBuses.end() || !parentIt->second) break;

            parentId = parentIt->second->parent;
        }
    }

    return false;
}

uint64_t AudioManager::CreateClip(AudioClip* audioClip, AudioGroupType groupType) {
    return CreateClip(audioClip, static_cast<int>(groupType));

}

uint64_t AudioManager::CreateClip(AudioClip* audioClip, int busId) {
    if (!EngineReady("Create clip")) return 0;

    if (!audioClip) {
        std::cerr << "Audio clip not found." << std::endl;
        return 0;
    }

    ma_sound_group* group = GetBusGroup(busId);
    if (!group) {
        std::cerr << "Create clip failed: audio bus not found." << std::endl;
        return 0;
    }

    ma_uint32 soundFlag = GetBusSoundFlag(busId);
    bool defaultSpatial = GetBusDefaultSpatialization(busId);

    // Free detached sounds that finished playing; owned sounds are left to their owners
    for (auto it = m_DetachedSounds.begin(); it != m_DetachedSounds.end();) {
        auto sound = m_PlayingSounds.find(*it);
        if (sound == m_PlayingSounds.end()) {
            ForgetSound(*it);
            it = m_DetachedSounds.erase(it);
        } else if (ma_sound_at_end(sound->second.get())) {
            ForgetSound(*it);
            m_PlayingSounds.erase(sound);
            it = m_DetachedSounds.erase(it);
        } else {
            ++it;
        }
    }

    RemoveFadingSounds();

    // Get the file path from audioClip
    std::filesystem::path path = audioClip->GetPath();
    std::cout << "[Audio] CreateClip path='" << path.string() << "' exists=" << std::filesystem::exists(path)
        << " cwd='" << std::filesystem::current_path().string() << "' liveSounds=" << m_PlayingSounds.size()
        << " detached=" << m_DetachedSounds.size()
        << " bus=" << m_AudioBuses.at(busId)->name
        << " flag=" << soundFlag
        << " engineVolume=" << ma_engine_get_volume(&m_AudioEngine)
        << " listeners=" << ma_engine_get_listener_count(&m_AudioEngine) << std::endl;

    // Alloc + init new ma_sound from that path
    ma_sound* newSound = new ma_sound;
    ma_result soundResult;

    soundResult = ma_sound_init_from_file(&m_AudioEngine, path.string().c_str(), soundFlag, group, nullptr, newSound);

    // Check if init succeeded
    if (soundResult != MA_SUCCESS){
        std::cerr << "Failed to initialize sound. ma_result=" << soundResult << std::endl;
        delete newSound;
        return 0;
    }

    ma_sound_set_spatialization_enabled(newSound, defaultSpatial);

    // Register new sound in the map under a new ID
    uint64_t newID = m_NextSoundID++;
    m_PlayingSounds[newID] = std::unique_ptr<ma_sound, AudioSoundDeleter>(newSound);
    m_SoundBusMap[newID] = busId;

    return newID;
}

void AudioManager::StartClip(uint64_t soundID) {
    ma_sound* sound = FindSound(soundID, "Start clip");
    if (!sound) return;

    // Start playback
    ma_result result = ma_sound_start(sound);
    ma_vec3f pos = ma_sound_get_position(sound);
    ma_vec3f lpos = ma_engine_listener_get_position(&m_AudioEngine, 0);
    std::cout << "[Audio] StartClip id=" << soundID << " result=" << result
        << " isPlaying=" << ma_sound_is_playing(sound)
        << " volume=" << ma_sound_get_volume(sound)
        << " spatialized=" << ma_sound_is_spatialization_enabled(sound)
        << " soundPos=(" << pos.x << "," << pos.y << "," << pos.z << ")"
        << " listenerPos=(" << lpos.x << "," << lpos.y << "," << lpos.z << ")" << std::endl;
}

void AudioManager::StopClip (uint64_t soundID) {
    ma_sound* sound = FindSound(soundID, "Stop clip");
    if (!sound) return;

    // Stop playback then remove & destroy sound
    std::cout << "[Audio] StopClip id=" << soundID << std::endl;
    ma_sound_stop(sound);
    ForgetSound(soundID);
    m_PlayingSounds.erase(soundID);
}

void AudioManager::DetachClip(uint64_t soundID) {
    if (IsValidClip(soundID)) m_DetachedSounds.insert(soundID);
}

// fix this its a bit messy
void AudioManager::SwitchMusic(AudioClip* newClip, uint64_t fadeLength, float volume) {
    if (!GroupsReady("Switch music")) return;

    if (!newClip) {
        std::cerr << "Audio clip not found." << std::endl;
        return;
    }

    if (newClip == m_CurrentAudioClip && IsValidClip(m_CurrentSoundID)) return;

    uint64_t id = CreateClip(newClip, AudioManager::AudioGroupType::BGM);
    if (id == 0) return;

    SetSoundLoop(id, true);
    SetSoundSpatialized(id, GetDefaultSpatialization(AudioManager::AudioGroupType::BGM));
    SetSoundVolume(id, volume);

    ma_sound* newSound = FindSound(id, "Switch music");
    if (!newSound) return;

    ma_sound_set_fade_in_milliseconds(newSound, 0.0f, 1.0f, fadeLength);
    ma_sound_start(newSound);

    if (IsValidClip(m_CurrentSoundID)) {
        ma_sound* oldSound = FindSound(m_CurrentSoundID, "Switch music");
        ma_sound_stop_with_fade_in_milliseconds(oldSound, fadeLength);
        m_FadingOutSounds.emplace(m_CurrentSoundID, ma_engine_get_time_in_milliseconds(&m_AudioEngine) + fadeLength + 100);
    }
   
    m_CurrentAudioClip = newClip;
    m_CurrentSoundID = id;
}

void AudioManager::PushMusic(uint64_t ownerID, AudioClip* ownerClip, uint64_t fadeLength, float volume) {
    auto it = std::find_if(m_MusicStack.begin(), m_MusicStack.end(), [ownerID](const MusicEntry& m) {
        return m.ownerID == ownerID;
    });

    if (it != m_MusicStack.end()) 
        m_MusicStack.erase(it);

    if (!ownerClip) {
        std::cerr << "Audio clip not found." << std::endl;
        return;
    } else {
        m_MusicStack.push_back({ownerID, ownerClip, fadeLength, volume});
        SwitchMusic(ownerClip, fadeLength, volume); 
    }
}

void AudioManager::PopMusic(uint64_t ownerID, uint64_t fadeLength) {
    auto it = std::find_if(m_MusicStack.begin(), m_MusicStack.end(), [ownerID](const MusicEntry& m) {
        return m.ownerID == ownerID;
    });

    if (it != m_MusicStack.end()) {
        m_MusicStack.erase(it);

        if (!m_MusicStack.empty()) {
            SwitchMusic(m_MusicStack.back().ownerClip, m_MusicStack.back().fadeLength, m_MusicStack.back().volume);
        } else {
            if (IsValidClip(m_CurrentSoundID)) {
                ma_sound* sound = FindSound(m_CurrentSoundID, "Pop music");
                if (sound) {
                    ma_sound_stop_with_fade_in_milliseconds(sound, fadeLength);
                    m_FadingOutSounds.emplace(m_CurrentSoundID, ma_engine_get_time_in_milliseconds(&m_AudioEngine) + fadeLength + 100);
                }
            }

            m_CurrentAudioClip = nullptr;
            m_CurrentSoundID = 0;
        }
    }
}

void AudioManager::SetMasterGroupVolume(float volume) {
    SetBusVolume(MasterId, volume);
}

void AudioManager::SetAudioGroupVolume(AudioGroupType groupType, float volume) {
    SetBusVolume(static_cast<int>(groupType), volume);
}

void AudioManager::ApplyVolumes(float masterVolume, float bgmVolume, float sfxVolume) {
    SetMasterGroupVolume(masterVolume);
    SetAudioGroupVolume(AudioGroupType::BGM, bgmVolume);
    SetAudioGroupVolume(AudioGroupType::SFX, sfxVolume);
}

void AudioManager::UpdateSfxReverb(float deltaTime) {
    if (!m_SfxReverbInitialized || m_SfxReverbWetCurrent == m_SfxReverbWetTarget) return;

    if (m_SfxReverbWetRamp == 0) {
        m_SfxReverbWetCurrent = m_SfxReverbWetTarget;
    } else {
        float rampSeconds = m_SfxReverbWetRamp / 1000.0f;
        float step = deltaTime / rampSeconds;
        float distance = m_SfxReverbWetTarget - m_SfxReverbWetCurrent;

        if (std::abs(distance) < step) {
            m_SfxReverbWetCurrent = m_SfxReverbWetTarget;
        } else {
            if (distance > 0) {
                m_SfxReverbWetCurrent = m_SfxReverbWetCurrent + step;
            } else {
                m_SfxReverbWetCurrent = m_SfxReverbWetCurrent - step;
            }
        }
    }

    verblib_set_wet(&m_SfxReverb.reverb, m_SfxReverbWetCurrent);
}

void AudioManager::SetSfxReverbWet(float target, uint64_t rampMs) {
    if (!m_SfxReverbInitialized) return;

    m_SfxReverbWetTarget = std::clamp(target, 0.0f, 1.0f);
    m_SfxReverbWetRamp = rampMs;
}

void AudioManager::ResetSfxReverb() {
    m_SfxReverbWetCurrent = 0.0f;
    m_SfxReverbWetTarget = 0.0f;

    verblib_set_wet(&m_SfxReverb.reverb, 0.0f);
}

void AudioManager::SetSfxReverbRoomSize(float roomSize) {
    if (!m_SfxReverbInitialized) return;

    verblib_set_room_size(&m_SfxReverb.reverb, std::clamp(roomSize, 0.0f, 1.0f));
}

void AudioManager::SetSfxReverbDamping(float damping) {
    if (!m_SfxReverbInitialized) return;

    verblib_set_damping(&m_SfxReverb.reverb, std::clamp(damping, 0.0f, 1.0f));
}

void AudioManager::SetSoundPosition(uint64_t soundID, glm::vec3 position) {
    ma_sound* sound = FindSound(soundID, "Set sound position");
    if (!sound) return;

    // Set sound position
    glm::vec3 p = ConvertHandedness(position);
    ma_sound_set_position(sound, p.x, p.y, p.z);
}

void AudioManager::SetSoundVolume(uint64_t soundID, float volume) {
    ma_sound* sound = FindSound(soundID, "Set sound volume");
    if (!sound) return;

    // Set sound volume; volume is expressed in percentage of 0 to 100
    ma_sound_set_volume(sound, std::clamp(volume, MinVolume, MaxVolume) / 100);
}

void AudioManager::SetSoundLoop(uint64_t soundID, bool loop) {
    ma_sound* sound = FindSound(soundID, "Set sound loop");
    if (!sound) return;

    ma_sound_set_looping(sound, loop);
}

void AudioManager::SetSoundPitch(uint64_t soundID, float pitch) {
    ma_sound* sound = FindSound(soundID, "Set sound pitch");
    if (!sound) return;

    ma_sound_set_pitch(sound, std::clamp(pitch, MinPitch, MaxPitch));
}

void AudioManager::SetSoundSpatialized(uint64_t soundID, bool spatialized) {
    ma_sound* sound = FindSound(soundID, "Set sound spatialized");
    if (!sound) return;

    ma_sound_set_spatialization_enabled(sound, spatialized);
}

void AudioManager::SetSoundDistance(uint64_t soundID, float minDistance, float maxDistance) {
    ma_sound* sound = FindSound(soundID, "Set sound distance");
    if (!sound) return;

    float clampMin = std::clamp(minDistance, MinDistanceLimit, MaxDistanceLimit - DistanceGap);
    float clampMax = std::clamp(maxDistance, clampMin + DistanceGap, MaxDistanceLimit);

    ma_sound_set_min_distance(sound, clampMin);
    ma_sound_set_max_distance(sound, clampMax);
}

void AudioManager::SetListenerPosition(glm::vec3 position) {
    if (!EngineReady("Set listener position")) return;

    m_ListenerPosition = position;

    // Set engine position
    glm::vec3 p = ConvertHandedness(position);
    ma_engine_listener_set_position(&m_AudioEngine, 0, p.x, p.y, p.z);
}

void AudioManager::SetListenerDirection(glm::vec3 direction) {
    if (!EngineReady("Set listener direction")) return;

    // Set engine direction
    glm::vec3 d = ConvertHandedness(direction);
    ma_engine_listener_set_direction(&m_AudioEngine, 0, d.x, d.y, d.z);
}

void AudioManager::RemoveFadingSounds() {
    uint64_t currentTime = ma_engine_get_time_in_milliseconds(&m_AudioEngine);

    for (auto it = m_FadingOutSounds.begin(); it != m_FadingOutSounds.end();) {
        auto sound = m_PlayingSounds.find(it->first);
        if (sound == m_PlayingSounds.end()) {
            it = m_FadingOutSounds.erase(it);
        } else if (currentTime >= it->second) {
            ForgetSound(it->first);
            m_PlayingSounds.erase(sound);
            it = m_FadingOutSounds.erase(it);
        } else {
            ++it;
        }
    }
}

void AudioManager::ClearCache() {
    m_AudioCache.clear();
    ClearClips();
}

void AudioManager::ClearAudio() {
    ClearClips();
    ResetSfxReverb();
}

void AudioManager::ClearClips() {
    std::cout << "[Audio] ClearClips: dropping " << m_PlayingSounds.size() << " sounds" << std::endl;

    m_FadingOutSounds.clear();
    m_CurrentSoundID = 0;
    m_CurrentAudioClip = nullptr;

    m_MusicStack.clear();

    m_DetachedSounds.clear();
    m_PlayingSounds.clear();

    m_SoundBusMap.clear();
}
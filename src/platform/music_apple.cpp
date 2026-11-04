// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/music.h"

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>

namespace s2 {

namespace {

class AppleMusicPlayer final : public MusicPlayer {
public:
    AppleMusicPlayer() { NewMusicPlayer(&player_); }
    ~AppleMusicPlayer() override {
        stop();
        if (sequence_) DisposeMusicSequence(sequence_);
        if (player_) DisposeMusicPlayer(player_);
    }
    void setSongs(std::vector<Bytes> smfs) override { songs_ = std::move(smfs); }
    void start() override {
        if (songs_.empty() || !player_) return;
        playing_ = true;
        playSong(current_);
    }
    void stop() override {
        if (player_) MusicPlayerStop(player_);
        playing_ = false;
    }
    void setVolume(int v) override {
        volume_ = std::clamp(v, 0, 100);
        applyVolume();
    }
    void update() override {
        if (!playing_ || !player_) return;
        MusicTimeStamp now = 0;
        MusicPlayerGetTime(player_, &now);
        if (now >= length_) {
            current_ = after(current_, songs_.size());
            playSong(current_);
        }
    }
    int current() const override { return playing_ ? static_cast<int>(current_) : -1; }
    void play(std::size_t index) override {
        if (songs_.empty() || !player_) return;
        current_ = index % songs_.size();
        playing_ = true;
        playSong(current_);
    }

private:
    // The sequence's graph ends in the output unit; its volume is the music's.
    void applyVolume() {
        AUGraph graph = nullptr;
        if (!sequence_ || MusicSequenceGetAUGraph(sequence_, &graph) != noErr || !graph) return;
        UInt32 n = 0;
        AUGraphGetNodeCount(graph, &n);
        for (UInt32 i = 0; i < n; ++i) {
            AUNode node = 0;
            AudioComponentDescription desc{};
            AudioUnit unit = nullptr;
            if (AUGraphGetIndNode(graph, i, &node) != noErr || AUGraphNodeInfo(graph, node, &desc, &unit) != noErr || !unit) continue;
            if (desc.componentType == kAudioUnitType_Output)
                AudioUnitSetParameter(unit, kHALOutputParam_Volume, kAudioUnitScope_Global, 0, static_cast<float>(volume_) / 100.0f, 0);
        }
    }
    void playSong(std::size_t i) {
        MusicPlayerStop(player_);
        if (sequence_) DisposeMusicSequence(sequence_);
        sequence_ = nullptr;
        NewMusicSequence(&sequence_);
        const Bytes& smf = songs_[i];
        CFDataRef data = CFDataCreate(nullptr, smf.data(), static_cast<CFIndex>(smf.size()));
        OSStatus err = MusicSequenceFileLoadData(sequence_, data, kMusicSequenceFile_MIDIType, 0);
        CFRelease(data);
        if (err != noErr) return;
        // The song's length: the longest track.
        length_ = 0;
        UInt32 tracks = 0;
        MusicSequenceGetTrackCount(sequence_, &tracks);
        for (UInt32 t = 0; t < tracks; ++t) {
            MusicTrack track = nullptr;
            MusicTimeStamp len = 0;
            UInt32 size = sizeof(len);
            if (MusicSequenceGetIndTrack(sequence_, t, &track) == noErr &&
                MusicTrackGetProperty(track, kSequenceTrackProperty_TrackLength, &len, &size) == noErr)
                length_ = std::max(length_, len);
        }
        MusicPlayerSetSequence(player_, sequence_);
        MusicPlayerSetTime(player_, 0);
        MusicPlayerPreroll(player_);
        MusicPlayerStart(player_);
        applyVolume();
    }

    ::MusicPlayer player_ = nullptr;
    MusicSequence sequence_ = nullptr;
    MusicTimeStamp length_ = 0;
    std::vector<Bytes> songs_;
    std::size_t current_ = 0;
    int volume_ = 100;
    bool playing_ = false;
};

}  // namespace

std::unique_ptr<MusicPlayer> createMusicPlayer() { return std::make_unique<AppleMusicPlayer>(); }

}  // namespace s2

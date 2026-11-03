#include "platform/music.h"

#include <AudioToolbox/AudioToolbox.h>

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
        play(current_);
    }
    void stop() override {
        if (player_) MusicPlayerStop(player_);
        playing_ = false;
    }
    void update() override {
        if (!playing_ || !player_) return;
        MusicTimeStamp now = 0;
        MusicPlayerGetTime(player_, &now);
        if (now >= length_) {
            current_ = (current_ + 1) % songs_.size();
            play(current_);
        }
    }

private:
    void play(std::size_t i) {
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
    }

    ::MusicPlayer player_ = nullptr;
    MusicSequence sequence_ = nullptr;
    MusicTimeStamp length_ = 0;
    std::vector<Bytes> songs_;
    std::size_t current_ = 0;
    bool playing_ = false;
};

}  // namespace

std::unique_ptr<MusicPlayer> createMusicPlayer() { return std::make_unique<AppleMusicPlayer>(); }

}  // namespace s2

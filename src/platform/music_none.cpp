#include "platform/music.h"

namespace s2 {

namespace {
class SilentMusicPlayer final : public MusicPlayer {
public:
    void setSongs(std::vector<Bytes>) override {}
    void start() override {}
    void stop() override {}
    void update() override {}
};
}  // namespace

std::unique_ptr<MusicPlayer> createMusicPlayer() { return std::make_unique<SilentMusicPlayer>(); }

}  // namespace s2

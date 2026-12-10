// Music player: commands and state shared by both platforms. The device part (thread, output) is
// music_player_win.cpp (WASAPI) or music_player_mac.cpp (AudioQueue).
#include "vjjjj/media/music_player.hpp"

#include "vjjjj/core/log.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::media {

MusicPlayer::State MusicPlayer::state() const {
    const std::uint64_t v = state_.load(std::memory_order_acquire);
    // A state that belongs to an earlier open() (the thread has not reached the new one yet).
    if ((v >> 8) != serial_.load(std::memory_order_acquire)) return State::Loading;
    return static_cast<State>(v & 0xff);
}

void MusicPlayer::open(std::string path, bool play, double start) {
    Command c;
    c.op = Op::Open;
    c.path = std::move(path);
    c.value = start;
    c.play = play;
    c.serial = serial_.fetch_add(1, std::memory_order_acq_rel) + 1;
    position_.store(start, std::memory_order_relaxed);
    post(std::move(c));
}
void MusicPlayer::play() { post({Op::Play}); }
void MusicPlayer::pause() { post({Op::Pause}); }
void MusicPlayer::seek(double seconds) {
    Command c;
    c.op = Op::Seek;
    c.value = seconds;
    position_.store(seconds, std::memory_order_relaxed); // the GUI shows the target at once
    post(std::move(c));
}
void MusicPlayer::close() {
    Command c;
    c.op = Op::Close;
    c.serial = serial_.fetch_add(1, std::memory_order_acq_rel) + 1;
    post(std::move(c));
}

bool MusicPlayer::poll_track(std::uint64_t have, Track& out) {
    std::unique_lock lock(track_mutex_, std::try_to_lock);
    if (!lock.owns_lock() || track_.version == have) return false;
    out = track_;
    return true;
}

} // namespace vjjjj::media

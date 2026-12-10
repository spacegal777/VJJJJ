#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace vjjjj::media {

// Music files for the Music panel (ADR-043). Tags and cover art come from the file; when it has
// no embedded picture, cover.jpg / folder.jpg (or .png) next to it is used.
struct AudioFileInfo {
    std::string title, artist, album; // empty when the file has no such tag
    double duration = 0.0;            // seconds, 0 if unknown
    int sample_rate = 0;
    int channels = 0;                 // of the file; read() always delivers stereo
    std::string codec;
    int cover_size = 0;               // cover_rgba is cover_size x cover_size RGBA8 (centre crop), 0 = none
    std::vector<std::uint8_t> cover_rgba;
};

// One opened music file, decoded with FFmpeg. Not thread-safe; owned by one thread.
class AudioFile {
public:
    // Fails with a readable message (missing file, no audio stream, unsupported sample format).
    [[nodiscard]] static std::expected<std::unique_ptr<AudioFile>, std::string> open(const std::string& path_utf8, int cover_size = 256);
    ~AudioFile();
    AudioFile(const AudioFile&) = delete;
    AudioFile& operator=(const AudioFile&) = delete;

    [[nodiscard]] const AudioFileInfo& info() const;
    // Appends up to `max_frames` interleaved stereo float frames at info().sample_rate to `out`.
    // Returns the number appended; 0 means the end of the file (or a decode error, logged).
    std::size_t read(std::vector<float>& out, std::size_t max_frames);
    // Next read() starts at `seconds` (clamped to the file). False if the file cannot seek.
    bool seek(double seconds);
    // Seconds of the next frame read() returns.
    [[nodiscard]] double position() const;

    struct Impl;

private:
    explicit AudioFile(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// True for file extensions the Music panel accepts.
[[nodiscard]] bool is_audio_file(const std::string& path_utf8);

} // namespace vjjjj::media

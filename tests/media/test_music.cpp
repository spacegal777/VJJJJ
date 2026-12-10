// Music files (ADR-043): decoding, tags, cover art, seeking, and the player's state machine.
#include "vjjjj/media/audio_file.hpp"
#include "vjjjj/media/music_player.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {

std::string u8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

template <typename T> void put(std::string& b, T v) { b.append(reinterpret_cast<const char*>(&v), sizeof(T)); }

// 16-bit mono PCM WAV with a sine and a LIST/INFO chunk (title, artist).
void write_wav(const fs::path& p, int rate, double seconds, const std::string& title, const std::string& artist,
               const std::string& id3 = {}) {
    const int n = static_cast<int>(rate * seconds);
    std::string info = "INFO";
    for (auto [id, text] : {std::pair{"INAM", title}, std::pair{"IART", artist}}) {
        std::string t = text;
        t.push_back('\0');
        if (t.size() & 1) t.push_back('\0');
        info += id;
        put(info, static_cast<std::uint32_t>(text.size() + 1));
        info += t;
    }
    std::string b = "RIFF";
    const std::size_t id3_chunk = id3.empty() ? 0 : 8 + id3.size() + (id3.size() & 1);
    put(b, static_cast<std::uint32_t>(4 + 8 + 16 + 8 + info.size() + 8 + n * 2 + id3_chunk));
    b += "WAVEfmt ";
    put(b, std::uint32_t{16});
    put(b, std::uint16_t{1});
    put(b, std::uint16_t{1});
    put(b, static_cast<std::uint32_t>(rate));
    put(b, static_cast<std::uint32_t>(rate * 2));
    put(b, std::uint16_t{2});
    put(b, std::uint16_t{16});
    b += "LIST";
    put(b, static_cast<std::uint32_t>(info.size()));
    b += info;
    b += "data";
    put(b, static_cast<std::uint32_t>(n * 2));
    for (int i = 0; i < n; ++i) put(b, static_cast<std::int16_t>(std::lround(std::sin(i * 0.05) * 16000)));
    if (!id3.empty()) {
        b += "id3 ";
        put(b, static_cast<std::uint32_t>(id3.size()));
        b += id3;
        if (id3.size() & 1) b.push_back('\0');
    }
    std::ofstream(p, std::ios::binary).write(b.data(), static_cast<std::streamsize>(b.size()));
}

// ID3v2.4 tag with a UTF-8 title and an embedded picture (APIC), as MP3/WAV files carry them.
std::string id3_tag(const std::string& title, const std::string& picture) {
    auto synchsafe = [](std::size_t v) {
        return std::string{static_cast<char>((v >> 21) & 127), static_cast<char>((v >> 14) & 127), static_cast<char>((v >> 7) & 127),
                           static_cast<char>(v & 127)};
    };
    auto frame = [&](const char* id, const std::string& body) { return std::string(id) + synchsafe(body.size()) + std::string(2, '\0') + body; };
    const std::string frames = frame("TIT2", "\x03" + title) + frame("APIC", std::string("\x03image/png") + '\0' + '\x03' + '\0' + picture);
    return std::string("ID3\x04") + std::string(2, '\0') + synchsafe(frames.size()) + frames;
}

// A solid-colour PNG (RGB8, stored deflate blocks: no compression library needed).
std::uint32_t crc32(const std::uint8_t* p, std::size_t n, std::uint32_t c = 0xffffffffu) {
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return c;
}

bool write_png(const fs::path& p, int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    auto be32 = [](std::string& s, std::uint32_t v) {
        for (int k = 3; k >= 0; --k) s.push_back(static_cast<char>((v >> (k * 8)) & 0xff));
    };
    auto chunk = [&](std::string& out, const char* type, const std::string& data) {
        be32(out, static_cast<std::uint32_t>(data.size()));
        const std::string td = std::string(type, 4) + data;
        out += td;
        be32(out, crc32(reinterpret_cast<const std::uint8_t*>(td.data()), td.size()) ^ 0xffffffffu);
    };
    std::string raw; // filter byte 0 + RGB per row
    for (int y = 0; y < h; ++y) {
        raw.push_back('\0');
        for (int x = 0; x < w; ++x) raw += {static_cast<char>(r), static_cast<char>(g), static_cast<char>(b)};
    }
    std::string z = "\x78\x01"; // zlib header, stored blocks
    for (std::size_t at = 0; at < raw.size() || at == 0;) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? '\x01' : '\x00');
        z += {static_cast<char>(n & 0xff), static_cast<char>(n >> 8), static_cast<char>(~n & 0xff), static_cast<char>((~n >> 8) & 0xff)};
        z += raw.substr(at, n);
        at += n;
        if (n == 0) break;
    }
    std::uint32_t a = 1, bsum = 0; // Adler-32
    for (unsigned char c : raw) {
        a = (a + c) % 65521;
        bsum = (bsum + a) % 65521;
    }
    be32(z, (bsum << 16) | a);
    std::string ihdr;
    be32(ihdr, static_cast<std::uint32_t>(w));
    be32(ihdr, static_cast<std::uint32_t>(h));
    ihdr += {8, 2, 0, 0, 0}; // 8-bit RGB
    std::string png = "\x89PNG\r\n\x1a\n";
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    std::ofstream f(p, std::ios::binary);
    f.write(png.data(), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(f);
}

fs::path scratch_dir(const char* name) {
    const fs::path d = fs::temp_directory_path() / (std::string(name) + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

} // namespace

TEST_CASE("A music file decodes to stereo with its tags, cover and seeking", "[media][music]") {
    const fs::path dir = scratch_dir("vjjjj_music_");
    const fs::path wav = dir / L"トラック.wav"; // non-ASCII names must work
    write_wav(wav, 22050, 1.0, "Night Drive", "VJJJJ Band");
    REQUIRE(write_png(dir / L"cover.png", 40, 20, 200, 30, 60));

    auto f = media::AudioFile::open(u8(wav), 64);
    REQUIRE(f);
    const media::AudioFileInfo& in = (*f)->info();
    REQUIRE(in.sample_rate == 22050);
    REQUIRE(in.channels == 1);
    REQUIRE(in.duration == Catch::Approx(1.0).margin(0.01));
    REQUIRE(in.title == "Night Drive");
    REQUIRE(in.artist == "VJJJJ Band");
    // No embedded picture: cover.png next to the file, cropped square and scaled.
    REQUIRE(in.cover_size == 64);
    REQUIRE(in.cover_rgba.size() == 64u * 64 * 4);
    REQUIRE(in.cover_rgba[0] == 200);
    REQUIRE(in.cover_rgba[1] == 30);
    REQUIRE(in.cover_rgba[3] == 255);

    std::vector<float> out;
    std::size_t total = 0;
    while (const std::size_t n = (*f)->read(out, 1000)) total += n;
    REQUIRE(total == 22050);
    REQUIRE(out.size() == 22050u * 2);
    REQUIRE(out[2 * 100] == out[2 * 100 + 1]); // mono is copied to both sides
    REQUIRE(out[2 * 100] == Catch::Approx(std::sin(100 * 0.05) * 16000 / 32768.0).margin(1e-3));

    REQUIRE((*f)->seek(0.5));
    REQUIRE((*f)->position() == Catch::Approx(0.5));
    out.clear();
    total = 0;
    while (const std::size_t n = (*f)->read(out, 4096)) total += n;
    REQUIRE(static_cast<double>(total) == Catch::Approx(11025).margin(64));
    REQUIRE((*f)->position() == Catch::Approx(1.0).margin(0.01));

    auto missing = media::AudioFile::open(u8(dir / "nope.mp3"));
    REQUIRE_FALSE(missing);
    REQUIRE(missing.error().find("nope.mp3") != std::string::npos);

    REQUIRE(media::is_audio_file("a/b/Song.MP3"));
    REQUIRE(media::is_audio_file("x.flac"));
    REQUIRE_FALSE(media::is_audio_file("clip.mp4"));
    f->reset();
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("Embedded cover art wins over a folder picture", "[media][music]") {
    const fs::path dir = scratch_dir("vjjjj_cover_");
    REQUIRE(write_png(dir / "embedded.png", 30, 30, 10, 200, 90));
    std::ifstream f(dir / "embedded.png", std::ios::binary);
    const std::string png((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    REQUIRE(write_png(dir / "folder.png", 30, 30, 250, 250, 0)); // must not be used
    write_wav(dir / "song.wav", 8000, 0.2, "", "", id3_tag("夜の曲", png));
    auto a = media::AudioFile::open(u8(dir / "song.wav"), 32);
    REQUIRE(a);
    const media::AudioFileInfo& in = (*a)->info();
    REQUIRE(in.title == "夜の曲"); // the ID3 title replaces the empty INFO one
    REQUIRE(in.cover_size == 32);
    REQUIRE(in.cover_rgba[0] == 10);
    REQUIRE(in.cover_rgba[1] == 200);
    REQUIRE(in.cover_rgba[2] == 90);
    std::vector<float> out;
    REQUIRE((*a)->read(out, 100000) == 1600); // the picture is not audio
    a->reset();
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("The music player plays, pauses, seeks and ends", "[media][music]") {
    const fs::path dir = scratch_dir("vjjjj_player_");
    const fs::path wav = dir / "short.wav";
    write_wav(wav, 48000, 0.6, "t", "a");
    using State = media::MusicPlayer::State;
    media::MusicPlayer p;
    p.volume = 0.0f; // silent: tests must not make noise
    auto wait_for = [&](auto pred, double seconds) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        for (;;) { // pred is called until it is true once (poll_track consumes a change)
            if (pred()) return true;
            if (std::chrono::steady_clock::now() >= until) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    REQUIRE(p.state() == State::Empty);

    p.open(u8(wav), false);
    REQUIRE(wait_for([&] { return p.state() != State::Loading; }, 5.0));
    media::MusicPlayer::Track t;
    REQUIRE(wait_for([&] { return p.poll_track(0, t); }, 1.0));
    if (p.state() == State::Failed && t.error == "no audio output device") SKIP("no audio output device on this machine");
    REQUIRE(p.state() == State::Paused);
    REQUIRE(t.serial == p.serial());
    REQUIRE(t.info.duration == Catch::Approx(0.6).margin(0.01));
    REQUIRE(p.position() == 0.0);

    p.seek(0.2);
    p.play();
    REQUIRE(wait_for([&] { return p.state() == State::Playing; }, 2.0));
    REQUIRE(wait_for([&] { return p.position() > 0.25; }, 2.0));
    p.pause();
    REQUIRE(wait_for([&] { return p.state() == State::Paused; }, 2.0));
    const double held = p.position();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(p.position() == Catch::Approx(held).margin(0.02));

    p.play();
    REQUIRE(wait_for([&] { return p.state() == State::Ended; }, 3.0));
    REQUIRE(p.position() == Catch::Approx(0.6).margin(0.01));
    p.play(); // from the end: starts over
    REQUIRE(wait_for([&] { return p.state() == State::Playing; }, 2.0));
    REQUIRE(p.position() < 0.5);

    // A state from an earlier open() never shows after a new one.
    p.open(u8(dir / "missing.wav"), true);
    REQUIRE(p.state() == State::Loading);
    REQUIRE(wait_for([&] { return p.state() == State::Failed; }, 5.0));
    REQUIRE(wait_for([&] { return p.poll_track(t.version, t); }, 1.0));
    REQUIRE_FALSE(t.error.empty());

    p.close();
    REQUIRE(wait_for([&] { return p.state() == State::Empty; }, 2.0));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

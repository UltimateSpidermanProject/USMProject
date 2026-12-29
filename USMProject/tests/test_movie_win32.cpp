// Integration test with the user's own PC installation. No window, audio output or captures.
#include "movie_win32.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Use a separate, uniquely owned install for the two failure cases.
struct BrokenInstall {
    const fs::path root = fs::temp_directory_path() /
        (L"USMProject movie test " + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));

    BrokenInstall() { check(fs::create_directory(root), "Could not create temporary install"); }
    ~BrokenInstall() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

void check_failures(openusm::BinkMovie& movie) {
    const BrokenInstall bad;
    const auto movies = bad.root / L"Data/movies/pc";
    fs::create_directories(movies);
    check(!movie.open(bad.root, L"missing.dat") && !movie.is_open(), "Opened missing file");
    {
        std::ofstream out(movies / L"broken.dat", std::ios::binary);
        out.write("BIKi", 4);
        out.close();
        check(out.good(), "Could not write truncated Bink fixture");
    }
    check(!movie.open(bad.root, L"broken.dat") && !movie.is_open(), "Opened truncated Bink");
    movie.release();
}

void check_intro(openusm::BinkMovie& movie, const fs::path& install, const wchar_t* name,
                 unsigned height, unsigned count, unsigned min_audio_samples) {
    std::printf("MOVIE_TEST %ls\n", name);
    check(movie.open(install, name) && movie.is_open(), "Could not open intro");
    check(movie.decoded == 0 && movie.remaining == count && !movie.wait(), "Incorrect initial playback state");
    check(movie.frame.width == 640 && movie.frame.height == height, "Wrong intro dimensions");
    std::vector<std::uint8_t> first;
    bool changed = false;
    for (unsigned i = 1; i <= count; ++i) {
        check(movie.advance(false), "Intro ended early");
        check(movie.decoded == i && movie.remaining == count - i, "Incorrect frame count");
        const auto& frame = movie.frame;
        check(frame.row_stride == 640 * 4 && frame.rgba.size() == frame.row_stride * height,
              "Incorrect RGBA frame size");
        check(frame.rgba[3] == 255, "Transparent movie frame");
        if (i == 1) first = frame.rgba;
        else if (!changed) changed = frame.rgba != first;
    }
    check(changed, "Intro picture never changed");
    check(!movie.advance(false) && movie.decoded == count && !movie.remaining, "Advanced past end of intro");
    const auto samples = movie.audio_samples();
    check(min_audio_samples ? samples >= min_audio_samples : samples == 0, "Unexpected decoded audio duration");
    std::printf("MOVIE_TEST frames=%u samples=%llu\n", count, static_cast<unsigned long long>(samples));
    movie.release();
    check(!movie.is_open(), "Movie remained open after release");
}

void test_movies(const fs::path& install) {
    openusm::BinkMovie movie;
    movie.set_audio_output(false);
    check_failures(movie);

    // The mission's WBK stream replaces the embedded track before the first frame.
    check(movie.open(install, L"S01_FaPr_IGC1.dat"), "Could not open S01");
    movie.mute();
    for (unsigned i = 0; i < 12; ++i) check(movie.advance(false), "Muted mission stopped playing");
    check(movie.audio_samples() == 0, "Muted mission decoded duplicate audio");

    // Reopening a playing movie must clear mute and reset playback. The two
    // audio tracks are 13 s at 22050 Hz and 4.8 s at 44100 Hz, respectively.
    check_intro(movie, install, L"mlogonosound.dat", 480, 390, 12 * 22050);
    check_intro(movie, install, L"Treyarch_USM_logo.dat", 480, 91, 0);
    check_intro(movie, install, L"beenox_short.dat", 448, 145, 4 * 44100);

    // Decode the remaining PC movie catalog through EOF without publicizing
    // any images or audio. Exercise both embedded audio codecs when present.
    const struct { const wchar_t* file; unsigned frames; bool sound; } other[] = {
        {L"ATVI spin logo 640 none.dat", 323, false},
        {L"S01_FaPr_IGC1.dat", 3243, true},
        {L"S08_ClTr_IGC2.dat", 1741, true},
        {L"S13_FnBt_IGC1.dat", 5215, false},
        {L"S13_FnBt_IGC2.dat", 3187, false},
        {L"V08_ElFn_IGC1.dat", 1885, false},
        {L"V08_ElFn_IGC3.dat", 1778, true},
        {L"V09_IGC1_03and4.dat", 485, false},
    };
    for (const auto& clip : other) {
        std::printf("MOVIE_TEST %ls\n", clip.file);
        check(movie.open(install, clip.file) && movie.remaining == clip.frames, "Invalid PC movie");
        while (movie.remaining) check(movie.advance(false), "PC movie stopped early");
        check(movie.decoded == clip.frames, "Unexpected movie duration");
        check((movie.audio_samples() != 0) == clip.sound, "Unexpected movie audio");
    }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        std::filesystem::path install;
        if (argc == 2) install = argv[1];
        else if (argc == 1) {
            const auto* corpus = _wgetenv(L"OPENUSM_CORPUS");
            if (!corpus || !*corpus) {
                std::puts("MOVIE_TEST skipped, pass the game folder or set OPENUSM_CORPUS to Data/packs/pc");
                return 77;
            }
            install = std::filesystem::canonical(corpus).parent_path().parent_path().parent_path();
        } else {
            std::fputs("Usage: test_movie_win32 [game-folder]\n", stderr);
            return 2;
        }
        test_movies(install);
        std::puts("MOVIE_TEST passed");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "MOVIE_TEST failed: %s\n", e.what());
        return 1;
    }
}

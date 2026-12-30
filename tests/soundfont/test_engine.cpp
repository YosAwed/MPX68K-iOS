// SoundFontEngine tests with the synthetic SoundFont of make_test_sf2.py, whose presets
// are sine waves of different pitches. No ROMs or real SoundFonts needed.
#include "../../X68000 Shared/SoundFont/SoundFontEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static std::string path;
constexpr double kRate = 48000;
using Bytes = std::vector<uint8_t>;

struct Synth {
    X68SoundFont *sf;
    explicit Synth(int mode) : sf(X68SF_Open(path.c_str(), mode, kRate)) { if (!sf) { puts("cannot open"); exit(1); } }
    ~Synth() { X68SF_Close(sf); }
    void send(const Bytes &b) { X68SF_Send(sf, b.data(), b.size()); }
    void send(std::initializer_list<Bytes> all) { for (auto &b : all) send(b); }
    struct Audio { std::vector<float> l, r; };
    Audio render(size_t n) {
        Audio a{std::vector<float>(n), std::vector<float>(n)};
        X68SF_Render(sf, a.l.data(), a.r.data(), n);
        return a;
    }
    std::pair<int, int> preset(int part) {
        int b = -1, p = -1;
        X68SF_GetPartPreset(sf, part, &b, &p);
        return {b, p};
    }
};
static double rms(const std::vector<float> &v) {
    double s = 0;
    for (float x : v) s += x * x;
    return std::sqrt(s / double(v.size()));
}
static double pitch(const std::vector<float> &v) {
    double first = -1, last = -1;
    int n = 0;
    for (size_t i = 1; i < v.size(); i++)
        if (v[i - 1] < 0 && v[i] >= 0) {
            last = double(i - 1) + v[i - 1] / (v[i - 1] - v[i]);
            if (first < 0) first = last; else n++;
        }
    return n ? n * kRate / (last - first) : 0;
}
static bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance * b; }
/// Plays note 60 on a channel after `setup` and returns its pitch in Hz.
static double heard(int mode, std::initializer_list<Bytes> setup, int channel = 0, int note = 60) {
    Synth s(mode);
    s.send(Bytes{uint8_t(0xB0 | channel), 91, 0});
    s.send(setup);
    s.send(Bytes{uint8_t(0x90 | channel), uint8_t(note), 100});
    s.render(2400);
    return pitch(s.render(9600).l);
}
static Bytes roland(uint8_t model, Bytes body) {
    Bytes m{0xF0, 0x41, 0x10, model, 0x12};
    int sum = 0;
    for (uint8_t b : body) { m.push_back(b); sum += b; }
    m.push_back(uint8_t(-sum & 127));
    m.push_back(0xF7);
    return m;
}
#define PITCH(want, ...) do { double got = heard(__VA_ARGS__); CHECK(near(got, want, 0.004), "pitch %.1f, want %.1f", got, double(want)); } while (0)

static void presets() {
    const int GS = X68SF_MODE_GS;
    PITCH(441, GS, {});
    PITCH(551.25, GS, {{0xC0, 1}});
    PITCH(735, GS, {{0xC0, 48}});
    PITCH(882, GS, {{0xB0, 0, 8}, {0xC0, 48}});             // GS variation
    PITCH(735, GS, {{0xB0, 0, 16}, {0xC0, 48}});            // missing variation -> capital tone
    PITCH(735, GS, {{0xB0, 0, 17}, {0xC0, 48}});            // not a GS bank
    PITCH(882, GS, {{0xB0, 0, 9}, {0xC0, 48}});             // sub-variation -> its bank
    PITCH(735, GS, {{0xC0, 50}});                           // missing program -> same family
    PITCH(441, GS, {{0xC0, 100}});                          // nothing close -> piano
    PITCH(1102.5, GS, {}, 9);
    PITCH(1470, GS, {{0xC9, 8}}, 9);
    PITCH(1470, GS, {{0xC9, 9}}, 9);                        // kit variation
    PITCH(1102.5, GS, {{0xC9, 56}}, 9);                     // missing kit -> standard
    PITCH(882, GS, {}, 0, 72);                              // an octave up
}

static void gsMessages() {
    const int GS = X68SF_MODE_GS;
    PITCH(1102.5, GS, {roland(0x42, {0x40, 0x11, 0x15, 1})});         // part 1 as drums
    PITCH(441, GS, {roland(0x42, {0x40, 0x10, 0x15, 0})}, 9);         // part 10 as melodic
    PITCH(735, GS, {roland(0x42, {0x40, 0x11, 0x00, 0, 48})});        // tone number
    PITCH(735, GS, {{0xC1, 48}, roland(0x42, {0x40, 0x12, 0x02, 0}), roland(0x42, {0x40, 0x11, 0x02, 16})}); // rx channel
    PITCH(441, GS, {{0xC0, 48}, roland(0x42, {0x40, 0x00, 0x7F, 0})}); // GS reset
    PITCH(441, GS, {{0xC0, 48}, {0xF0, 0x7E, 0x7F, 9, 1, 0xF7}});     // GM on
    Bytes bad = roland(0x42, {0x40, 0x00, 0x7F, 0});
    bad[bad.size() - 2] ^= 1;
    PITCH(735, GS, {{0xC0, 48}, bad});                                // wrong checksum: ignored
    PITCH(735, GS, {{0xC0, 48}, roland(0x16, {0x7F, 0, 0, 0})});      // MT-32 data: ignored
}

static void bend() {
    const double st = std::pow(2, 1 / 12.0);
    PITCH(441 * st * st, X68SF_MODE_GS, {{0xE0, 127, 127}});
    PITCH(882, X68SF_MODE_GS, {{0xB0, 101, 0}, {0xB0, 100, 0}, {0xB0, 6, 12}, {0xE0, 127, 127}});
    // Data entry for an NRPN must not change the bend range.
    PITCH(441 * st * st, X68SF_MODE_GS, {{0xB0, 101, 0}, {0xB0, 100, 0}, {0xB0, 99, 1}, {0xB0, 98, 8}, {0xB0, 6, 12}, {0xE0, 127, 127}});
    // MT-32: an octave by default. Program 0 plays GM 0.
    PITCH(882, X68SF_MODE_MT32, {{0xC1, 0}, {0xE1, 127, 127}}, 1);
}

static void mt32() {
    const int M = X68SF_MODE_MT32;
    { // Only channels 2-10 sound.
        Synth s(M);
        for (int c : {0, 10, 15}) s.send(Bytes{uint8_t(0x90 | c), 60, 100});
        CHECK(X68SF_ActiveVoices(s.sf) == 0, "unassigned MIDI channels sound");
    }
    PITCH(735, M, {{0xC1, 48}}, 1);           // StrSect1 -> Strings
    PITCH(551.25, M, {{0xC1, 1}}, 1);         // AcouPiano2 -> Bright Piano
    PITCH(735, M, {{0xC1, 50}}, 1);           // StrSect3 -> Strings
    PITCH(1102.5, M, {}, 9);
    PITCH(1102.5, M, {{0xC9, 8}}, 9);         // the rhythm part ignores program changes
    PITCH(735, M, {{0xC1, 48}, {0xB1, 0, 8}, {0xC1, 48}}, 1); // no bank select
    // Channel assignment: part 1 to channel 1.
    PITCH(735, M, {{0xC1, 48}, roland(0x16, {0x10, 0, 0x0D, 0})}, 0);
    // Patch temporary area: part 1 gets timbre A48.
    PITCH(735, M, {roland(0x16, {3, 0, 0, 0, 48})}, 1);
    // Patch memory: program 5 redefined as timbre A48, an octave up.
    PITCH(1470, M, {roland(0x16, {5, 0, 5 * 8, 0, 48, 36}), {0xC1, 5}}, 1);
    // A timbre defined by the game: falls back to the program's own preset.
    PITCH(735, M, {roland(0x16, {5, 0x03, 0, 2, 7}), {0xC1, 48}}, 1);
    // Reset undoes it all.
    PITCH(441, M, {roland(0x16, {5, 0, 0, 0, 48}), roland(0x16, {0x7F, 0, 0, 0}), {0xC1, 0}}, 1);
    { // The MT-32 pans the other way.
        Synth s(M);
        s.send({{0xC1, 48}, {0xB1, 10, 127}, {0x91, 60, 100}});
        auto a = s.render(4800);
        CHECK(rms(a.l) > 5 * rms(a.r) /* reverb */, "MT-32 pan %.4f %.4f", rms(a.l), rms(a.r));
    }
    { // Sound effects of the CM-32L have no counterpart.
        Synth s(M);
        s.send(Bytes{0x99, 80, 100});
        CHECK(X68SF_ActiveVoices(s.sf) == 0, "CM-32L effects sound");
    }
}

static void levels() {
    Synth s(X68SF_MODE_GS);
    s.send({{0xB0, 91, 0}, {0xB0, 10, 0}, {0x90, 60, 100}});
    s.render(2400);
    auto a = s.render(4800);
    CHECK(rms(a.l) > 0.01 && rms(a.r) < 1e-4, "pan left %.4f %.4f", rms(a.l), rms(a.r));
    const double full = rms(a.l);
    s.send(Bytes{0xB0, 11, 64});
    s.render(480);
    CHECK(near(rms(s.render(4800).l), full * std::pow(64 / 127.0, 2), 0.02), "expression");
    s.send({{0xB0, 121, 0}});
    s.render(480);
    CHECK(near(rms(s.render(4800).l), full, 0.02), "reset controllers keeps volume and pan");
    s.send(Bytes{0xF0, 0x7F, 0x7F, 4, 1, 0, 0, 0xF7});
    CHECK(rms(s.render(4800).l) == 0, "master volume 0");

    Synth loud(X68SF_MODE_GS);
    for (int c = 0; c < 16; c++) {
        loud.send(Bytes{uint8_t(0xB0 | c), 7, 127});
        for (int n = 40; n < 52; n++) loud.send(Bytes{uint8_t(0x90 | c), uint8_t(n), 127});
    }
    CHECK(X68SF_ActiveVoices(loud.sf) <= 128, "voice limit");
    float peak = 0;
    for (float x : loud.render(9600).l) { CHECK(std::isfinite(x), "not finite"); peak = std::max(peak, std::fabs(x)); }
    CHECK(peak <= 1, "clips at %.2f", peak);
}

static void notes() {
    Synth s(X68SF_MODE_GS);
    s.send({{0x90, 60, 100}, {0x80, 60, 0}});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 0, "note off");
    s.send({{0xB0, 64, 127}, {0x90, 60, 100}, {0x80, 60, 0}});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 1, "sustain pedal holds");
    s.send(Bytes{0xB0, 64, 0});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 0, "sustain pedal releases");
    s.send({{0x90, 60, 100}, {0x90, 60, 0}});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 0, "velocity 0 is note off");
    s.send({{0xC9, 0}, {0x99, 60, 100}, {0x91, 60, 100}, {0xB1, 123, 0}});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 1, "all notes off is per channel");
    X68SF_Reset(s.sf);
    CHECK(X68SF_ActiveVoices(s.sf) == 0 && rms(s.render(480).l) == 0, "reset silences");

    // The reverb outlasts the note, then stops.
    s.send({{0xB0, 91, 127}, {0x90, 60, 100}});
    s.render(4800);
    s.send(Bytes{0x80, 60, 0});
    s.render(4800);
    CHECK(X68SF_ActiveVoices(s.sf) == 0 && rms(s.render(2400).l) > 1e-5, "reverb tail");
    s.render(size_t(kRate) * 5);
    CHECK(rms(s.render(2400).l) == 0, "reverb ends");
}

static void slicing() {
    // Events are placed inside a buffer by splitting it, so any split must be seamless.
    Synth a(X68SF_MODE_GS), b(X68SF_MODE_GS);
    for (Synth *s : {&a, &b}) { s->send({{0xB0, 91, 0}, {0x90, 60, 100}}); s->render(4800); }
    auto whole = a.render(4800);
    double worst = 0;
    size_t at = 0;
    for (size_t n = 1; at < 4800; n = n % 97 + 5) {
        n = std::min(n, 4800 - at);
        auto part = b.render(n);
        for (size_t i = 0; i < n; i++) worst = std::max(worst, double(std::fabs(part.l[i] - whole.l[at + i])));
        at += n;
    }
    CHECK(worst < 1e-4, "split rendering differs by %g", worst);
}

static void files() {
    std::ifstream in(path, std::ios::binary);
    Bytes good((std::istreambuf_iterator<char>(in)), {});
    const std::string other = path + ".bad";
    auto write = [&](const Bytes &b) { std::ofstream(other, std::ios::binary).write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size())); };
    CHECK(X68SF_IsUsable(path.c_str()), "good file");
    CHECK(!X68SF_IsUsable("/nonexistent.sf2") && !X68SF_IsUsable("/tmp"), "missing file, folder");
    write({});
    CHECK(!X68SF_IsUsable(other.c_str()), "empty file");
    write(Bytes(good.begin(), good.end() - 100));
    CHECK(!X68SF_IsUsable(other.c_str()), "truncated file");
    // Changes every record of a table in the file.
    auto edit = [&](const char *tag, size_t record, void (*change)(uint8_t *)) {
        Bytes b = good;
        auto at = std::search(b.begin(), b.end(), tag, tag + 4);
        if (at == b.end()) { CHECK(false, "no %s", tag); return; }
        const size_t from = size_t(at - b.begin()) + 8, size = b[from - 4] | size_t(b[from - 3]) << 8;
        for (size_t i = 0; i + record <= size; i += record) change(&b[from + i]);
        write(b);
    };
    // Samples without a length: nothing can sound, so the file must not count as usable.
    edit("shdr", 46, [](uint8_t *p) { std::copy(p + 20, p + 24, p + 24); });
    CHECK(!X68SF_IsUsable(other.c_str()), "file without a playable region");
    // Tremolo far outside the SoundFont range (generator 13 instead of 54) in both directions.
    for (int sign : {0, 1}) {
        if (sign) edit("igen", 4, [](uint8_t *p) { if (p[0] == 54) { p[0] = 13; p[2] = 0xFF; p[3] = 0x7F; } });
        else edit("igen", 4, [](uint8_t *p) { if (p[0] == 54) { p[0] = 13; p[2] = 0; p[3] = 0x80; } });
        X68SoundFont *sf = X68SF_Open(other.c_str(), X68SF_MODE_GS, kRate);
        CHECK(sf, "tremolo file");
        if (!sf) continue;
        const uint8_t on[3] = {0x90, 36, 127}; // low, so that the short sample lasts
        X68SF_Send(sf, on, 3);
        std::vector<float> l(9600), r(9600);
        X68SF_Render(sf, l.data(), r.data(), l.size());
        bool finite = true;
        for (float x : l) finite = finite && std::isfinite(x);
        CHECK(finite, "tremolo %d: not finite", sign);
        X68SF_Close(sf);
    }
    // A preset that expands to 250000 regions stays silent; the others still play.
    if (X68SoundFont *sf = X68SF_Open((path + ".wide").c_str(), X68SF_MODE_GS, kRate)) {
        for (int program : {1, 0}) {
            const uint8_t pc[2] = {0xC0, uint8_t(program)}, on[3] = {0x90, 60, 100};
            X68SF_Send(sf, pc, 2);
            X68SF_Send(sf, on, 3);
            CHECK(X68SF_ActiveVoices(sf) == (program ? 0 : 1), "program %d: %d voices", program, X68SF_ActiveVoices(sf));
        }
        X68SF_Close(sf);
    } else CHECK(false, "wide file");
    // Damaged files must never read out of bounds (checked by the sanitizers).
    srand(1);
    const size_t tables = good.size() - 1600;
    int opened = 0;
    for (int i = 0; i < 1500; i++) {
        Bytes b = good;
        for (int k = 0; k < 1 + i % 6; k++) b[(i & 1 ? tables : 0) + size_t(rand()) % (i & 1 ? 1600 : 200)] = uint8_t(rand());
        write(b);
        X68SoundFont *sf = X68SF_Open(other.c_str(), i % 2, kRate);
        if (!sf) continue;
        opened++;
        for (int p : {0, 1, 48}) {
            const uint8_t pc[2] = {0xC1, uint8_t(p)}, on[3] = {0x91, 60, 100}, drum[3] = {0x99, 60, 100};
            X68SF_Send(sf, pc, 2);
            X68SF_Send(sf, on, 3);
            X68SF_Send(sf, drum, 3);
            float l[256], r[256];
            X68SF_Render(sf, l, r, 256);
            for (float x : l) if (!std::isfinite(x)) { CHECK(false, "damaged file %d: not finite", i); break; }
        }
        X68SF_Close(sf);
    }
    CHECK(opened > 300, "only %d damaged files opened", opened);
    // Random MIDI, malformed SysEx included.
    for (int mode : {X68SF_MODE_GS, X68SF_MODE_MT32}) {
        Synth s(mode);
        for (int i = 0; i < 40000; i++) {
            Bytes m(size_t(1 + rand() % 24));
            for (auto &x : m) x = uint8_t(rand() & 127);
            m[0] = uint8_t(0x80 | (rand() & 127));
            if (i % 3 == 0) {
                m = roland(mode ? 0x16 : 0x42, Bytes(m.begin() + 1, m.end()));
                if (m.size() > 8) m[5] = uint8_t(mode ? (i % 2 ? 3 : 0x10) : 0x40);
            }
            s.send(m);
            if (i % 50 == 0) for (float x : s.render(64).l) CHECK(std::isfinite(x) && std::fabs(x) <= 1, "random MIDI");
        }
    }
    remove(other.c_str());
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    path = argv[1];
    presets(); gsMessages(); bend(); mt32(); levels(); notes(); slicing(); files();
    if (failures) { printf("%d failures\n", failures); return 1; }
    puts("soundfont: all tests passed");
}

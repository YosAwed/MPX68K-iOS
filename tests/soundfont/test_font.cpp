// Optional check with a real SoundFont: every sound the MT-32 and GS front ends can ask
// for must be audible, and rendering must keep up. Writes a short demo if given a WAV path.
#include "../../X68000 Shared/SoundFont/SoundFontEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <sys/resource.h>

using Clock = std::chrono::steady_clock;
static double since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
static void send(X68SoundFont *sf, int a, int b, int c = 0) {
    const uint8_t m[3] = {uint8_t(a), uint8_t(b), uint8_t(c)};
    X68SF_Send(sf, m, (a & 0xE0) == 0xC0 ? 2 : 3);
}

static double slowest = 0;
static std::vector<float> render(X68SoundFont *sf, double seconds) {
    std::vector<float> out;
    float l[384], r[384];
    for (int n = int(seconds * 125); n > 0; n--) { // 8 ms buffers, as in the app
        auto t = Clock::now();
        X68SF_Render(sf, l, r, 384);
        slowest = std::max(slowest, since(t));
        for (int i = 0; i < 384; i++) { out.push_back(l[i]); out.push_back(r[i]); }
    }
    return out;
}
static float peak(const std::vector<float> &v) {
    float p = 0;
    for (float x : v) p = std::max(p, std::fabs(x));
    return p;
}

static std::vector<float> demo(int mode, const char *path) {
    X68SoundFont *sf = X68SF_Open(path, mode, 48000);
    const int base = mode == X68SF_MODE_MT32 ? 1 : 0; // first melodic channel
    const int programs[2][4] = {{0, 33, 48, 73}, {0, 66, 48, 72}}; // piano, bass, strings, flute
    for (int i = 0; i < 4; i++) send(sf, 0xC0 | (base + i), programs[mode][i]);
    std::vector<float> out;
    const int roots[4] = {48, 45, 41, 43}, third[4] = {4, 3, 4, 4};
    for (int bar = 0; bar < 4; bar++) {
        const int root = roots[bar];
        for (int step = 0; step < 8; step++) {
            const int chord[4] = {root + 12, root + 12 + third[bar], root + 19, root + 24};
            send(sf, 0x90 | base, chord[step % 4], 90);
            if (step % 2 == 0) send(sf, 0x90 | (base + 1), root - 12, 100);
            if (step == 0) for (int k = 0; k < 3; k++) send(sf, 0x90 | (base + 2), chord[k] + 12, 70);
            if (step % 4 == 0) send(sf, 0x90 | (base + 3), chord[(bar + step / 4) % 3] + 24, 90);
            send(sf, 0x99, 42, 70);
            if (step % 4 == 0) send(sf, 0x99, 36, 110);
            if (step % 4 == 2) send(sf, 0x99, 38, 100);
            auto part = render(sf, 0.25);
            out.insert(out.end(), part.begin(), part.end());
        }
        for (int c = 0; c < 4; c++) send(sf, 0xB0 | (base + c), 123, 0);
    }
    auto tail = render(sf, 2);
    out.insert(out.end(), tail.begin(), tail.end());
    X68SF_Close(sf);
    return out;
}

static void writeWAV(const char *path, const std::vector<float> &audio) {
    std::vector<int16_t> pcm;
    for (float x : audio) pcm.push_back(int16_t(std::lround(x * 32767)));
    const uint32_t bytes = uint32_t(pcm.size() * 2);
    uint8_t h[44] = {};
    auto put = [&](int at, uint32_t v, int n) { for (int i = 0; i < n; i++) h[at + i] = uint8_t(v >> 8 * i); };
    memcpy(h, "RIFF", 4); put(4, bytes + 36, 4); memcpy(h + 8, "WAVEfmt ", 8);
    put(16, 16, 4); put(20, 1, 2); put(22, 2, 2); put(24, 48000, 4); put(28, 48000 * 4, 4); put(32, 4, 2); put(34, 16, 2);
    memcpy(h + 36, "data", 4); put(40, bytes, 4);
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<char *>(h), 44);
    f.write(reinterpret_cast<char *>(pcm.data()), bytes);
}

int main(int argc, char **argv) {
    if (argc < 2) { puts("usage: test_font file.sf2 [demo.wav]"); return 2; }
    int silent = 0;
    auto t = Clock::now();
    X68SoundFont *gs = X68SF_Open(argv[1], X68SF_MODE_GS, 48000), *mt = X68SF_Open(argv[1], X68SF_MODE_MT32, 48000);
    if (!gs || !mt) { puts("not a usable SoundFont"); return 1; }
    printf("opened twice in %.1f ms\n", since(t));
    double slowestChange = 0;
    for (int mode = 0; mode < 2; mode++) {
        X68SoundFont *sf = mode ? mt : gs;
        const int channel = mode;
        for (int p = 0; p < 128; p++) {
            t = Clock::now();
            send(sf, 0xC0 | channel, p);
            slowestChange = std::max(slowestChange, since(t));
            send(sf, 0x90 | channel, 60, 100);
            float level = peak(render(sf, 0.4));
            send(sf, 0xB0 | channel, 120, 0);
            render(sf, 0.1);
            int bank = 0, program = 0;
            X68SF_GetPartPreset(sf, 0, &bank, &program);
            if (level < 0.003f) { silent++; printf("%s program %d (%d/%d): peak %.4f\n", mode ? "MT-32" : "GS", p, bank, program, level); }
        }
        for (int key = 35; key <= 75; key++) {
            X68SF_Reset(sf); // An earlier drum must not hide a silent one.
            send(sf, 0x99, key, 100);
            if (peak(render(sf, 0.3)) < 0.003f) { silent++; printf("%s drum %d is silent\n", mode ? "MT-32" : "GS", key); }
        }
    }
    X68SF_Close(gs);
    X68SF_Close(mt);
    printf("slowest program change %.1f ms, slowest 8 ms buffer %.2f ms\n", slowestChange, slowest);

    slowest = 0;
    t = Clock::now();
    auto song = demo(X68SF_MODE_GS, argv[1]), other = demo(X68SF_MODE_MT32, argv[1]);
    song.insert(song.end(), other.begin(), other.end());
    printf("demo: %.1f s of audio in %.0f ms, slowest buffer %.2f ms, peak %.2f\n",
           song.size() / 96000.0, since(t), slowest, peak(song));
    rusage u;
    getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
    printf("peak resident size %.0f MB (mostly file pages, which the system can drop)\n", u.ru_maxrss / 1048576.0);
#endif
    if (argc > 2) writeWAV(argv[2], song);
    printf("%d silent sounds\n", silent);
    return silent ? 1 : 0;
}

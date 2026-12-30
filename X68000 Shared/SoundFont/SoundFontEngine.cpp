// SoundFont 2.01 synthesizer with a GS / MT-32 MIDI front end. See SoundFontEngine.h.
//
// The file is memory mapped, so a 200 MB SoundFont costs only the pages of the samples
// that are played. Everything read from it is bounds-checked: users can supply any file.

#include "SoundFontEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxVoices = 128;
constexpr int kBlock = 32; // control rate, in frames
constexpr float kSilenceCB = 960;

template <typename T> T clamp(T x, T lo, T hi) { return x < lo ? lo : x > hi ? hi : x; } // std::clamp is C++17

uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// Generator numbers (SoundFont 2.01, section 8.1.2).
enum Gen {
    gStart = 0, gEnd = 1, gLoopStart = 2, gLoopEnd = 3, gStartCoarse = 4, gModLfoPitch = 5, gVibLfoPitch = 6,
    gModEnvPitch = 7, gFilterFc = 8, gFilterQ = 9, gModLfoFc = 10, gModEnvFc = 11, gEndCoarse = 12,
    gModLfoVolume = 13, gReverbSend = 16, gPan = 17, gModLfoDelay = 21, gModLfoFreq = 22, gVibLfoDelay = 23,
    gVibLfoFreq = 24, gModDelay = 25, gModAttack = 26, gModHold = 27, gModDecay = 28, gModSustain = 29,
    gModRelease = 30, gKeyModHold = 31, gKeyModDecay = 32, gVolDelay = 33, gVolAttack = 34, gVolHold = 35,
    gVolDecay = 36, gVolSustain = 37, gVolRelease = 38, gKeyVolHold = 39, gKeyVolDecay = 40, gInstrument = 41,
    gKeyRange = 43, gVelRange = 44, gLoopStartCoarse = 45, gKeynum = 46, gVelocity = 47, gAttenuation = 48,
    gLoopEndCoarse = 50, gCoarseTune = 51, gFineTune = 52, gSampleID = 53, gSampleModes = 54, gScaleTuning = 56,
    gExclusiveClass = 57, gRootKey = 58, gCount = 61
};

bool instrumentOnly(int g) {
    switch (g) {
    case gStart: case gEnd: case gLoopStart: case gLoopEnd: case gStartCoarse: case gEndCoarse:
    case gLoopStartCoarse: case gKeynum: case gVelocity: case gLoopEndCoarse: case gSampleModes:
    case gExclusiveClass: case gRootKey: return true;
    default: return false;
    }
}

struct Generators {
    int v[gCount] = {};
    static Generators defaults() {
        Generators g;
        g.v[gFilterFc] = 13500;
        for (int i : {gModLfoDelay, gVibLfoDelay, gModDelay, gModAttack, gModHold, gModDecay, gModRelease,
                      gVolDelay, gVolAttack, gVolHold, gVolDecay, gVolRelease}) g.v[i] = -12000;
        g.v[gKeynum] = g.v[gVelocity] = g.v[gRootKey] = -1;
        g.v[gScaleTuning] = 100;
        return g;
    }
};

struct Modulator {
    uint16_t src, dst, amountSrc, transform;
    int amount;
    bool sameAs(const Modulator &o) const {
        return src == o.src && dst == o.dst && amountSrc == o.amountSrc && transform == o.transform;
    }
};

struct Range {
    int lo = 0, hi = 127;
    bool contains(int x) const { return x >= lo && x <= hi; }
};

struct Region {
    Range key, velocity;
    Generators gen;
    std::vector<Modulator> mods;
    uint32_t start, end, loopStart, loopEnd; // sample indices; end exclusive
    double sampleRate;
    int rootKey, correction;
};

struct Preset {
    int bank, program;
    uint32_t bag, bagEnd;
};

// MARK: - File

// A preset multiplies its zones by its instruments' zones, so a tiny damaged file could
// ask for gigabytes. MuseScore_General reads up to 630 zones for a preset, has 10673
// regions in all, and up to 12 modulators in a region.
constexpr size_t kMaxPresetZones = 4096, kMaxFileRegions = 32768, kMaxZoneModulators = 32;

class File {
public:
    std::vector<Preset> presets;

    static std::unique_ptr<File> open(const char *path) {
        std::unique_ptr<File> f(new File);
        return f->map(path) && f->parse() && f->playable() ? std::move(f) : nullptr;
    }
    ~File() { if (data) munmap(const_cast<uint8_t *>(data), size); }

    int find(int bank, int program) const {
        for (size_t i = 0; i < presets.size(); i++)
            if (presets[i].bank == bank && presets[i].program == program) return int(i);
        return -1;
    }

    int16_t sample(uint32_t i) const { return int16_t(le16(smpl.p + size_t(i) * 2)); }

    /// The preset's zones combined with its instruments' zones, built on first use. Empty
    /// (silent) if that goes over the limits.
    const std::vector<Region> &regions(int preset) {
        auto found = cache.find(preset);
        if (found != cache.end()) return found->second;
        std::vector<Region> &out = cache[preset];
        size_t budget = kMaxPresetZones;
        if (!build(presets[size_t(preset)], out, budget) || cachedRegions + out.size() > kMaxFileRegions)
            std::vector<Region>().swap(out);
        cachedRegions += out.size();
        // Start reading the samples now rather than when the audio needs them.
        const size_t page = size_t(sysconf(_SC_PAGESIZE));
        for (const Region &r : out) {
            size_t from = size_t(smpl.p - data) + size_t(r.start) * 2;
            size_t to = size_t(smpl.p - data) + size_t(r.end) * 2;
            from -= from % page;
            madvise(const_cast<uint8_t *>(data) + from, to - from, MADV_WILLNEED);
        }
        return out;
    }

private:
    struct Table { const uint8_t *p = nullptr; uint32_t count = 0; }; // records, or samples for smpl
    const uint8_t *data = nullptr;
    size_t size = 0;
    Table smpl, phdr, pbag, pmod, pgen, inst, ibag, imod, igen, shdr;
    std::map<int, std::vector<Region>> cache;
    size_t cachedRegions = 0;

    File() = default;

    bool map(const char *path) {
        int fd = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat st;
        bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 12;
        if (ok) {
            size = size_t(st.st_size);
            void *p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
            ok = p != MAP_FAILED;
            if (ok) data = static_cast<const uint8_t *>(p);
        }
        close(fd);
        return ok;
    }

    template <typename F> static bool chunks(const uint8_t *p, size_t n, F visit) {
        while (n >= 8) {
            size_t length = le32(p + 4);
            if (length > n - 8) return false;
            if (!visit(p, p + 8, length)) return false;
            size_t step = 8 + length + (length & 1);
            if (step >= n) return true;
            p += step;
            n -= step;
        }
        return true;
    }

    bool parse() {
        if (memcmp(data, "RIFF", 4) || memcmp(data + 8, "sfbk", 4)) return false;
        size_t body = le32(data + 4);
        if (body < 4 || body > size - 8) return false; // truncated
        int version = 0;
        const struct { const char *id; Table *table; uint32_t record; } tables[] = {
            {"phdr", &phdr, 38}, {"pbag", &pbag, 4}, {"pmod", &pmod, 10}, {"pgen", &pgen, 4}, {"inst", &inst, 22},
            {"ibag", &ibag, 4}, {"imod", &imod, 10}, {"igen", &igen, 4}, {"shdr", &shdr, 46}, {"smpl", &smpl, 2},
        };
        bool ok = chunks(data + 12, body - 4, [&](const uint8_t *id, const uint8_t *p, size_t n) {
            if (memcmp(id, "LIST", 4) || n < 4) return true;
            return chunks(p + 4, n - 4, [&](const uint8_t *sub, const uint8_t *q, size_t m) {
                if (!memcmp(sub, "ifil", 4) && m >= 4) version = le16(q);
                for (auto &t : tables)
                    if (!memcmp(sub, t.id, 4)) *t.table = {q, uint32_t(m / t.record)};
                return true;
            });
        });
        // SF3 (version 3) holds Ogg Vorbis samples, which this engine doesn't decode.
        if (!ok || version != 2 || !smpl.count || phdr.count < 2 || pbag.count < 2 || pgen.count < 1 ||
            inst.count < 2 || ibag.count < 2 || igen.count < 1 || shdr.count < 2) return false;
        for (uint32_t i = 0; i + 1 < phdr.count; i++) {
            const uint8_t *p = phdr.p + i * 38;
            Preset x{le16(p + 22), le16(p + 20), le16(p + 24), le16(p + 38 + 24)};
            if (x.bag < x.bagEnd && x.bagEnd < pbag.count) presets.push_back(x);
        }
        return !presets.empty();
    }

    /// Whether any preset can sound. A file without one must not hide a working SoundFont.
    bool playable() {
        size_t total = kMaxFileRegions;
        for (const Preset &p : presets) {
            std::vector<Region> out;
            const size_t limit = std::min(total, kMaxPresetZones);
            size_t budget = limit;
            if (build(p, out, budget) && !out.empty()) return true;
            total -= limit - budget;
            if (!total) return false;
        }
        return false;
    }

    struct Zone {
        Range key, velocity;
        Generators set;            // values of the generators in `present`
        uint64_t present = 0;
        std::vector<Modulator> mods;
        int target = -1;           // instrument or sample; -1: global zone
        bool valid = true;
    };

    static void merge(std::vector<Modulator> &into, const std::vector<Modulator> &from, bool add) {
        for (const Modulator &m : from) {
            auto same = std::find_if(into.begin(), into.end(), [&](const Modulator &o) { return o.sameAs(m); });
            if (same == into.end()) into.push_back(m);
            else same->amount = add ? same->amount + m.amount : m.amount;
        }
    }

    static Zone zone(const Table &bags, const Table &gens, const Table &mods, uint32_t index, int targetGen,
                     const Zone *global) {
        Zone z;
        if (global) { z = *global; z.target = -1; }
        uint32_t g = le16(bags.p + index * 4), gEndIndex = le16(bags.p + index * 4 + 4);
        uint32_t m = le16(bags.p + index * 4 + 2), mEnd = le16(bags.p + index * 4 + 6);
        if (gEndIndex > gens.count || g > gEndIndex) { z.valid = false; return z; }
        for (; g < gEndIndex; g++) {
            const uint8_t *p = gens.p + g * 4;
            int op = le16(p);
            if (op == gKeyRange || op == gVelRange) {
                (op == gKeyRange ? z.key : z.velocity) = Range{p[2], p[3]};
            } else if (op == targetGen) {
                z.target = le16(p + 2);
                break; // Anything after it is ignored.
            } else if (op < gCount) {
                z.set.v[op] = int16_t(le16(p + 2));
                z.present |= uint64_t(1) << op;
            }
        }
        std::vector<Modulator> own;
        if (mEnd <= mods.count)
            for (; m < mEnd && own.size() < kMaxZoneModulators; m++) {
                const uint8_t *p = mods.p + m * 10;
                own.push_back({le16(p), le16(p + 2), le16(p + 6), le16(p + 8), int16_t(le16(p + 4))});
            }
        merge(z.mods, own, false);
        return z;
    }

    static std::vector<Zone> zones(const Table &bags, const Table &gens, const Table &mods,
                                   uint32_t from, uint32_t to, int targetGen) {
        std::vector<Zone> out;
        Zone global;
        bool hasGlobal = false;
        for (uint32_t i = from; i < to; i++) {
            Zone z = zone(bags, gens, mods, i, targetGen, hasGlobal ? &global : nullptr);
            if (!z.valid) continue;
            if (z.target >= 0) out.push_back(std::move(z));
            else if (i == from) { global = std::move(z); hasGlobal = true; }
        }
        return out;
    }

    /// False once it has read more zones than `budget`, which it counts down.
    bool build(const Preset &preset, std::vector<Region> &out, size_t &budget) {
        auto spend = [&](size_t zones) {
            const bool ok = zones <= budget;
            budget = ok ? budget - zones : 0;
            return ok;
        };
        if (!spend(preset.bagEnd - preset.bag)) return false;
        for (const Zone &pz : zones(pbag, pgen, pmod, preset.bag, preset.bagEnd, gInstrument)) {
            if (uint32_t(pz.target) + 1 >= inst.count) continue;
            uint32_t bag = le16(inst.p + pz.target * 22 + 20), bagEnd = le16(inst.p + pz.target * 22 + 42);
            if (bag >= bagEnd || bagEnd >= ibag.count) continue;
            if (!spend(bagEnd - bag)) return false;
            for (const Zone &iz : zones(ibag, igen, imod, bag, bagEnd, gSampleID)) {
                Region r;
                r.key = {std::max(pz.key.lo, iz.key.lo), std::min(pz.key.hi, iz.key.hi)};
                r.velocity = {std::max(pz.velocity.lo, iz.velocity.lo), std::min(pz.velocity.hi, iz.velocity.hi)};
                if (r.key.lo > r.key.hi || r.velocity.lo > r.velocity.hi) continue;
                r.gen = Generators::defaults();
                for (int g = 0; g < gCount; g++) {
                    if (iz.present >> g & 1) r.gen.v[g] = iz.set.v[g];
                    if ((pz.present >> g & 1) && !instrumentOnly(g)) r.gen.v[g] += pz.set.v[g];
                }
                // Default: velocity to attenuation (negative unipolar concave).
                r.mods.push_back({0x0502, gAttenuation, 0, 0, 960});
                merge(r.mods, iz.mods, false);
                merge(r.mods, pz.mods, true);
                if (locate(uint32_t(iz.target), r)) out.push_back(std::move(r));
            }
        }
        return true;
    }

    bool locate(uint32_t id, Region &r) const {
        if (id + 1 >= shdr.count) return false;
        const uint8_t *s = shdr.p + id * 46;
        if (le16(s + 44) & 0x8000) return false; // in a sound card's ROM
        const int *g = r.gen.v;
        int64_t start = int64_t(le32(s + 20)) + g[gStart] + g[gStartCoarse] * 32768LL;
        int64_t end = int64_t(le32(s + 24)) + g[gEnd] + g[gEndCoarse] * 32768LL;
        int64_t loopStart = int64_t(le32(s + 28)) + g[gLoopStart] + g[gLoopStartCoarse] * 32768LL;
        int64_t loopEnd = int64_t(le32(s + 32)) + g[gLoopEnd] + g[gLoopEndCoarse] * 32768LL;
        end = std::min<int64_t>(end, smpl.count);
        if (start < 0 || start >= end) return false;
        r.start = uint32_t(start);
        r.end = uint32_t(end);
        // A loop the interpolator can't use plays as a one-shot sample.
        bool loops = loopStart >= start && loopEnd <= end && loopEnd - loopStart >= 4;
        r.loopStart = loops ? uint32_t(loopStart) : 0;
        r.loopEnd = loops ? uint32_t(loopEnd) : 0;
        r.sampleRate = le32(s + 36);
        if (r.sampleRate < 400 || r.sampleRate > 192000) r.sampleRate = 44100;
        int root = g[gRootKey] >= 0 && g[gRootKey] <= 127 ? g[gRootKey] : s[40];
        r.rootKey = root <= 127 ? root : 60;
        r.correction = int8_t(s[41]);
        return true;
    }
};

// MARK: - Voice

double seconds(int timecents) { return timecents <= -12000 ? 0 : std::pow(2.0, std::min(timecents, 8000) / 1200.0); }
double lfoStep(int cents, double rate) { return 8.176 * std::pow(2.0, clamp(cents, -16000, 4500) / 1200.0) / rate; }
float gainFromCB(double cb) { return float(std::pow(10.0, -cb / 200.0)); }

/// Modulator source value at note-on (section 8.2). Controllers count as at rest.
double sourceValue(uint16_t src, int key, int velocity, const uint8_t *cc) {
    int index = src & 0x7F;
    double x; // 0...1
    if (src & 0x80) x = cc[index] / 127.0;
    else if (index == 0) return 1;
    else if (index == 2) x = velocity / 127.0;
    else if (index == 3) x = key / 127.0;
    else x = 0;
    if (src & 0x100) x = 1 - x;
    auto concave = [](double u) { return u >= 1 ? 1.0 : std::min(1.0, -400.0 / 960 * std::log10(1 - u)); };
    auto curve = [&](double u) {
        switch (src >> 10) {
        case 1: return concave(u);
        case 2: return 1 - concave(1 - u);
        case 3: return u >= 0.5 ? 1.0 : 0.0;
        default: return u;
        }
    };
    if (!(src & 0x200)) return curve(x);
    double b = 2 * x - 1;
    return b < 0 ? -curve(-b) : curve(b);
}

/// Delay, attack, hold, decay, sustain, release. The volume envelope runs in centibels
/// after its attack, the modulation envelope linearly.
struct Envelope {
    enum Stage { Delay, Attack, Hold, Decay, Sustain, Release, Done } stage = Delay;
    bool decibels = false;
    double left = 0;                 // frames left in Delay / Hold
    double attack = 0, hold = 0;     // frames
    double decayStep = 0, releaseStep = 0;
    double level = 0;                // Attack: 0...1. Then: cB down, or 1...0.
    double sustain = 0;

    void start(const int *g, int base, bool db, int key, double rate) {
        decibels = db;
        const int *t = g + base;     // delay, attack, hold, decay, sustain, release, key-hold, key-decay
        left = seconds(t[0]) * rate;
        attack = seconds(t[1]) * rate;
        hold = seconds(t[2] + (60 - key) * t[6]) * rate;
        double decay = std::max(1.0, seconds(t[3] + (60 - key) * t[7]) * rate);
        double release = std::max(rate * 0.005, seconds(t[5]) * rate);
        double full = db ? 1000 : 1;
        decayStep = full / decay;
        releaseStep = full / release;
        sustain = db ? clamp(t[4], 0, 1440) : 1 - clamp(t[4], 0, 1000) / 1000.0;
    }

    double value() const { return stage == Delay ? 0 : level; }
    float gain() const {
        if (stage == Delay || stage == Done) return 0;
        return stage == Attack ? float(level) : gainFromCB(level);
    }

    void release() {
        if (stage >= Release) return;
        if (decibels && stage <= Attack) {
            double g = stage == Attack ? level : 0;
            level = g > 1e-5 ? -200 * std::log10(g) : 1000;
        } else if (stage == Delay) {
            level = 0;
        }
        stage = Release;
    }
    void kill(double rate) {
        release();
        releaseStep = (decibels ? 1000 : 1) / (rate * 0.005);
    }

    void advance(double n) {
        while (n > 0) {
            switch (stage) {
            case Delay:
                if (left > n) { left -= n; return; }
                n -= left;
                stage = Attack;
                level = 0;
                break;
            case Attack: {
                double need = (1 - level) * attack;
                if (need > n) { level += n / attack; return; }
                n -= need;
                stage = Hold;
                left = hold;
                level = decibels ? 0 : 1;
                break;
            }
            case Hold:
                if (left > n) { left -= n; return; }
                n -= left;
                stage = Decay;
                break;
            case Decay:
                level += decibels ? decayStep * n : -decayStep * n;
                if (decibels ? level < sustain : level > sustain) return;
                level = sustain;
                stage = decibels && level >= kSilenceCB ? Done : Sustain;
                return;
            case Sustain: return;
            case Release:
                level += decibels ? releaseStep * n : -releaseStep * n;
                if (decibels ? level >= kSilenceCB : level <= 0) { stage = Done; level = decibels ? 1000 : 0; }
                return;
            case Done: return;
            }
        }
    }
};

struct Lfo {
    double phase = 0, step = 0, delay = 0;
    double value() const { // triangle from 0
        double p = phase;
        return p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4;
    }
    void advance(double n) {
        if (delay >= n) { delay -= n; return; }
        phase += (n - delay) * step;
        delay = 0;
        phase -= std::floor(phase);
    }
};

struct Voice {
    bool active = false, released = false, sustained = false;
    int part = 0, key = 0;           // key as received, before any transposition
    uint64_t age = 0;
    const Region *region = nullptr;
    Generators gen;
    double position = 0;
    double basePitch = 0;            // cents relative to the sample's own rate
    double attenuation = 0;          // cB
    Envelope volume, modulation;
    Lfo modLfo, vibLfo;
    bool filtering = false;
    double lastFc = -1;
    float b0 = 1, b1 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float left = 0, right = 0, send = 0;
    bool fresh = true;
};

// MARK: - Reverb

/// Eight damped combs and four all-passes a side (the classic Schroeder-Moorer layout).
class Reverb {
public:
    explicit Reverb(double rate) {
        const int combs[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, passes[4] = {556, 441, 341, 225};
        for (int side = 0; side < 2; side++) {
            for (int i = 0; i < 8; i++) comb[side][i].buffer.resize(size_t((combs[i] + side * 23) * rate / 44100));
            for (int i = 0; i < 4; i++) pass[side][i].buffer.resize(size_t((passes[i] + side * 23) * rate / 44100));
        }
    }
    void clear() {
        for (auto &side : comb) for (auto &c : side) { std::fill(c.buffer.begin(), c.buffer.end(), 0.f); c.low = 0; }
        for (auto &side : pass) for (auto &c : side) std::fill(c.buffer.begin(), c.buffer.end(), 0.f);
    }
    float process(int side, float in) {
        float out = 0;
        for (Line &c : comb[side]) {
            float y = c.buffer[c.at];
            c.low = y * 0.7f + c.low * 0.3f + 1e-20f;
            c.buffer[c.at] = in + c.low * 0.82f;
            c.next();
            out += y;
        }
        for (Line &c : pass[side]) {
            float y = c.buffer[c.at];
            c.buffer[c.at] = out + y * 0.5f;
            out = y - out;
            c.next();
        }
        return out;
    }
private:
    struct Line {
        std::vector<float> buffer;
        size_t at = 0;
        float low = 0;
        void next() { if (++at == buffer.size()) at = 0; }
    };
    Line comb[2][8], pass[2][4];
};

// MARK: - MT-32 tables

/// General MIDI programs closest to the MT-32's 128 preset timbres.
const uint8_t kMT32Programs[128] = {
    0, 1, 0, 4, 4, 5, 4, 3,            // AcouPiano1-3 ElecPiano1-4 Honkytonk
    16, 17, 18, 16, 19, 19, 20, 21,    // ElecOrg1-4 PipeOrg1-3 Accordion
    6, 6, 6, 7, 7, 7, 8, 8,            // Harpsi1-3 Clavi1-3 Celesta1-2
    62, 63, 62, 63, 38, 39, 38, 39,    // SynBrass1-4 SynBass1-4
    88, 89, 52, 92, 97, 99, 14, 54,    // Fantasy HarmoPan Chorale Glasses Soundtrack Atmosphere WarmBell FunnyVox
    98, 96, 68, 95, 81, 87, 112, 80,   // EchoBell IceRain Oboe2001 EchoPan DoctorSolo Schooldaze BellSinger SquareWave
    48, 49, 48, 45, 40, 40, 42, 42,    // StrSect1-3 Pizzicato Violin1-2 Cello1-2
    43, 46, 46, 24, 25, 28, 27, 104,   // Contrabass Harp1-2 Guitar1-2 EleGtr1-2 Sitar
    32, 32, 33, 34, 36, 37, 35, 35,    // AcouBass1-2 ElecBass1-2 SlapBass1-2 Fretless1-2
    73, 73, 72, 72, 74, 75, 64, 65,    // Flute1-2 Piccolo1-2 Recorder PanPipes Sax1-2
    66, 67, 71, 71, 68, 69, 70, 22,    // Sax3-4 Clarinet1-2 Oboe EnglHorn Bassoon Harmonica
    56, 59, 57, 57, 60, 60, 58, 61,    // Trumpet1-2 Trombone1-2 FrHorn1-2 Tuba BrsSect1
    61, 11, 11, 12, 112, 9, 14, 13,    // BrsSect2 Vibe1-2 SynMallet Windbell Glock TubeBell Xylophone
    12, 107, 111, 77, 78, 78, 76, 121, // Marimba Koto Sho Shakuhachi Whistle1-2 BottleBlow BreathPipe
    47, 117, 118, 118, 118, 116, 115, 119, // Timpani MelodicTom DeepSnare ElecPerc1-2 Taiko TaikoRim Cymbal
    115, 112, 55, 124, 123, 96, 98, 121,   // Castanets Triangle OrcheHit Telephone BirdTweet OneNoteJam WaterBells JungleTune
};
const uint8_t kMT32Defaults[8] = {68, 48, 95, 78, 41, 3, 110, 122};
constexpr int kMT32Rhythm = 8;

} // namespace

// MARK: - Synthesizer

struct X68SoundFont {
    X68SoundFont(std::unique_ptr<File> f, int m, double r) : file(std::move(f)), mode(m), rate(r), reverb(r) { reset(); }

    std::unique_ptr<File> file;
    const int mode;
    const double rate;

    struct Part {
        int rx = 16;                 // MIDI channel; 16: off
        bool drums = false;
        int bankMSB = 0, program = 0;
        int preset = -1;
        int transpose = 0;
        int bend = 0;                // -8192...8191
        double bendRange = 2, tune = 0; // semitones, cents
        int rpn = 0x3FFF;
        bool nrpn = false;
        uint8_t cc[128] = {};
    };
    Part parts[X68SF_PART_COUNT];
    Voice voices[kMaxVoices];
    uint64_t clock = 0;
    double master = 1;
    Reverb reverb;
    int reverbTail = 0;              // frames the reverb still sounds without input
    // MT-32 memory: patch temporary area (9 x 16 bytes) and patch memory (128 x 8).
    uint8_t patchTemp[9 * 16];
    uint8_t patches[128 * 8];

    void reset() {
        for (Voice &v : voices) v.active = false;
        reverb.clear();
        reverbTail = 0;
        master = 1;
        for (int i = 0; i < 128; i++) {
            const uint8_t patch[8] = {uint8_t(i / 64), uint8_t(i % 64), 24, 50, 12, 0, 1, 0};
            memcpy(patches + i * 8, patch, 8);
        }
        memset(patchTemp, 0, sizeof patchTemp);
        for (int p = 0; p < X68SF_PART_COUNT; p++) {
            Part &x = parts[p] = Part();
            if (mode == X68SF_MODE_MT32) {
                x.rx = p <= kMT32Rhythm ? p + 1 : 16;
                x.drums = p == kMT32Rhythm;
            } else {
                x.rx = p;
                x.drums = p == 9;
            }
            x.cc[7] = 100;
            x.cc[10] = 64;
            x.cc[91] = 40;
            resetControllers(x);
            if (mode == X68SF_MODE_MT32 && p < 8) mt32Program(p, kMT32Defaults[p]);
            else selectPreset(x);
        }
    }

    static void resetControllers(Part &x) {
        x.cc[1] = 0;
        x.cc[11] = 127;
        x.cc[64] = 0;
        x.bend = 0;
        x.rpn = 0x3FFF;
        x.nrpn = false;
    }

    // MARK: Presets

    /// The part's bank and program, or the closest preset the SoundFont has: a silent
    /// part would be worse than a similar sound.
    void selectPreset(Part &x) {
        auto pick = [&](std::initializer_list<std::pair<int, int>> wanted) {
            for (auto w : wanted) {
                int i = file->find(w.first, w.second);
                if (i >= 0) return i;
            }
            return -1;
        };
        int program = x.program;
        if (x.drums) {
            // 127 is the SC-55's CM-64/32L kit.
            x.preset = pick({{128, program == 127 ? 0 : program}, {128, program & ~7}, {128, 0}});
        } else {
            int bank = x.bankMSB;
            if (bank == 127) { // the SC-55's MT-32 variation bank
                bank = 0;
                program = kMT32Programs[program];
            }
            // GS falls back from a missing sub-variation to the multiple of 8 below it.
            // Go there directly: the banks between hold unrelated sounds in some
            // SoundFonts (MuseScore_General: single-note dynamics).
            if (bank > 8) bank &= ~7;
            x.preset = pick({{bank, program}, {bank & ~7, program}, {0, program}, {0, program & ~7}, {0, 0}});
        }
        if (x.preset >= 0) file->regions(x.preset);
    }

    void mt32Program(int p, int program) {
        memcpy(patchTemp + p * 16, patches + program * 8, 8);
        parts[p].program = program;
        mt32Patch(p);
    }

    /// Applies the patch in the part's temporary area.
    void mt32Patch(int p) {
        const uint8_t *t = patchTemp + p * 16;
        Part &x = parts[p];
        int timbre = -1;
        if (t[0] < 2) timbre = t[0] * 64 + (t[1] & 63);
        // Timbres the game defines itself (group 2) can't be reproduced: use the preset
        // that this program number has on an unmodified MT-32.
        else timbre = x.program;
        int program = x.program;
        x.program = kMT32Programs[timbre & 127];
        selectPreset(x);
        x.program = program;
        x.transpose = clamp(int(t[2]), 0, 48) - 24;
        x.tune = clamp(int(t[3]), 0, 100) - 50;
        x.bendRange = std::min<int>(t[4], 24);
    }

    // MARK: MIDI

    void send(const uint8_t *m, size_t n) {
        if (!n) return;
        if (m[0] == 0xF0) { sysEx(m, n); return; }
        if (m[0] < 0x80 || m[0] >= 0xF0) return;
        const bool one = (m[0] & 0xF0) == 0xC0 || (m[0] & 0xF0) == 0xD0;
        if (n < (one ? 2u : 3u)) return;
        const int a = m[1] & 127, b = one ? 0 : m[2] & 127;
        for (int p = 0; p < X68SF_PART_COUNT; p++) {
            if (parts[p].rx != (m[0] & 15)) continue;
            switch (m[0] & 0xF0) {
            case 0x80: noteOff(p, a); break;
            case 0x90: b ? noteOn(p, a, b) : noteOff(p, a); break;
            case 0xB0: control(p, a, b); break;
            case 0xC0: program(p, a); break;
            case 0xE0: parts[p].bend = (b << 7 | a) - 8192; break;
            default: break; // Pressure does nothing on these modules by default.
            }
        }
    }

    void program(int p, int value) {
        if (mode == X68SF_MODE_MT32) {
            if (p < 8) mt32Program(p, value);
        } else {
            parts[p].program = value;
            selectPreset(parts[p]);
        }
    }

    void control(int p, int cc, int value) {
        Part &x = parts[p];
        const bool mt32 = mode == X68SF_MODE_MT32;
        switch (cc) {
        case 0: if (!mt32) x.bankMSB = value; return;
        case 6:
            if (x.nrpn) return;
            if (x.rpn == 0) x.bendRange = std::min(value, 24);
            else if (x.rpn == 1 && !mt32) x.tune = (value - 64) * 100 / 64.0;
            else if (x.rpn == 2 && !mt32) x.transpose = clamp(value - 64, -24, 24);
            return;
        case 10: x.cc[10] = uint8_t(mt32 ? 127 - value : value); return; // The MT-32 pans the other way.
        case 1: case 7: case 11: x.cc[cc] = uint8_t(value); return;
        case 91: if (!mt32) x.cc[91] = uint8_t(value); return;
        case 64:
            x.cc[64] = uint8_t(value);
            if (value < 64) releaseSustained(p);
            return;
        case 98: case 99: x.nrpn = true; return;
        case 100: x.nrpn = false; x.rpn = (x.rpn & 0x3F80) | value; return;
        case 101: x.nrpn = false; x.rpn = (x.rpn & 0x7F) | value << 7; return;
        case 120: for (Voice &v : voices) if (v.active && v.part == p) stop(v); return;
        case 121:
            resetControllers(x);
            releaseSustained(p);
            return;
        case 123: case 124: case 125: case 126: case 127:
            for (Voice &v : voices) if (v.active && v.part == p) noteOff(v);
            return;
        default: return;
        }
    }

    static int gsPart(int block) { return block == 0 ? 9 : block < 10 ? block - 1 : block; }

    void sysEx(const uint8_t *m, size_t n) {
        if (m[n - 1] != 0xF7) return;
        if (n >= 6 && m[1] == 0x7E && m[3] == 0x09) { // GM system on / off
            if (mode == X68SF_MODE_GS) reset();
            return;
        }
        if (n == 8 && m[1] == 0x7F && m[3] == 0x04 && m[4] == 0x01) { // master volume
            if (mode == X68SF_MODE_GS) master = std::pow(m[6] / 127.0, 2);
            return;
        }
        // Roland DT1: F0 41 dev model 12 address(3) data... checksum F7
        if (n < 11 || m[1] != 0x41 || m[4] != 0x12) return;
        int sum = 0;
        for (size_t i = 5; i < n - 1; i++) sum += m[i];
        if (sum & 127) return;
        const int address = (m[5] & 127) << 14 | (m[6] & 127) << 7 | (m[7] & 127);
        const uint8_t *data = m + 8;
        const int count = int(n - 10);
        if (mode == X68SF_MODE_GS && m[3] == 0x42) gsWrite(address, data, count);
        if (mode == X68SF_MODE_MT32 && m[3] == 0x16 && m[2] == 0x10) mt32Write(address, data, count);
    }

    void gsWrite(int address, const uint8_t *data, int count) {
        constexpr int common = 0x40 << 14, partBase = common | 0x10 << 7;
        if (address == (common | 0x7F) || address == 0x7F) { reset(); return; } // GS reset, system mode set
        for (int i = 0; i < count; i++) {
            const int at = address + i, value = data[i] & 127;
            if (at == (common | 4)) master = std::pow(value / 127.0, 2);
            if (at < partBase || at >= partBase + 16 * 128) continue;
            const int p = gsPart((at - partBase) >> 7);
            Part &x = parts[p];
            switch (at & 127) {
            case 0x00: x.bankMSB = value; break;
            case 0x01: x.program = value; selectPreset(x); break;
            case 0x02: x.rx = std::min(value, 16); break;
            case 0x15: x.drums = value != 0; x.program = 0; selectPreset(x); break;
            case 0x16: x.transpose = clamp(value - 64, -24, 24); break;
            case 0x19: x.cc[7] = uint8_t(value); break;
            case 0x1C: x.cc[10] = uint8_t(value ? value : 64); break; // 0 is random
            case 0x22: x.cc[91] = uint8_t(value); break;
            default: break;
            }
        }
    }

    void mt32Write(int address, const uint8_t *data, int count) {
        if (address >> 14 == 0x7F) { reset(); return; }
        const int temp = 0x03 << 14, memory = 0x05 << 14, system = 0x10 << 14;
        unsigned patched = 0;
        for (int i = 0; i < count; i++) {
            const int at = address + i, value = data[i] & 127;
            if (at >= temp && at < temp + int(sizeof patchTemp)) {
                const int offset = at - temp, p = offset / 16, field = offset % 16;
                patchTemp[offset] = uint8_t(value);
                if (field < 5 && p < 8) patched |= 1u << p;
                if (field == 8) parts[p].cc[7] = uint8_t(std::min(value, 100) * 127 / 100);
                if (field == 9) parts[p].cc[10] = uint8_t(127 - std::min(value, 14) * 127 / 14);
            } else if (at >= memory && at < memory + int(sizeof patches)) {
                patches[at - memory] = uint8_t(value);
            } else if (at >= system + 0x0D && at <= system + 0x15) {
                parts[at - system - 0x0D].rx = std::min(value, 16);
            } else if (at == system + 0x16) {
                master = std::pow(std::min(value, 100) / 100.0, 2);
            }
        }
        for (int p = 0; p < 8; p++) if (patched >> p & 1) mt32Patch(p);
    }

    // MARK: Notes

    void stop(Voice &v) { v.released = true; v.volume.kill(rate); }

    void release(Voice &v) {
        v.released = true;
        v.sustained = false;
        v.volume.release();
        v.modulation.release();
    }
    void noteOff(Voice &v) {
        if (v.released) return;
        if (parts[v.part].cc[64] >= 64) v.sustained = true;
        else release(v);
    }
    void noteOff(int p, int key) {
        for (Voice &v : voices) if (v.active && v.part == p && v.key == key) noteOff(v);
    }
    void releaseSustained(int p) {
        for (Voice &v : voices) if (v.active && v.part == p && v.sustained && !v.released) release(v);
    }

    Voice &allocate() {
        Voice *best = nullptr;
        double bestScore = 0;
        for (Voice &v : voices) {
            if (!v.active) return v;
            // Quiet released voices first, then the oldest.
            double score = (v.released ? 1e9 + v.volume.level * 1e6 : 0) + double(clock - v.age);
            if (!best || score > bestScore) { best = &v; bestScore = score; }
        }
        return *best;
    }

    void noteOn(int p, int key, int velocity) {
        Part &x = parts[p];
        if (x.preset < 0) return;
        int note = key;
        if (!x.drums) {
            note += x.transpose;
            if (note < 0 || note > 127) return;
        } else if (mode == X68SF_MODE_MT32) {
            if (key < 35 || key > 75) return; // CM-32L sound effects have no GM counterpart.
            if (key == 73) note = 58;         // Quijada -> Vibraslap
        }
        // The same key again: let the old note ring out.
        for (Voice &v : voices)
            if (v.active && v.part == p && v.key == key && !v.released) release(v);
        clock++;
        for (const Region &r : file->regions(x.preset))
            if (r.key.contains(note) && r.velocity.contains(velocity)) startVoice(p, key, note, velocity, r);
    }

    void startVoice(int p, int key, int note, int velocity, const Region &r) {
        if (int group = r.gen.v[gExclusiveClass])
            for (Voice &v : voices)
                if (v.active && v.part == p && v.age != clock && v.gen.v[gExclusiveClass] == group) stop(v);
        Voice &v = allocate();
        v = Voice();
        v.active = true;
        v.part = p;
        v.key = key;
        v.age = clock;
        v.region = &r;
        v.gen = r.gen;
        int *g = v.gen.v;
        if (g[gKeynum] >= 0) note = std::min(g[gKeynum], 127);
        if (g[gVelocity] >= 0) velocity = std::min(g[gVelocity], 127);
        // The generator is scaled as on the EMU hardware that SoundFonts are tuned for.
        v.attenuation = std::max(0, g[gAttenuation]) * 0.4;
        for (const Modulator &m : r.mods) {
            if (m.dst >= gCount || followed(m.src) || followed(m.amountSrc)) continue;
            double amount = m.amount * sourceValue(m.src, note, velocity, parts[p].cc)
                * sourceValue(m.amountSrc, note, velocity, parts[p].cc);
            if (m.transform == 2) amount = std::fabs(amount);
            if (m.dst == gAttenuation) v.attenuation += amount;
            else g[m.dst] += int(amount);
        }
        v.attenuation = clamp(v.attenuation, 0.0, 1440.0);
        v.position = r.start;
        v.basePitch = (note - r.rootKey) * g[gScaleTuning] + g[gCoarseTune] * 100 + g[gFineTune] + r.correction
            + 1200 * std::log2(r.sampleRate / rate);
        v.volume.start(g, gVolDelay, true, note, rate);
        v.modulation.start(g, gModDelay, false, note, rate);
        v.modLfo.step = lfoStep(g[gModLfoFreq], rate);
        v.modLfo.delay = seconds(g[gModLfoDelay]) * rate;
        v.vibLfo.step = lfoStep(g[gVibLfoFreq], rate);
        v.vibLfo.delay = seconds(g[gVibLfoDelay]) * rate;
        v.filtering = g[gFilterFc] < 13500 || g[gFilterQ] > 0 || g[gModEnvFc] < 0 || g[gModLfoFc] != 0;
    }

    /// Sources that mix() follows while a note sounds, with the default amounts.
    static bool followed(uint16_t src) {
        if (!(src & 0x80)) return (src & 0x7F) == 14 || (src & 0x7F) == 16;
        switch (src & 0x7F) {
        case 1: case 7: case 10: case 11: case 91: case 93: return true;
        default: return false;
        }
    }

    // MARK: Audio

    void updateFilter(Voice &v, double cents) {
        cents = clamp(cents, 1500.0, 13500.0);
        if (std::fabs(cents - v.lastFc) < 1) return;
        v.lastFc = cents;
        double w = 2 * kPi * std::min(8.176 * std::pow(2.0, cents / 1200), rate * 0.45) / rate;
        // Q in cB above DC gain; 0 is a flat (Butterworth) response.
        double q = std::pow(10.0, (clamp(v.gen.v[gFilterQ], 0, 960) - 30.1) / 200);
        double alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha;
        double norm = 1 / std::sqrt(std::max(1.0, q));
        v.b1 = float((1 - c) / a0 * norm);
        v.b0 = v.b1 / 2;
        v.a1 = float(-2 * c / a0);
        v.a2 = float((1 - alpha) / a0);
    }

    void mix(Voice &v, float *left, float *right, float *send, int n) {
        const Part &x = parts[v.part];
        const Region &r = *v.region;
        const int *g = v.gen.v;
        const double mod = v.modulation.value(), lfo = v.modLfo.value(), vib = v.vibLfo.value();
        double cents = v.basePitch + x.tune * (x.drums ? 0 : 1) + x.bend / 8192.0 * x.bendRange * 100
            + mod * g[gModEnvPitch] + lfo * g[gModLfoPitch] + vib * (g[gVibLfoPitch] + x.cc[1] / 127.0 * 50);
        const double step = std::pow(2.0, clamp(cents, -12000.0, 7200.0) / 1200);
        if (v.filtering) updateFilter(v, g[gFilterFc] + mod * g[gModEnvFc] + lfo * g[gModLfoFc]);

        v.volume.advance(n);
        v.modulation.advance(n);
        v.modLfo.advance(n);
        v.vibLfo.advance(n);

        const double channel = std::pow(x.cc[7] / 127.0 * (x.cc[11] / 127.0), 2);
        // The SoundFont range is +-960 cB; far beyond it, the gain would overflow.
        const double tremolo = lfo * clamp(g[gModLfoVolume], -960, 960);
        const double level = v.volume.gain() * channel * gainFromCB(v.attenuation + tremolo);
        const double pan = clamp((g[gPan] + (x.cc[10] - 64) * 500 / 63.0) / 1000 + 0.5, 0.0, 1.0);
        const float toLeft = float(level * std::cos(pan * kPi / 2)), toRight = float(level * std::sin(pan * kPi / 2));
        const float toSend = float(level * std::min(1.0, g[gReverbSend] / 1000.0 + x.cc[91] / 127.0 * 0.3));
        if (v.fresh) { // Fade in over the first block only as far as the envelope does.
            v.fresh = false;
            if (v.volume.stage > Envelope::Attack) { v.left = toLeft; v.right = toRight; v.send = toSend; }
        }
        const float dl = (toLeft - v.left) / n, dr = (toRight - v.right) / n, ds = (toSend - v.send) / n;

        const int loopMode = g[gSampleModes] & 3;
        const bool looping = r.loopEnd && (loopMode == 1 || (loopMode == 3 && !v.released));
        const double loopLength = double(r.loopEnd) - r.loopStart;
        auto at = [&](int64_t i) -> float {
            if (looping && i >= r.loopEnd) i -= int64_t(loopLength);
            return i >= r.start && i < r.end ? file->sample(uint32_t(i)) / 32768.f : 0;
        };
        for (int i = 0; i < n; i++) {
            if (looping) {
                if (v.position >= r.loopEnd) v.position = r.loopStart + std::fmod(v.position - r.loopStart, loopLength);
            } else if (v.position >= r.end) {
                v.active = false;
                break;
            }
            const int64_t index = int64_t(v.position);
            const float t = float(v.position - double(index));
            // Four-point Hermite interpolation.
            const float s0 = at(index - 1), s1 = at(index), s2 = at(index + 1), s3 = at(index + 2);
            const float c1 = 0.5f * (s2 - s0), c2 = s0 - 2.5f * s1 + 2 * s2 - 0.5f * s3, c3 = 0.5f * (s3 - s0) + 1.5f * (s1 - s2);
            float y = ((c3 * t + c2) * t + c1) * t + s1;
            if (v.filtering) {
                const float in = y;
                y = v.b0 * in + v.z1;
                v.z1 = v.b1 * in - v.a1 * y + v.z2;
                v.z2 = v.b0 * in - v.a2 * y + 1e-20f;
            }
            v.left += dl;
            v.right += dr;
            v.send += ds;
            left[i] += y * v.left;
            right[i] += y * v.right;
            send[i] += y * v.send;
            v.position += step;
        }
        if (v.volume.stage == Envelope::Done) v.active = false;
    }

    void render(float *left, float *right, size_t frames) {
        while (frames) {
            const int n = int(std::min<size_t>(frames, kBlock));
            float send[kBlock] = {};
            std::fill(left, left + n, 0.f);
            std::fill(right, right + n, 0.f);
            bool sounding = false;
            for (Voice &v : voices)
                if (v.active) { mix(v, left, right, send, n); sounding = true; }
            if (sounding) reverbTail = int(rate * 4);
            // Average level of the real module (measured with MuseScore_General), so that
            // the balance with the FM sound stays the same.
            const float gain = float(master * (mode == X68SF_MODE_MT32 ? 0.5 : 0.28));
            for (int i = 0; i < n; i++) {
                float l = left[i], r = right[i];
                if (reverbTail > 0) {
                    l += reverb.process(0, send[i]) * 0.12f;
                    r += reverb.process(1, send[i]) * 0.12f;
                }
                left[i] = limit(l * gain);
                right[i] = limit(r * gain);
            }
            reverbTail = std::max(0, reverbTail - n);
            left += n;
            right += n;
            frames -= size_t(n);
        }
    }

    /// Transparent up to 0.7, then bends towards 1 instead of clipping.
    static float limit(float x) {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        return std::copysign(0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), x);
    }
};

// MARK: - C API

extern "C" {

X68SoundFont *X68SF_Open(const char *path, int mode, double sampleRate) {
    if (!path || sampleRate < 8000 || sampleRate > 192000) return nullptr;
    auto file = File::open(path);
    return file ? new X68SoundFont(std::move(file), mode, sampleRate) : nullptr;
}
void X68SF_Close(X68SoundFont *sf) { delete sf; }
void X68SF_Reset(X68SoundFont *sf) { sf->reset(); }
void X68SF_Send(X68SoundFont *sf, const uint8_t *bytes, size_t count) { sf->send(bytes, count); }
void X68SF_Render(X68SoundFont *sf, float *left, float *right, size_t frames) { sf->render(left, right, frames); }

bool X68SF_GetPartPreset(const X68SoundFont *sf, int part, int *bank, int *program) {
    if (part < 0 || part >= X68SF_PART_COUNT || sf->parts[part].preset < 0) return false;
    const Preset &p = sf->file->presets[size_t(sf->parts[part].preset)];
    *bank = p.bank;
    *program = p.program;
    return true;
}
int X68SF_ActiveVoices(const X68SoundFont *sf) {
    int n = 0;
    for (const Voice &v : sf->voices) n += v.active;
    return n;
}
bool X68SF_IsUsable(const char *path) { return path && File::open(path) != nullptr; }

} // extern "C"

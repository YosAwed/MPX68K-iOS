// Optional integration check using a caller-supplied ROM folder. Never include ROMs here.
#include "../../X68000 Shared/SC55/SC55Bridge.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

struct Metrics { double acRMS; double peak; };
static std::vector<double> renderMilliseconds;
Metrics render(int blocks)
{
    float left[512], right[512];
    double sum = 0, squares = 0, peak = 0;
    for (int block = 0; block < blocks * 2; ++block) {
        const auto start = std::chrono::steady_clock::now();
        if (!X68SC55_Render(left, right, 512)) throw std::runtime_error("render failed");
        renderMilliseconds.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        for (int frame = 0; frame < 512; ++frame) {
            for (float sample : {left[frame], right[frame]}) {
                if (!std::isfinite(sample)) throw std::runtime_error("nonfinite audio");
                sum += sample;
                squares += double(sample) * sample;
                peak = std::max(peak, std::abs(double(sample)));
            }
        }
    }
    const double count = blocks * 2048.0, mean = sum / count;
    return {std::sqrt(std::max(0.0, squares / count - mean * mean)), peak};
}

// Both LCD lines (40 character codes each); user glyphs (bar graph) as '#'.
static std::string lcdText()
{
    uint8_t dd[80], cg[64];
    if (!X68SC55_GetLCD(dd, cg, nullptr)) throw std::runtime_error("no LCD state");
    std::string text;
    for (int i = 0; i < 80; ++i) {
        if (i == 40) text += " / ";
        text += dd[i] >= 0x20 && dd[i] < 0x7f ? char(dd[i]) : '#';
    }
    return text;
}

int main(int argc, char **argv)
{
    try {
        if (argc != 2) throw std::runtime_error("usage: test-rom ROM_FOLDER");
        std::vector<std::vector<uint8_t>> roms;
        for (const char *name : {"sc55_rom1.bin", "sc55_rom2.bin", "sc55_waverom1.bin", "sc55_waverom2.bin", "sc55_waverom3.bin"}) {
            std::ifstream file(std::string(argv[1]) + "/" + name, std::ios::binary | std::ios::ate);
            const auto size = file.tellg();
            if (!file || size <= 0 || size > 0x100000) throw std::runtime_error(name);
            roms.emplace_back(static_cast<size_t>(size));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char *>(roms.back().data()), size)) throw std::runtime_error(name);
        }
        if (roms[3].size() != roms[2].size() || roms[4].size() != roms[2].size() ||
            !X68SC55_Load(roms[0].data(), roms[0].size(), roms[1].data(), roms[1].size(),
                         roms[2].data(), roms[3].data(), roms[4].data(), roms[2].size()))
            throw std::runtime_error("invalid ROM sizes");
        double firstNote = 0;
        for (int pass = 0; pass < 2; ++pass) {
            if (pass) X68SC55_Reset();
            render(250); // Four seconds: matches the host firmware warmup.
            const std::string lcd = lcdText();
            if (!pass) std::printf("LCD after warmup: [%s]\n", lcd.c_str());
            if (lcd.find("Piano 1") == std::string::npos) throw std::runtime_error("LCD does not show the first part's instrument");
            const auto idle = render(8);
            const uint8_t on[] = {0x90, 60, 100}, off[] = {0x80, 60, 0};
            if (!X68SC55_Send(on, sizeof(on))) throw std::runtime_error("note-on rejected");
            const auto note = render(38);
            if (!X68SC55_Send(off, sizeof(off))) throw std::runtime_error("note-off rejected");
            render(125);
            const auto tail = render(63);
            std::printf("pass %d: idle AC RMS %.7f, note %.7f, tail %.7f, peak %.7f\n",
                        pass + 1, idle.acRMS, note.acRMS, tail.acRMS, note.peak);
            if (note.acRMS < idle.acRMS * 4 + 0.001 || tail.acRMS > note.acRMS / 4)
                throw std::runtime_error("note-on/off did not produce the expected audio change");
            if (pass && std::abs(firstNote - note.acRMS) > 0.000001)
                throw std::runtime_error("reset did not reproduce note output");
            firstNote = note.acRMS;
        }
        std::puts("SC-55 real-ROM note-on/off and reset checks passed");
        // GS DT1 part 1 tone number. A realtime clock may interrupt the wire
        // stream without affecting the Roland checksum or ending the SysEx.
        auto send = [](std::initializer_list<uint8_t> bytes) {
            if (!X68SC55_Send(bytes.begin(), bytes.size())) throw std::runtime_error("SysEx rejected");
            render(20);
        };
        send({0xF0, 0x41, 0x10, 0x42, 0x12, 0x40});
        if (lcdText().find("Piano 1") == std::string::npos) throw std::runtime_error("partial DT1 applied");
        send({0xF8, 0x11, 0x00, 0x00, 0x28, 0x07, 0xF7});
        if (lcdText().find("Violin") == std::string::npos) throw std::runtime_error("split DT1 tone change failed");
        send({0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7F, 0, 0x41, 0xF7});
        if (lcdText().find("Piano 1") == std::string::npos) throw std::runtime_error("GS reset failed");
        send({0xF0, 0x41, 0x10, 0x45, 0x12, 0x10, 0, 0, 'M', 'P', 'X', '6', '8', 'K', 0x42, 0xF7});
        if (lcdText().find("MPX68K") == std::string::npos) throw std::runtime_error("display SysEx failed");
        std::puts("SC-55 split SysEx, realtime clock, GS reset and display checks passed");
        // Exercise the module at its original 28-voice polyphony, not only a solo note.
        renderMilliseconds.clear();
        for (uint8_t note = 48; note < 76; ++note) {
            const uint8_t on[] = {0x90, note, 100};
            if (!X68SC55_Send(on, sizeof(on))) throw std::runtime_error("polyphony input rejected");
        }
        render(500);
        std::sort(renderMilliseconds.begin(), renderMilliseconds.end());
        std::printf("512-frame render (8 ms audio): median %.3f ms, p99 %.3f ms, max %.3f ms\n",
                    renderMilliseconds[renderMilliseconds.size() / 2],
                    renderMilliseconds[renderMilliseconds.size() * 99 / 100], renderMilliseconds.back());
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}

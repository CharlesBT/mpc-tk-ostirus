#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "dsp56kBase/logging.h"
#include "synthLib/wavWriter.h"
#include "virusLib/device.h"

namespace
{
constexpr int sampleRate = 44100;
constexpr size_t blockSize = 64;
constexpr uint8_t note = 60;
constexpr uint8_t pan = 10;
constexpr uint8_t program = 1;

struct StereoLevel
{
    std::array<double, 2> peak{};
    std::array<double, 2> energy{};
    size_t frames = 0;

    double rms(size_t channel) const { return std::sqrt(energy[channel] / frames); }
};

using Midi = std::vector<synthLib::SMidiEvent>;

synthLib::SMidiEvent midi(uint8_t status, uint8_t data1, uint8_t data2)
{
    return {synthLib::MidiEventSource::Host, status, data1, data2};
}

StereoLevel render(virusLib::Device& device, std::vector<int16_t>& wav,
                   double seconds, const Midi& events = {})
{
    const std::array<float, blockSize> silence{};
    synthLib::TAudioInputs inputs;
    inputs.fill(silence.data());

    std::array<std::array<float, blockSize>, std::tuple_size_v<synthLib::TAudioOutputs>> channels{};
    synthLib::TAudioOutputs outputs;
    for (size_t channel = 0; channel < channels.size(); ++channel)
        outputs[channel] = channels[channel].data();

    StereoLevel level;
    const auto frameCount = static_cast<size_t>(seconds * sampleRate);
    const Midi noEvents;
    Midi replies;
    for (size_t offset = 0; offset < frameCount; offset += blockSize)
    {
        const auto count = std::min(blockSize, frameCount - offset);
        replies.clear();
        device.process(inputs, outputs, count, offset == 0 ? events : noEvents, replies);
        for (size_t frame = 0; frame < count; ++frame)
        {
            for (size_t channel = 0; channel < 2; ++channel)
            {
                const double value = channels[channel][frame];
                if (!std::isfinite(value))
                    throw std::runtime_error("Non-finite audio sample");
                level.peak[channel] = std::max(level.peak[channel], std::abs(value));
                level.energy[channel] += value * value;
                wav.push_back(static_cast<int16_t>(std::lround(std::clamp(value, -1.0, 1.0) * 32767.0)));
            }
        }
        level.frames += count;
    }
    return level;
}

void printLevel(const char* label, const StereoLevel& level)
{
    std::cout << label << " peak L/R=" << level.peak[0] << '/' << level.peak[1]
              << " RMS L/R=" << level.rms(0) << '/' << level.rms(1) << '\n';
}

void runProbe(const std::string& wavPath)
{
    synthLib::DeviceCreateParams params;
    params.romName = "firmware.bin";
    params.customData = static_cast<uint32_t>(virusLib::DeviceModel::Snow);
    params.preferredSamplerate = sampleRate;
    params.hostSamplerate = sampleRate;
    params.romData.assign(std::istreambuf_iterator<char>{std::cin}, std::istreambuf_iterator<char>{});

    {
        const virusLib::ROMFile rom(params.romData, params.romName, virusLib::DeviceModel::Snow);
        if (!rom.isValid())
            throw std::runtime_error("Cannot load the firmware as Virus TI Snow");
        virusLib::ROMFile::TPreset preset{};
        if (!rom.getSingle(0, program, preset))
            throw std::runtime_error("The firmware is missing the test preset");
        std::cout << "Test preset: " << virusLib::ROMFile::getSingleName(preset) << '\n';
    }

    std::vector<int16_t> wav;
    {
        std::cout << "Booting Virus TI Snow..." << std::endl;
        const auto start = std::chrono::steady_clock::now();
        virusLib::Device device(params);
        const auto bootSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (!device.isValid() || device.getSamplerate() != sampleRate || device.getChannelCountOut() < 2)
            throw std::runtime_error("Snow did not expose a stereo pair at 44.1 kHz");
        std::cout << std::fixed << std::setprecision(6)
                  << "Snow booted in " << bootSeconds << " s at " << sampleRate << " Hz; "
                  << device.getChannelCountOut() << " engine output channels\n";

        using namespace synthLib;
        const auto idle = render(device, wav, 0.25, {midi(M_PROGRAMCHANGE, program, 0), midi(M_CONTROLCHANGE, pan, 64)});
        const auto center = render(device, wav, 0.75, {midi(M_NOTEON, note, 100)});
        render(device, wav, 0.10, {midi(M_CONTROLCHANGE, pan, 0)});
        const auto left = render(device, wav, 0.40);
        render(device, wav, 0.10, {midi(M_CONTROLCHANGE, pan, 127)});
        const auto right = render(device, wav, 0.40);
        render(device, wav, 1.5, {midi(M_NOTEOFF, note, 0)});
        const auto afterRelease = render(device, wav, 0.25);
        printLevel("Idle", idle);
        printLevel("Held note", center);
        printLevel("Pan left", left);
        printLevel("Pan right", right);
        printLevel("After release", afterRelease);

        if (center.rms(0) < 0.001 || center.rms(1) < 0.001)
            throw std::runtime_error("Held note did not produce audible signal on both channels");
        if (left.rms(0) < 0.001 || right.rms(1) < 0.001 ||
            left.rms(0) < 2 * left.rms(1) || right.rms(1) < 2 * right.rms(0))
            throw std::runtime_error("Pan did not favour the expected channel in both directions");
        for (size_t channel = 0; channel < 2; ++channel)
        {
            if (idle.rms(channel) > center.rms(channel) * 0.01 ||
                afterRelease.rms(channel) > center.rms(channel) * 0.01)
                throw std::runtime_error("Audio did not stay quiet before the note or return to quiet after note-off");
        }
    }

    synthLib::WavWriter writer;
    if (!writer.write(wavPath, 16, false, 2, sampleRate, wav))
        throw std::runtime_error("Cannot write the stereo WAV");
    std::cout << "PASS: clean shutdown and stereo WAV written to " << wavPath << '\n';
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: ostirus_snow_probe <output.wav> (read firmware.bin from stdin)\n";
        return 2;
    }

    try
    {
        if (!std::getenv("OSTIRUS_TRACE"))
            Logging::setLogFunc([](const std::string&) {});
#ifdef _WIN32
        if (_setmode(_fileno(stdin), _O_BINARY) == -1)
            throw std::runtime_error("Cannot set binary input mode");
#endif
        if (std::filesystem::exists(argv[1]))
            throw std::runtime_error("Output file already exists");
        runProbe(argv[1]);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}

#include "TkDataLayout.h"
#include "mpc_plugin.h"
#include "synthLib/plugin.h"
#include "virusLib/device.h"
#include "SnowEditor.h"
#ifdef OSTIRUS_AUDIO_SEND
#include "pryonix/bridge_receiver.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <memory>
#include <thread>
#include <vector>

namespace
{
using namespace snow;
using Clock = std::chrono::steady_clock;
constexpr int quantum = 256;
constexpr int renderDelay = 1024;
constexpr int engineDelay = 256;
constexpr unsigned capacity = 64;
constexpr int maxEvents = 1024;
constexpr int hostOffline = 4;
enum class Boot { loading, ready, missing, invalid, failed };

mpc::PluginInfo makeInfo()
{
    mpc::PluginInfo info;
    info.name = "OSTIRUS";
    info.vendor = "TK";
    info.uniqueId = MPC_FOURCC('O', 'T', 'S', 'n');
    info.version = 200;
    info.isInstrument = true;
    info.numInputs = 2;
    info.numOutputs = 2;
    info.latencySamples = renderDelay + engineDelay;
    return info;
}

struct Controls
{
    int program = 1;
    int bank = 1;
    int pan = 64;
    float level = 1;
    int userBank = 0;
    bool direct = false;
};

struct Block
{
    int64_t frame;
    unsigned generation;
    int frames;
    double rate;
    Controls controls;
    mpc::Transport transport;
    int eventCount;
    std::array<mpc::MidiEvent, maxEvents> events;
    std::array<std::array<float, quantum>, 2> input;
    std::array<std::array<float, quantum>, 2> stereo;
};

class OstirusPlugin final : public mpc::Plugin
{
public:
    OstirusPlugin() : mpc::Plugin(makeInfo()), editor_(*this) {}

    void start()
    {
        editor_.start(mpc::pluginFolder());
        worker_ = std::thread([this] { run(); });
    }

    ~OstirusPlugin() override
    {
        quit_.store(true, std::memory_order_release);
        if (worker_.joinable()) worker_.join();
    }

    bool formatValue(int index, float plain, std::string& value) override
    {
        if (index != firmware) return editor_.format(index, static_cast<int>(plain), value);
        switch (boot_.load(std::memory_order_acquire))
        {
            case Boot::loading: value = "Starting"; break;
            case Boot::ready: value = "Snow ready"; break;
            case Boot::missing: value = "Add firmware.bin"; break;
            case Boot::invalid: value = "Invalid firmware"; break;
            case Boot::failed: value = "Engine error"; break;
        }
        return true;
    }

    void parameterChanged(int id, float value) override
    {
        if (id == panic)
        {
            if (value >= 0.5f)
            {
                if (!loadingChunk_.load(std::memory_order_relaxed)) reset();
                set(panic, 0);
                editor_.refreshDisplay();
            }
            return;
        }
        if (!loadingChunk_.load(std::memory_order_relaxed)) editor_.parameterChanged(id, int(value));
        else if (value >= 0.5f && (id == randomPatch || id == addFavorite || id == removeFavorite || id == loadFavorite))
            set(id, 0);
    }

    void saveExtraState(std::vector<uint8_t>& out) override { editor_.save(out); }
    void loadExtraState(const uint8_t* data, size_t size) override { editor_.load(data, size); }

    static VstIntPtr dispatch(AEffect* effect, VstInt32 opcode, VstInt32 index,
                              VstIntPtr value, void* ptr, float opt)
    {
        auto& self = *static_cast<OstirusPlugin*>(effect->object);
        switch (opcode)
        {
            case effGetProgram: return self.getInt(program) - 1;
            case effSetProgram:
                if (value >= 0 && value < programs)
                {
                    self.set(program, float(value + 1));
                    self.editor_.requestSelection();
                }
                return 0;
            case effGetProgramName:
                mpc::copyString(static_cast<char*>(ptr), kVstMaxProgNameLen + 1, self.editor_.activeName().c_str());
                return 0;
            case effGetProgramNameIndexed:
                if (index < 0 || index >= programs) return 0;
                mpc::copyString(static_cast<char*>(ptr), kVstMaxProgNameLen + 1, self.editor_.programName(index).c_str());
                return 1;
            case effSetProgramName:
                return self.editor_.setPatchName(static_cast<const char*>(ptr));
            case effString2Parameter:
                if (index == namePreview) return self.editor_.setPatchName(static_cast<const char*>(ptr));
                break;
            case effSetChunk:
                if (ptr && value >= 12 && std::memcmp(ptr, "MPCP", 4) == 0)
                {
                    auto lock = self.editor_.lockPadRecall();
                    self.loadingChunk_.store(true);
                    self.reset();
                    self.editor_.beginStateLoad();
                    const auto result = mpc::detail::dispatcher(effect, opcode, index, value, ptr, opt);
                    self.set(padFavBank, 0);
                    self.editor_.requestSelection();
                    self.loadingChunk_.store(false);
                    return result;
                }
                break;
            case effMainsChanged:
                self.linkActive_.store(value != 0);
                break;
            default: break;
        }
        return mpc::detail::dispatcher(effect, opcode, index, value, ptr, opt);
    }

    void reset() override { generation_.fetch_add(1, std::memory_order_relaxed); }

    void process(mpc::ProcessContext& ctx) override
    {
        const auto now = Clock::now();
        const auto rate = ctx.sampleRate > 1000 ? ctx.sampleRate : 44100;
        const auto mode = host_ ? host_(effect_, audioMasterGetCurrentProcessLevel, 0, 0, nullptr, 0) : 0;
        const auto generation = generation_.load(std::memory_order_relaxed);
        if (generation != timingGeneration_)
        {
            timingGeneration_ = generation;
            previousEnd_ = {};
            fastBlocks_ = pacedBlocks_ = 0;
            accelerated_ = false;
        }
        // The arranger can omit the VST offline level. Measure the gap between callbacks
        // so time spent waiting for the worker does not reset a render already in progress.
        const bool fast = previousEnd_.time_since_epoch().count() && now - previousEnd_ < previousPeriod_ / 2;
        fastBlocks_ = fast ? std::min(fastBlocks_ + 1, 3) : 0;
        pacedBlocks_ = fast ? 0 : std::min(pacedBlocks_ + 1, 4);
        if (fastBlocks_ == 3) accelerated_ = true;
        if (pacedBlocks_ == 4) accelerated_ = false;
        const bool offline = mode == hostOffline || (mode == 0 && accelerated_);
        const bool canRecall = !offline && !ctx.transport.playing && !ctx.transport.recording &&
                               !loadingChunk_.load() && boot_.load(std::memory_order_acquire) == Boot::ready;
        previousPeriod_ = std::chrono::duration<double>(ctx.numFrames / rate);

        const Controls controls{getInt(program) - 1, getInt(bank), getInt(pan), get(level) / 100,
                                getInt(user), getBool(directSound)};
        const bool fromSend = getBool(audioSend);
        std::array<float, 2> inPeak{}, outPeak{};
        std::array<std::array<float, quantum>, 2> incoming{};
        int midi = 0;
        for (int offset = 0; offset < ctx.numFrames;)
        {
            const int count = std::min(quantum, ctx.numFrames - offset);
            const int64_t end = frame_ + count;
            readInput(ctx, offset, count, fromSend, incoming, inPeak);
            for (int channel = 0; channel < std::min(ctx.numOutputs, 2); ++channel)
                if (ctx.outputs[channel]) std::fill_n(ctx.outputs[channel] + offset, count, 0.0f);
            const auto blockGeneration = generation_.load(std::memory_order_relaxed);
            drain(ctx, offset, end, blockGeneration, offline);
            const auto write = submitted_.load(std::memory_order_relaxed);
            Block* queued = nullptr;
            if (write - read_ < capacity && boot_.load(std::memory_order_acquire) <= Boot::ready)
            {
                auto& block = blocks_[write % capacity];
                queued = &block;
                block.frame = frame_;
                block.generation = blockGeneration;
                block.frames = count;
                block.controls = controls;
                block.input = incoming;
                block.rate = rate;
                block.transport = ctx.transport;
                if (block.transport.playing && block.transport.ppqValid && block.transport.tempoValid)
                    block.transport.ppqPos += offset * block.transport.bpm / (60.0 * rate);
                block.eventCount = 0;
            }
            for (; midi < ctx.numMidiEvents && ctx.midi[midi].sampleOffset < offset + count; ++midi)
            {
                auto event = ctx.midi[midi];
                if (editor_.consumePadMidi(event, canRecall) || !queued || queued->eventCount >= maxEvents) continue;
                event.sampleOffset = std::max(0, event.sampleOffset - offset);
                queued->events[queued->eventCount++] = event;
            }
            if (queued) submitted_.store(write + 1, std::memory_order_release);
            // A failed enqueue may have dropped a release event. Reset voices on the next job.
            else reset();
            frame_ = end;
            for (int channel = 0; channel < std::min(ctx.numOutputs, 2); ++channel)
                if (ctx.outputs[channel])
                    for (int i = 0; i < count; ++i)
                        outPeak[channel] = std::max(outPeak[channel], std::abs(ctx.outputs[channel][offset + i]));
            offset += count;
        }
        updateMeters(inPeak, outPeak, ctx.numFrames, rate);
        previousEnd_ = Clock::now();
    }

private:
    void readInput(const mpc::ProcessContext& ctx, int offset, int frames, bool fromSend,
                   std::array<std::array<float, quantum>, 2>& destination, std::array<float, 2>& peaks)
    {
#ifdef OSTIRUS_AUDIO_SEND
        if (fromSend)
        {
            float* outputs[] = {destination[0].data(), destination[1].data()};
            const auto peak = bridge_.process(outputs, frames);
            peaks[0] = std::max(peaks[0], peak.left);
            peaks[1] = std::max(peaks[1], peak.right);
            return;
        }
#else
        (void)fromSend;
#endif
        for (int channel = 0; channel < 2; ++channel)
        {
            auto& target = destination[channel];
            const auto* source = ctx.inputs && channel < ctx.numInputs ? ctx.inputs[channel] : nullptr;
            if (source)
            {
                for (int i = 0; i < frames; ++i)
                {
                    target[i] = std::isfinite(source[offset + i]) ? source[offset + i] : 0.0f;
                    peaks[channel] = std::max(peaks[channel], std::abs(target[i]));
                }
            }
            else std::fill_n(target.begin(), frames, 0.0f);
        }
    }

    void updateMeters(const std::array<float, 2>& input, const std::array<float, 2>& output, int frames, double rate)
    {
        const float decay = 1.0f / (1.0f + float(frames / (rate * 0.18)));
        const auto update = [this](int id, int value)
        {
            if (getInt(id) == value) return;
            set(id, float(value));
            metersChanged_ = true;
        };
        for (int channel = 0; channel < 2; ++channel)
        {
            meterInput_[channel] = std::max(input[channel], meterInput_[channel] * decay);
            meterOutput_[channel] = std::max(output[channel], meterOutput_[channel] * decay);
            update(inputLeft + channel, int(std::round(std::min(1.0f, meterInput_[channel]) * 100)));
            update(outputLeft + channel, int(std::round(std::min(1.0f, meterOutput_[channel]) * 100)));
        }
        clipFrames_ = std::max(0, clipFrames_ - frames);
        if (output[0] >= 1.0f || output[1] >= 1.0f) clipFrames_ = int(rate);
        update(clip, clipFrames_ > 0 ? 1 : 0);
        meterFrames_ += frames;
        if (meterFrames_ >= int(rate / 20))
        {
            if (metersChanged_) editor_.refreshDisplay();
            metersChanged_ = false;
            meterFrames_ = 0;
        }
    }

    void drain(mpc::ProcessContext& ctx, int offset, int64_t end, unsigned generation, bool offline)
    {
        const auto deadline = Clock::now() + std::chrono::seconds(2);
        while (read_ < submitted_.load(std::memory_order_relaxed))
        {
            const auto& block = blocks_[read_ % capacity];
            const int64_t start = block.frame + renderDelay;
            const int64_t stop = start + block.frames;
            if (start >= end) break;
            if (read_ == completed_.load(std::memory_order_acquire))
            {
                if (!offline || boot_.load(std::memory_order_acquire) > Boot::ready || Clock::now() >= deadline) break;
                std::this_thread::sleep_for(std::chrono::microseconds(150));
                continue;
            }
            if (block.generation == generation && stop > frame_)
            {
                const int64_t first = std::max(frame_, start);
                const auto frames = std::min(stop, end) - first;
                for (int channel = 0; channel < std::min(ctx.numOutputs, 2); ++channel)
                    if (ctx.outputs[channel])
                        std::copy_n(block.stereo[channel].data() + (first - start), frames,
                                    ctx.outputs[channel] + offset + (first - frame_));
                if (stop > end) break;
            }
            ++read_;
        }
    }

    void run()
    {
        try
        {
            const std::filesystem::path folder = mpc::pluginFolder();
            const auto primary = folder / "ostirus";
            const auto legacy = folder / "VST" / "ostirus";
            const bool migrated = tk_data::migrate(legacy, primary, ".migrated-vst-firmware",
                                                   {{"roms/firmware.bin", "roms/firmware.bin"}});
            const auto path = ((migrated ? primary : legacy) / "roms/firmware.bin").string();
            std::ifstream firmware(path, std::ios::binary | std::ios::ate);
            if (!firmware) { boot_.store(Boot::missing); return; }
            const auto size = firmware.tellg();
            if (size < 6 * 1024 * 1024 || size > 9 * 1024 * 1024) { boot_.store(Boot::invalid); return; }
            synthLib::DeviceCreateParams config;
            config.romName = path;
            config.customData = static_cast<uint32_t>(virusLib::DeviceModel::Snow);
            config.hostSamplerate = 44100;
            config.romData.resize(static_cast<size_t>(size));
            firmware.seekg(0);
            if (!firmware.read(reinterpret_cast<char*>(config.romData.data()), size) ||
                std::memcmp(config.romData.data(), "FORM", 4) != 0)
            { boot_.store(Boot::invalid); return; }
            firmware.close();
            {
                const virusLib::ROMFile rom(config.romData, config.romName, virusLib::DeviceModel::Snow);
                if (!rom.isValid()) { boot_.store(Boot::invalid); return; }
                editor_.catalog(rom);
            }
            if (quit_.load(std::memory_order_acquire)) return;
            virusLib::Device device(config);
            // The device owns its firmware. Release the loader's copy before playback.
            std::vector<uint8_t>().swap(config.romData);
            synthLib::Plugin engine(&device, nullptr);
            engine.setBlockSize(quantum);
            engine.setLatencyBlocks(0);
            editor_.engineReady();
            boot_.store(Boot::ready, std::memory_order_release);
            render(engine);
        }
        catch (const std::exception& error)
        {
            mpc::log("OsTIrus Snow: %s", error.what());
            boot_.store(Boot::failed, std::memory_order_release);
        }
    }

    static void send(synthLib::Plugin& engine, uint8_t statusByte, int a, int b, int offset = 0)
    {
        engine.addMidiEvent({synthLib::MidiEventSource::Host, statusByte, static_cast<uint8_t>(a),
                             static_cast<uint8_t>(b), static_cast<uint32_t>(offset)});
    }

    void render(synthLib::Plugin& engine)
    {
        Controls previous{-1, -1, -1, 0, -1};
        unsigned generation = 0;
        unsigned cursor = 0;
        size_t directFrame = 0;
        std::array<std::array<float, engineDelay>, 2> directDelay{};
#ifdef OSTIRUS_AUDIO_SEND
        bool bridgeActive = false;
#endif
        while (!quit_.load(std::memory_order_acquire))
        {
#ifdef OSTIRUS_AUDIO_SEND
            const bool bridgeWanted = linkActive_.load() && getBool(audioSend);
            if (bridgeWanted != bridgeActive)
            {
                bridge_.activate(bridgeWanted);
                bridgeActive = bridgeWanted;
            }
            if (bridgeActive) bridge_.reconnect();
#endif
            if (cursor == submitted_.load(std::memory_order_acquire))
            {
                editor_.serviceEngine(engine, false);
                std::this_thread::sleep_for(std::chrono::microseconds(200));
                continue;
            }
            auto& block = blocks_[cursor % capacity];
            if (block.generation != generation_.load(std::memory_order_relaxed))
            {
                completed_.store(++cursor, std::memory_order_release);
                continue;
            }
            const auto& t = block.transport;
            const auto& c = block.controls;
            if (engine.getHostSamplerate() != block.rate)
                engine.setHostSamplerate(static_cast<float>(block.rate), 0);
            const bool resetVoices = generation != block.generation;
            generation = block.generation;
            if (resetVoices)
            {
                send(engine, 0xb0, 64, 0);
                send(engine, 0xb0, 120, 0);
                directDelay = {};
                directFrame = 0;
            }
            const bool stateLoading = loadingChunk_.load(std::memory_order_acquire);
            const bool requested = !stateLoading && editor_.takeSelectionRequest();
            const bool select = !stateLoading && (requested || c.bank != previous.bank || c.program != previous.program ||
                                c.userBank != previous.userBank);
            const bool ownPatch = !stateLoading && editor_.applySelection(engine, c.userBank, c.program, select);
            if (select && !ownPatch)
            {
                send(engine, 0xb0, 32, c.bank);
                send(engine, 0xc0, c.program, 0);
            }
            if (select || resetVoices || c.pan != previous.pan) send(engine, 0xb0, 10, c.pan);
            if (!stateLoading)
            {
                previous = c;
                editor_.applyEdits(engine);
            }

            const bool hostClock = t.tempoValid && t.ppqValid && t.bpm > 0 && std::isfinite(t.bpm) && std::isfinite(t.ppqPos);
            engine.setMidiClockEnabled(hostClock);
            for (int i = 0; i < block.eventCount; ++i)
            {
                const auto& event = block.events[i];
                const auto midi = event.data[0];
                if (hostClock && (midi == 0xf2 || (midi >= 0xf8 && midi <= 0xfc))) continue;
                send(engine, midi < 0xf0 ? midi & 0xf0 : midi, event.data[1], event.data[2], event.sampleOffset);
            }
            synthLib::TAudioInputs inputs{block.input[0].data(), block.input[1].data()};
            synthLib::TAudioOutputs outputs{block.stereo[0].data(), block.stereo[1].data()};
            const synthLib::HostLoop loop{t.cycling && t.cycleEndPpq > t.cycleStartPpq, t.cycleStartPpq, t.cycleEndPpq};
            engine.process(inputs, outputs, block.frames, hostClock ? static_cast<float>(t.bpm) : 0,
                           t.ppqPos, hostClock && t.playing, hostClock, loop);
            for (int i = 0; i < block.frames; ++i)
            {
                for (int channel = 0; channel < 2; ++channel)
                {
                    auto& dry = directDelay[channel][directFrame];
                    auto& sample = block.stereo[channel][i];
                    if (c.direct) sample = dry;
                    sample *= c.level;
                    dry = block.input[channel][i];
                }
                directFrame = (directFrame + 1) % engineDelay;
            }
            completed_.store(++cursor, std::memory_order_release);
            editor_.serviceEngine(engine, !stateLoading);
        }
    }

    std::array<Block, capacity> blocks_{};
    std::atomic<unsigned> submitted_{0}, completed_{0};
    unsigned read_ = 0;
    std::atomic<unsigned> generation_{1};
    int64_t frame_ = 0;
    std::atomic<Boot> boot_{Boot::loading};
    std::atomic<bool> quit_{false};
    std::atomic<bool> loadingChunk_{false}, linkActive_{false};
#ifdef OSTIRUS_AUDIO_SEND
    SnowAudioBridge::Receiver bridge_;
#endif
    Editor editor_;
    std::array<float, 2> meterInput_{}, meterOutput_{};
    int clipFrames_ = 0, meterFrames_ = 0;
    bool metersChanged_ = false;
    std::thread worker_;
    Clock::time_point previousEnd_{};
    std::chrono::duration<double> previousPeriod_{};
    unsigned timingGeneration_ = 0;
    int fastBlocks_ = 0, pacedBlocks_ = 0;
    bool accelerated_ = false;
};
}

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (host && !host(nullptr, audioMasterVersion, 0, 0, nullptr, 0)) return nullptr;
    auto* plugin = new OstirusPlugin;
    auto* effect = mpc::detail::createEffect(plugin, host);
    if (!effect) return nullptr;
    effect->numPrograms = snow::programs;
    effect->dispatcher = &OstirusPlugin::dispatch;
    try { plugin->start(); }
    catch (...) { mpc::detail::dispatcher(effect, effClose, 0, 0, nullptr, 0); return nullptr; }
    return effect;
}

#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif

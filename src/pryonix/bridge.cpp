// GPL-3.0-only. MPC stereo audio bridge, one sender and one receiver.
#include "vst_abi.h"
#include "bridge_receiver.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <thread>

namespace {
constexpr bool sender = SNOW_BRIDGE_SENDER;
constexpr int side = sender ? 0 : 1;
constexpr int uid = sender ? 0x50794153 : 0x50794152;
constexpr const char* name = sender ? "OsTirusMPC Audio Send" : "Snow Audio Receive";
constexpr int version = 1000001;
// Two of the largest blocks accepted by Snow on this bridge.
constexpr uint64_t capacity = 1024;
static_assert(__atomic_always_lock_free(sizeof(uint64_t), nullptr));
static_assert(__atomic_always_lock_free(sizeof(uint32_t), nullptr));

struct Frame {
    float left, right;
    uint64_t reserved; // Preserve the layout used by the installed Audio Send.
};
struct Queue {
    alignas(64) uint64_t write;
    uint64_t dropped;
    uint32_t sendFrames;
    alignas(64) uint64_t read;
    uint32_t receiveFrames;
    alignas(64) uint64_t generation;
    uint64_t generationStart;
    uint32_t active[2];
    Frame frames[capacity];
};
static_assert(sizeof(Queue)==16576&&offsetof(Queue,read)==64&&offsetof(Queue,generation)==128&&offsetof(Queue,frames)==152);
template<class T> T load(const T& value) { return __atomic_load_n(&value, __ATOMIC_ACQUIRE); }
template<class T> void publish(T& value, T next) { __atomic_store_n(&value, next, __ATOMIC_RELEASE); }

class Mapping {
    int fd = -1;
    char path[144]{};

public:
    Queue* queue = nullptr;

    void openLink() {
        if (queue) return;
#if defined(__APPLE__)
        const char* dir = "/tmp"; // Local ABI fixture. MPC uses its RAM filesystem.
#else
        const char* dir = "/dev/shm";
#endif
        std::snprintf(path, sizeof path, "%s/pryonix-snow-audio-probe-v2-%ld", dir, long(getpid()));
        for (int retry=0; retry<4; ++retry) {
            int file = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (file < 0) return;
            if (flock(file, LOCK_EX) != 0) { close(file); return; }
            struct stat info{};
            if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != geteuid()) {
                close(file);
                return;
            }
            if (info.st_nlink == 0) { close(file); continue; }
            if (info.st_size == 0 && ftruncate(file, sizeof(Queue)) != 0) { close(file); return; }
            if (info.st_size != 0 && info.st_size != sizeof(Queue)) { close(file); return; }
            void* memory = mmap(nullptr, sizeof(Queue), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
            if (memory == MAP_FAILED) { close(file); return; }
            auto& link = *static_cast<Queue*>(memory);
            if (load(link.active[side])) {
                munmap(memory, sizeof(Queue));
                close(file);
                return;
            }
            if (sender) {
                publish(link.generationStart, load(link.write));
                publish(link.generation, load(link.generation)+1);
            } else publish(link.read, load(link.write));
            publish(link.active[side], uint32_t{1});
            queue = &link;
            fd = file;
            flock(fd, LOCK_UN);
            return;
        }
    }

    void closeLink() {
        if (!queue) return;
        if (flock(fd, LOCK_EX) == 0) {
            publish(queue->active[side], uint32_t{0});
            if (!load(queue->active[1-side])) unlink(path);
        } else {
            publish(queue->active[side], uint32_t{0});
        }
        munmap(queue, sizeof(Queue));
        close(fd);
        queue = nullptr;
        fd = -1;
    }
    ~Mapping() { closeLink(); }
};

struct Plugin {
    AEffect effect{};
    Mapping link;
    uint64_t generation = 0;
    uint64_t lastDrop = 0;
    std::atomic<bool> live{false};
    std::atomic<bool> enabled{false}, mapped{false};
    std::atomic_flag gate=ATOMIC_FLAG_INIT;
    std::chrono::steady_clock::time_point nextRetry{};

    void activate(bool enabled) {
        while(gate.test_and_set(std::memory_order_acquire))std::this_thread::yield();
        this->enabled.store(enabled,std::memory_order_release);
        if (enabled) link.openLink();
        else {
            link.closeLink();
            generation = 0;
            lastDrop = 0;
            live.store(false, std::memory_order_relaxed);
        }
        mapped.store(link.queue!=nullptr,std::memory_order_release);
        nextRetry=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        gate.clear(std::memory_order_release);
    }

    void reconnect() {
        if(!enabled.load(std::memory_order_acquire)||mapped.load(std::memory_order_acquire))return;
        if(gate.test_and_set(std::memory_order_acquire))return;
        if(enabled.load(std::memory_order_relaxed)&&!link.queue){
            const auto now=std::chrono::steady_clock::now();
            if(now>=nextRetry){
                nextRetry=now+std::chrono::milliseconds(250);
                link.openLink();
                mapped.store(link.queue!=nullptr,std::memory_order_release);
            }
        }
        gate.clear(std::memory_order_release);
    }

};

Plugin& instance(AEffect* effect) { return *static_cast<Plugin*>(effect->object); }
void silence(float** outputs, int32_t n) {
    if (!outputs) return;
    std::fill_n(outputs[0], n, 0.f);
    std::fill_n(outputs[1], n, 0.f);
}

[[maybe_unused]] void send(Plugin& plugin, float** inputs, float** outputs, int32_t n) {
    if (!inputs || !inputs[0] || !inputs[1]) {
        plugin.live.store(false, std::memory_order_relaxed);
        for (int i=0; i<2; ++i) {
            if (inputs && inputs[i]) std::memmove(outputs[i], inputs[i], size_t(n)*sizeof(float));
            else std::fill_n(outputs[i], n, 0.f);
        }
        return;
    }
    auto* q = plugin.link.queue;
    const bool connected = q && load(q->active[1]);
    if (connected) {
        const auto write = load(q->write);
        const auto pending = write-load(q->read);
        const auto window = std::max(uint64_t(n), uint64_t(load(q->receiveFrames)));
        const auto limit = std::min(capacity, 2*window);
        if (pending+uint64_t(n) <= limit) {
            for (int32_t i=0; i<n; ++i)
                q->frames[(write+i)%capacity] = {inputs[0][i], inputs[1][i], 0};
            publish(q->sendFrames, uint32_t(n));
            publish(q->write, write+uint64_t(n));
        } else {
            publish(q->dropped, load(q->dropped)+1);
        }
    }
    for (int i=0; i<2; ++i) std::memmove(outputs[i], inputs[i], size_t(n)*sizeof(float));
    plugin.live.store(connected, std::memory_order_relaxed);
}

[[maybe_unused]] SnowAudioBridge::StereoPeak receive(Plugin& plugin, float** outputs, int32_t n) {
    auto* q = plugin.link.queue;
    if (q && load(q->receiveFrames) != uint32_t(n)) publish(q->receiveFrames, uint32_t(n));
    if (!q || !load(q->active[0])) {
        plugin.live.store(false, std::memory_order_relaxed);
        silence(outputs,n);
        return {};
    }
    const uint64_t generation = load(q->generation);
    auto read = load(q->read);
    if (plugin.generation != generation) {
        const auto start = load(q->generationStart);
        if (start > read) {
            publish(q->read, start);
            read = start;
        }
        plugin.generation = generation;
    }
    const auto dropped = load(q->dropped);
    const auto write = load(q->write);
    auto available = write-read;
    // Keep the same FIFO order as Receive Test 0.1.1. Two or more ready
    // blocks can reflect host callback ordering, not obsolete audio.
    // A sender drop does not invalidate the frames already in the FIFO.
    plugin.lastDrop = dropped;
    if (available < uint64_t(n)) {
        plugin.live.store(false, std::memory_order_relaxed);
        silence(outputs,n);
        return {};
    }
    plugin.live.store(true, std::memory_order_relaxed);
    SnowAudioBridge::StereoPeak peak;
    for (int32_t i=0; i<n; ++i) {
        const auto& sample = q->frames[(read+i)%capacity];
        if (outputs) {
            outputs[0][i] = sample.left;
            outputs[1][i] = sample.right;
        }
        peak.left = std::max(peak.left, std::abs(sample.left));
        peak.right = std::max(peak.right, std::abs(sample.right));
    }
    publish(q->read, read+uint64_t(n));
    return peak;
}

[[maybe_unused]] void process(AEffect* effect, float** inputs, float** outputs, int32_t n) {
    if (!outputs || !outputs[0] || !outputs[1] || n <= 0) return;
    auto& plugin = instance(effect);
    if constexpr (sender) send(plugin, inputs, outputs, n);
    else receive(plugin, outputs, n);
}

[[maybe_unused]] intptr_t dispatch(AEffect* effect, int32_t op, int32_t, intptr_t value, void* out, float) {
    auto& plugin = instance(effect);
    switch (op) {
    case 0: return 1;
    case 1: delete &plugin; return 1;
    case 5: if (out) std::strcpy(static_cast<char*>(out), "Stereo"); return 1;
    case 6: if (out) *static_cast<char*>(out) = 0; return 1;
    case 7: if (out) std::strcpy(static_cast<char*>(out), plugin.live.load() ? "ACTIVE" : "WAIT"); return 1;
    case 8: if (out) std::strcpy(static_cast<char*>(out), "LINK"); return 1;
    case 10: return 1;
    case 11: return 1;
    case 12:
        plugin.activate(value != 0);
        return 1;
    case 25: return sender ? 0 : 1;
    case 35: return sender ? 1 : 2;
    case 45: case 48: if (out) std::strcpy(static_cast<char*>(out), name); return 1;
    case 47: if (out) std::strcpy(static_cast<char*>(out), "Pryonix"); return 1;
    case 49: return version;
    case 51: return !sender && out && std::strcmp(static_cast<const char*>(out), "receiveVstMidiEvent")==0 ? 1 : 0;
    case 58: return 2400;
    default: return 0;
    }
}
}

#if defined(SNOW_BRIDGE_EMBEDDED)
namespace SnowAudioBridge {
static_assert(!sender);
struct Receiver::State { Plugin plugin; };

Receiver::Receiver() : state_(new State) {}
Receiver::~Receiver() {
    delete state_;
}

void Receiver::activate(bool enabled) {
    state_->plugin.activate(enabled);
}

void Receiver::reconnect() { state_->plugin.reconnect(); }

StereoPeak Receiver::process(float** monitorOut, int32_t frames) {
    if (frames <= 0 || (monitorOut && (!monitorOut[0] || !monitorOut[1]))) return {};
    auto& plugin = state_->plugin;
    if(plugin.gate.test_and_set(std::memory_order_acquire)){
        silence(monitorOut,frames);
        return {};
    }
    const auto peak=receive(plugin, monitorOut, frames);
    plugin.gate.clear(std::memory_order_release);
    return peak;
}
}
#else
extern "C" __attribute__((visibility("default"))) AEffect* VSTPluginMain(audioMasterCallback host) {
    if (!host) return nullptr;
    auto* plugin = new (std::nothrow) Plugin;
    if (!plugin) return nullptr;
    auto& effect = plugin->effect;
    effect.magic = 0x56737450;
    effect.dispatcher = dispatch;
    effect.processReplacing = process;
    effect.process = process;
    effect.setParameter = [](AEffect*, int32_t, float) {};
    effect.getParameter = [](AEffect* f, int32_t) { return instance(f).live.load() ? 1.f : 0.f; };
    effect.numPrograms = effect.numParams = 1;
    effect.numInputs = sender ? 2 : 0;
    effect.numOutputs = 2;
    effect.flags = (1 << 4) | (sender ? 0 : 1 << 8);
    effect.object = plugin;
    effect.uniqueID = uid;
    effect.version = version;
    effect.ioRatio = 1.f;
    return &effect;
}
#endif

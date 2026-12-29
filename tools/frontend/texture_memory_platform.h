// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <mach/mach.h>
#include <sys/sysctl.h>
#if TARGET_OS_IPHONE
#include <os/proc.h>
#endif
#elif defined(__ANDROID__)
#include <fstream>
#include <string>
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

namespace RetunedFrontend {
inline constexpr uint64_t MiB = 1024ULL * 1024;
inline constexpr uint64_t GiB = 1024ULL * MiB;
struct TextureBudgets { uint64_t Decoded, Uploaded; };

inline TextureBudgets SelectMobileTextureBudgets(uint64_t physical, uint64_t processAllowance) {
    // Textures share memory with the title, render targets, shaders and OS.
    const uint64_t physicalShare = physical ? physical / 2 : 2 * GiB;
    const uint64_t usable = std::min(physicalShare,
                                    processAllowance ? processAllowance : physicalShare);
    if (usable < 3 * GiB / 2) return {96 * MiB, 128 * MiB};
    if (usable < 2 * GiB) return {96 * MiB, 192 * MiB};
    if (usable < 3 * GiB) return {128 * MiB, 256 * MiB};
    if (usable < 5 * GiB) return {192 * MiB, 384 * MiB};
    return {256 * MiB, 512 * MiB};
}
inline TextureBudgets SelectAndroidTextureBudgets(uint64_t physical, uint64_t available) {
    // High-memory Android devices can retain full-size replacement atlases.
    // Bound the combined CPU/GPU caches by both RAM and current headroom.
    if (physical < 6 * GiB) return SelectMobileTextureBudgets(physical, 0);
    uint64_t total = std::min(physical / 4, 4 * GiB);
    if (available != std::numeric_limits<uint64_t>::max())
        total = std::min(total, available / 3);
    if (total < 384 * MiB) return {96 * MiB, 192 * MiB};
    return {total / 3, total - total / 3};
}
// CPU and GPU share physical memory on Apple Silicon. Keep both caches together
// below one eighth of RAM; available memory may reduce this further at launch.
inline TextureBudgets SelectDesktopTextureBudgets(uint64_t physical, uint64_t available) {
    const uint64_t ram = physical ? physical : 8 * GiB;
    uint64_t total = std::clamp(ram / 8, 512 * MiB, 4 * GiB);
    if (available != std::numeric_limits<uint64_t>::max())
        total = std::min(total, std::max(256 * MiB, available / 4));
    return {total / 2, total / 2};
}
inline uint64_t TextureDecodeLimit(uint64_t decodedBudget, bool interfaceTexture) {
    return interfaceTexture ? decodedBudget : decodedBudget - 64 * MiB;
}
inline std::atomic<bool> AndroidAdaptiveTextureMemory{true};
inline void SetAdaptiveTextureMemory(bool enabled) {
    AndroidAdaptiveTextureMemory.store(enabled);
}
inline bool LimitTextureMemory() {
#if defined(__ANDROID__)
    return AndroidAdaptiveTextureMemory.load();
#elif defined(__APPLE__) && !TARGET_OS_IPHONE
    return AndroidAdaptiveTextureMemory.load();
#elif defined(__APPLE__)
    return true;
#else
    return false;
#endif
}
struct TextureMemorySnapshot {
    uint64_t Physical = 0, Allowance = 0, Process = 0;
    uint64_t Available = std::numeric_limits<uint64_t>::max();
    bool ExpandedTelevisionHardware = false;
};

inline constexpr TextureBudgets TelevisionBaseBudgets{128 * MiB, 256 * MiB};
inline constexpr uint64_t TelevisionMemoryReserve = 768 * MiB;

inline TextureBudgets SelectTelevisionTextureBudgets(const TextureMemorySnapshot& memory,
                                                     uint64_t residentTextures = 0) {
    if (!memory.ExpandedTelevisionHardware || memory.Physical < 7 * GiB ||
        memory.Allowance < 2304 * MiB || !memory.Process ||
        memory.Available == std::numeric_limits<uint64_t>::max())
        return TelevisionBaseBudgets;

    // Include resident textures when measuring available cache capacity, so a
    // healthy cache does not shrink merely because it is filling up.
    const uint64_t reclaimable = std::min({residentTextures, memory.Process, memory.Allowance});
    const uint64_t headroom = memory.Available >= memory.Allowance - reclaimable ?
        memory.Allowance : memory.Available + reclaimable;
    if (memory.Available < 512 * MiB || headroom <= TelevisionMemoryReserve)
        return TelevisionBaseBudgets;

    const uint64_t total = std::min({memory.Physical / 4, memory.Allowance / 3,
                                    (headroom - TelevisionMemoryReserve) / 2});
    // Decoded materials have their own half-budget in addition to replacements.
    const auto aligned = [](uint64_t bytes) { return bytes / (64 * MiB) * (64 * MiB); };
    return {std::max(TelevisionBaseBudgets.Decoded, aligned(total / 3)),
            std::max(TelevisionBaseBudgets.Uploaded, aligned(total / 2))};
}

inline bool ExpandedTelevisionHardware() {
#if defined(__APPLE__) && TARGET_OS_TV && !TARGET_OS_SIMULATOR
    static const bool supported = [] {
        if (!__builtin_available(tvOS 27.3, *)) return false;
        char model[64]{};
        size_t length = sizeof(model);
        return sysctlbyname("hw.machine", model, &length, nullptr, 0) == 0 &&
               length < sizeof(model) && std::strcmp(model, "AppleTV18,1") == 0;
    }();
    return supported;
#else
    return false;
#endif
}

inline TextureMemorySnapshot ReadTextureMemorySnapshot() {
    TextureMemorySnapshot result;
#if defined(__APPLE__)
    size_t length = sizeof(result.Physical);
    if (sysctlbyname("hw.memsize", &result.Physical, &length, nullptr, 0) != 0) result.Physical = 0;
#if TARGET_OS_IPHONE
    result.Available = os_proc_available_memory();
#else
    vm_statistics64_data_t vm{};
    mach_msg_type_number_t vmCount = HOST_VM_INFO64_COUNT;
    vm_size_t pageSize = 0;
    const mach_port_t host = mach_host_self();
    if (host_page_size(host, &pageSize) == KERN_SUCCESS &&
        host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &vmCount) == KERN_SUCCESS)
        result.Available = (uint64_t(vm.free_count) + vm.inactive_count) * pageSize;
    mach_port_deallocate(mach_task_self(), host);
#endif
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
        result.Process = info.phys_footprint;
    if (result.Available != std::numeric_limits<uint64_t>::max() &&
        result.Process <= std::numeric_limits<uint64_t>::max() - result.Available)
        result.Allowance = result.Process + result.Available;
    result.ExpandedTelevisionHardware = ExpandedTelevisionHardware();
#elif defined(__ANDROID__)
    struct sysinfo info{};
    if (sysinfo(&info) == 0) result.Physical = uint64_t(info.totalram) * info.mem_unit;
    std::ifstream memory("/proc/meminfo");
    std::string key, rest;
    uint64_t value;
    while (memory >> key >> value) {
        if (key == "MemAvailable:") { result.Available = value * 1024; break; }
        std::getline(memory, rest);
    }
    std::ifstream process("/proc/self/statm");
    uint64_t pages = 0, resident = 0;
    const auto pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize > 0 && process >> pages >> resident) result.Process = resident * uint64_t(pageSize);
#endif
    return result;
}
struct TextureBudgetState {
    std::atomic<uint64_t> Decoded{128 * MiB}, Uploaded{256 * MiB};
    std::atomic<uint64_t> Available{std::numeric_limits<uint64_t>::max()};
    TextureBudgetState() {
        const auto memory = ReadTextureMemorySnapshot();
        Available.store(memory.Available);
#if defined(__APPLE__) && TARGET_OS_TV
        const auto budget = SelectTelevisionTextureBudgets(memory);
#elif defined(__APPLE__) && !TARGET_OS_IPHONE
        const auto budget = SelectDesktopTextureBudgets(memory.Physical, memory.Available);
#elif defined(__ANDROID__)
        const auto budget = SelectAndroidTextureBudgets(memory.Physical, memory.Available);
#elif defined(__APPLE__)
        const auto budget = SelectMobileTextureBudgets(memory.Physical, memory.Allowance);
#else
        const auto budget = TelevisionBaseBudgets;
#endif
        Decoded.store(budget.Decoded);
        Uploaded.store(budget.Uploaded);
    }
};
inline TextureBudgetState& TextureBudgetConfiguration() {
    static TextureBudgetState state;
    return state;
}
inline uint64_t DecodedTextureBudget() { return TextureBudgetConfiguration().Decoded.load(); }
inline uint64_t UploadedTextureBudget() { return TextureBudgetConfiguration().Uploaded.load(); }
inline void RefreshTextureMemoryBudget(uint64_t frame, uint64_t residentTextures = 0) {
    if (!LimitTextureMemory() || frame % 120) return;
    const auto memory = ReadTextureMemorySnapshot();
    auto& state = TextureBudgetConfiguration();
    state.Available.store(memory.Available);
#if defined(__APPLE__) && TARGET_OS_TV
    const auto budget = SelectTelevisionTextureBudgets(memory, residentTextures);
    state.Decoded.store(budget.Decoded);
    state.Uploaded.store(budget.Uploaded);
    return;
#else
    (void)residentTextures;
#endif
    const uint64_t threshold = std::clamp(memory.Physical / 16, 192 * MiB, 512 * MiB);
    if (memory.Available < threshold) {
        // Shrink once under pressure; grow again only on the next app launch.
#if defined(__APPLE__) && !TARGET_OS_IPHONE
        state.Decoded.store(std::min(state.Decoded.load(), 256 * MiB));
        state.Uploaded.store(std::min(state.Uploaded.load(), 256 * MiB));
        return;
#endif
        state.Decoded.store(std::min(state.Decoded.load(), 96 * MiB));
        state.Uploaded.store(std::min(state.Uploaded.load(), 192 * MiB));
    }
}
inline bool HasTextureAllocationHeadroom(uint64_t requested) {
    if (!LimitTextureMemory()) return true;
#if defined(__APPLE__) && TARGET_OS_TV
    if (!ExpandedTelevisionHardware()) return true;
    const auto available = os_proc_available_memory();
    return available >= 384 * MiB && requested <= available - 384 * MiB;
#else
    uint64_t available = TextureBudgetConfiguration().Available.load();
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // The per-process limit can change at any time; query it for each upload.
    available = os_proc_available_memory();
#endif
    return available >= 128 * MiB && requested <= available - 128 * MiB;
#endif
}
}

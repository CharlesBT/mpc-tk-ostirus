#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <string>

namespace tk_data
{
namespace fs = std::filesystem;

struct Entry
{
    fs::path source;
    fs::path destination;
};

inline bool sameContents(const fs::path& left, const fs::path& right)
{
    std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
    std::array<char, 8192> x{}, y{};
    while (a && b)
    {
        a.read(x.data(), x.size());
        b.read(y.data(), y.size());
        if (a.gcount() != b.gcount() || !std::equal(x.data(), x.data() + a.gcount(), y.data()))
            return false;
    }
    return a.eof() && b.eof() && !a.bad() && !b.bad();
}

inline bool copyMissing(const fs::path& source, const fs::path& destination, const fs::path& staging)
{
    std::error_code error;
    if (fs::exists(destination, error))
    {
        if (!fs::is_regular_file(destination, error)) return false;
        if (!sameContents(source, destination))
            std::fprintf(stderr, "TK data migration conflict: keeping %s and %s\n",
                         source.string().c_str(), destination.string().c_str());
        return true;
    }
    if (error) return false;

    fs::create_directories(destination.parent_path(), error);
    if (error) return false;
    const auto pending = staging / "file";
    fs::copy_file(source, pending, fs::copy_options::overwrite_existing, error);
    if (error || !sameContents(source, pending)) return false;
    // The host serializes migration below. Recheck before promotion if a user copied a file in.
    if (fs::exists(destination, error))
        return copyMissing(source, destination, staging);
    if (error) return false;
    fs::rename(pending, destination, error);
    return !error;
}

// One marker per legacy layout. Once copied, a deleted favourite must stay deleted
// even while the old installation remains available for rollback.
inline bool migrate(const fs::path& legacy, const fs::path& primary, const char* marker,
                    std::initializer_list<Entry> entries)
{
    static std::mutex mutex;
    const std::lock_guard<std::mutex> lock(mutex);
    std::error_code error;
    if (fs::is_regular_file(primary / marker, error)) return true;
    bool present = false;
    for (const auto& entry : entries)
    {
        if (fs::exists(legacy / entry.source, error)) present = true;
        if (error) return false;
    }
    if (!present) return true;

    fs::create_directories(primary, error);
    if (error) return false;
    const auto staging = primary / (".layout-copy-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(staging, error)) return false;

    bool complete = true;
    bool foundData = false;
    for (const auto& entry : entries)
    {
        const auto source = legacy / entry.source;
        const auto destination = primary / entry.destination;
        if (!fs::exists(source, error))
        {
            complete &= !error;
            continue;
        }
        if (fs::is_regular_file(source, error))
        {
            foundData = true;
            complete &= copyMissing(source, destination, staging);
            continue;
        }
        if (!fs::is_directory(source, error))
        {
            complete = false;
            continue;
        }
        for (fs::recursive_directory_iterator item(source, error), end; !error && item != end; item.increment(error))
        {
            const auto leaf = item->path().filename().string();
            std::error_code statusError;
            if (item->is_regular_file(statusError) && !item->is_symlink(statusError) &&
                leaf.rfind("PUT_", 0) != 0 && leaf != "README.txt" && leaf != "readme.txt")
            {
                foundData = true;
                complete &= copyMissing(item->path(), destination / item->path().lexically_relative(source), staging);
            }
            complete &= !statusError;
        }
        complete &= !error;
    }

    if (complete && foundData)
    {
        std::ofstream record(primary / marker, std::ios::binary | std::ios::app);
        record.close();
        complete = !record.fail();
    }
    fs::remove(staging / "file", error);
    fs::remove(staging, error);
    if (!complete)
        std::fprintf(stderr, "TK data migration incomplete: %s to %s\n",
                     legacy.string().c_str(), primary.string().c_str());
    return complete;
}

inline std::string instrumentData(const fs::path& folder, const char* slug)
{
    const auto primary = folder / slug;
    const auto legacy = folder / "VST" / slug;
    if (!migrate(legacy, primary, ".migrated-vst-layout",
                 {{"roms", "roms"}, {"banks", "banks"}, {"favourites.dat", "favourites.dat"}}))
        return legacy.string();
    return primary.string();
}
} // namespace tk_data

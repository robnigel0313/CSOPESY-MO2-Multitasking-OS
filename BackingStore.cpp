#include "BackingStore.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

BackingStore::BackingStore(const std::string& filename)
    : filename(filename) {
}

std::size_t BackingStore::PageKeyHash::operator()(
    const PageKey& key
) const {
    const std::size_t h1 = std::hash<int>{}(key.pid);
    const std::size_t h2 =
        std::hash<std::uint64_t>{}(key.virtualPage);

    return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6U) + (h1 >> 2U));
}

bool BackingStore::loadFile() {
    std::ifstream input(filename);

    if (!input.is_open()) {
        std::error_code error;
        const bool exists = std::filesystem::exists(filename, error);

        if (error || exists) {
            return false;
        }

        // A missing file is normal before the first eviction.
        storedPages.clear();
        return true;
    }

    PageMap loadedPages;
    std::string line;

    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }

        std::istringstream stream(line);

        int pid;
        std::uint64_t page;
        std::uint64_t size64;
        std::string hexData;
        std::string extra;

        if (!(stream >> pid >> page >> size64 >> hexData)) {
            return false;
        }

        if (stream >> extra) {
            return false;
        }

        if (size64 >
            static_cast<std::uint64_t>(
                std::numeric_limits<std::size_t>::max() / 2)) {
            return false;
        }

        const std::size_t size =
            static_cast<std::size_t>(size64);

        if (hexData.size() != size * 2) {
            return false;
        }

        std::vector<std::uint8_t> data;
        data.reserve(size);

        try {
            for (std::size_t i = 0; i < hexData.size(); i += 2) {
                std::size_t parsed = 0;

                unsigned long value =
                    std::stoul(hexData.substr(i, 2), &parsed, 16);

                if (parsed != 2 || value > 255) {
                    return false;
                }

                data.push_back(static_cast<std::uint8_t>(value));
            }
        } catch (...) {
            return false;
        }

        loadedPages[{pid, page}] = std::move(data);
    }

    if (input.bad()) {
        return false;
    }

    // Only replace the existing map after the entire file is valid.
    storedPages.swap(loadedPages);
    return true;
}

bool BackingStore::writeFile(const PageMap& pages) const {
    const std::string temporaryFile = filename + ".tmp";

    {
        std::ofstream output(
            temporaryFile,
            std::ios::out | std::ios::trunc
        );

        if (!output.is_open()) {
            return false;
        }

        output << "# CSOPESY MO2 backing store\n";
        output << "# PID PAGE SIZE DATA_HEX\n";

        // Sort entries for readable, deterministic output.
        using Record =
            std::pair<PageKey, const std::vector<std::uint8_t>*>;

        std::vector<Record> records;
        records.reserve(pages.size());

        for (const auto& entry : pages) {
            records.push_back({entry.first, &entry.second});
        }

        std::sort(
            records.begin(),
            records.end(),
            [](const Record& a, const Record& b) {
                if (a.first.pid != b.first.pid) {
                    return a.first.pid < b.first.pid;
                }

                return a.first.virtualPage < b.first.virtualPage;
            }
        );

        for (const auto& record : records) {
            output << record.first.pid << ' '
                   << record.first.virtualPage << ' '
                   << record.second->size() << ' ';

            output << std::hex << std::setfill('0');

            for (std::uint8_t byte : *record.second) {
                output << std::setw(2)
                       << static_cast<unsigned int>(byte);
            }

            output << std::dec << '\n';
        }

        output.flush();

        if (!output.good()) {
            output.close();
            std::remove(temporaryFile.c_str());
            return false;
        }
    }

#ifdef _WIN32
    // Replace the existing file without deleting it first.
    if (!MoveFileExA(
            temporaryFile.c_str(),
            filename.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
        )) {
        std::remove(temporaryFile.c_str());
        return false;
    }
#else
    if (std::rename(
            temporaryFile.c_str(),
            filename.c_str()
        ) != 0) {
        std::remove(temporaryFile.c_str());
        return false;
    }
#endif

    return true;
}

bool BackingStore::savePage(
    int pid,
    std::uint64_t virtualPage,
    const std::vector<std::uint8_t>& data
) {
    if (!loadFile()) {
        return false;
    }

    PageMap updatedPages = storedPages;
    updatedPages[{pid, virtualPage}] = data;

    if (!writeFile(updatedPages)) {
        return false;
    }

    storedPages.swap(updatedPages);
    return true;
}

BackingStoreLoadStatus BackingStore::loadPage(
    int pid,
    std::uint64_t virtualPage,
    std::vector<std::uint8_t>& data
) {
    if (!loadFile()) {
        return BackingStoreLoadStatus::IO_ERROR;
    }

    auto it = storedPages.find({pid, virtualPage});

    if (it == storedPages.end()) {
        return BackingStoreLoadStatus::NOT_FOUND;
    }

    data = it->second;
    return BackingStoreLoadStatus::FOUND;
}

bool BackingStore::erasePage(
    int pid,
    std::uint64_t virtualPage
) {
    if (!loadFile()) {
        return false;
    }

    PageMap updatedPages = storedPages;

    auto it = updatedPages.find({pid, virtualPage});

    if (it == updatedPages.end()) {
        return true;
    }

    updatedPages.erase(it);

    if (!writeFile(updatedPages)) {
        return false;
    }

    storedPages.swap(updatedPages);
    return true;
}

bool BackingStore::eraseProcess(int pid) {
    if (!loadFile()) {
        return false;
    }

    PageMap updatedPages = storedPages;

    for (auto it = updatedPages.begin();
         it != updatedPages.end();) {

        if (it->first.pid == pid) {
            it = updatedPages.erase(it);
        } else {
            ++it;
        }
    }

    if (!writeFile(updatedPages)) {
        return false;
    }

    storedPages.swap(updatedPages);
    return true;
}

bool BackingStore::clear() {
    PageMap emptyPages;

    if (!writeFile(emptyPages)) {
        return false;
    }

    storedPages.clear();
    return true;
}

const std::string& BackingStore::getFilename() const {
    return filename;
}
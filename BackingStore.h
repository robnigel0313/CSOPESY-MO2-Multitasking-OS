#ifndef BACKING_STORE_H
#define BACKING_STORE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

enum class BackingStoreLoadStatus {
    FOUND,
    NOT_FOUND,
    IO_ERROR
};

class BackingStore {
public:
    explicit BackingStore(
        const std::string& filename = "csopesy-backing-store.txt"
    );

    bool savePage(
        int pid,
        std::uint64_t virtualPage,
        const std::vector<std::uint8_t>& data
    );

    BackingStoreLoadStatus loadPage(
        int pid,
        std::uint64_t virtualPage,
        std::vector<std::uint8_t>& data
    );

    bool erasePage(int pid, std::uint64_t virtualPage);
    bool eraseProcess(int pid);
    bool clear();

    const std::string& getFilename() const;

private:
    struct PageKey {
        int pid;
        std::uint64_t virtualPage;

        bool operator==(const PageKey& other) const {
            return pid == other.pid &&
                   virtualPage == other.virtualPage;
        }
    };

    struct PageKeyHash {
        std::size_t operator()(const PageKey& key) const;
    };

    using PageMap =
        std::unordered_map<PageKey, std::vector<std::uint8_t>, PageKeyHash>;

    std::string filename;
    PageMap storedPages;

    bool loadFile();
    bool writeFile(const PageMap& pages) const;
};

#endif

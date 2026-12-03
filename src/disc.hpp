#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace emups1 {

// CD-ROM disc image: BIN/CUE (raw 2352-byte sectors) or plain ISO (2048).
class Disc {
public:
    static constexpr uint32_t kRawSector = 2352;
    static constexpr uint32_t kDataOffset = 24;  // Mode2 Form1 user data
    static constexpr uint32_t kUserSize = 2048;

    Disc() = default;
    ~Disc();
    Disc(const Disc&) = delete;
    Disc& operator=(const Disc&) = delete;

    bool open(const std::string& path);
    void close();
    bool opened() const { return !tracks_.empty(); }

    int first_track() const { return tracks_.empty() ? 1 : tracks_.front().number; }
    int last_track() const { return tracks_.empty() ? 1 : tracks_.back().number; }

    bool track_msf(int track, uint8_t& mm, uint8_t& ss, uint8_t& ff) const;

    bool read_raw(uint32_t lba, uint8_t out[kRawSector]);
    bool read_user(uint32_t lba, uint8_t out[kUserSize]);

    static void lba_to_msf(uint32_t lba, uint8_t& mm, uint8_t& ss, uint8_t& ff);
    static uint32_t msf_to_lba(uint32_t mm, uint32_t ss, uint32_t ff);
    static uint8_t bcd_to_bin(uint8_t v);

private:
    struct FileEntry {
        std::string path;
        uint32_t sector_size = kRawSector;
        uint32_t sector_count = 0;
    };
    struct Track {
        int number = 1;
        uint32_t start_lba = 0;
        uint32_t file_index = 0;
        uint32_t file_start_sector = 0;
    };

    bool open_cue(const std::string& path);
    bool open_single(const std::string& path);
    std::FILE* file_for(uint32_t index) const;
    bool read_at(uint32_t file_index, uint32_t file_sector, uint8_t* out, uint32_t size);

    std::vector<FileEntry> files_;
    std::vector<Track> tracks_;
    mutable std::FILE* cached_ = nullptr;
    mutable uint32_t cached_index_ = 0;
};

}  // namespace emups1

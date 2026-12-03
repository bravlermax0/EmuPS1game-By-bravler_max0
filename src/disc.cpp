#include "disc.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>

#include "log.hpp"

namespace emups1 {

namespace {

std::string lower_ext(const std::string& path) {
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos) {
        return {};
    }
    std::string ext = path.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

// "mm:ss:ff" -> absolute sectors
uint32_t cue_time_to_sectors(const std::string& s) {
    int mm = 0, ss = 0, ff = 0;
    if (std::sscanf(s.c_str(), "%d:%d:%d", &mm, &ss, &ff) != 3) {
        return 0;
    }
    return static_cast<uint32_t>(mm * 60 + ss) * 75u + static_cast<uint32_t>(ff);
}

}  // namespace

Disc::~Disc() {
    close();
}

void Disc::close() {
    if (cached_ != nullptr) {
        std::fclose(cached_);
        cached_ = nullptr;
    }
    cached_index_ = 0;
    files_.clear();
    tracks_.clear();
}

bool Disc::open(const std::string& path) {
    close();
    const std::string ext = lower_ext(path);
    const bool ok = ext == "cue" ? open_cue(path) : open_single(path);
    if (!ok) {
        close();
        return false;
    }
    return true;
}

bool Disc::open_single(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fclose(f);
    if (size <= 0) {
        return false;
    }

    FileEntry entry;
    entry.path = path;
    if (static_cast<uint64_t>(size) % kRawSector == 0) {
        entry.sector_size = kRawSector;
    } else if (static_cast<uint64_t>(size) % kUserSize == 0) {
        entry.sector_size = kUserSize;
    } else {
        LOG_WARN("DISC", "unsupported image size %ld: %s", size, path.c_str());
        return false;
    }
    entry.sector_count = static_cast<uint32_t>(static_cast<uint64_t>(size) / entry.sector_size);
    files_.push_back(entry);

    Track t;
    t.number = 1;
    tracks_.push_back(t);
    LOG_INFO("DISC", "opened single image %s (%u sectors, %u bytes/sector)", path.c_str(),
             entry.sector_count, entry.sector_size);
    return true;
}

bool Disc::open_cue(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    std::string content;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        content.append(buf, n);
    }
    std::fclose(f);

    std::filesystem::path base(path);
    const std::string dir = base.parent_path().string();
    const std::string default_bin = (base.parent_path() / (base.stem().string() + ".bin")).string();

    int current_file = -1;
    int pending_track = 0;
    bool pending = false;

    size_t pos = 0;
    while (pos <= content.size()) {
        size_t eol = content.find('\n', pos);
        if (eol == std::string::npos) {
            eol = content.size();
        }
        std::string line = content.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t first = line.find_first_not_of(" \t");
        line = (first == std::string::npos) ? std::string() : line.substr(first);

        if (line.rfind("FILE", 0) == 0) {
            const size_t q1 = line.find('"');
            const size_t q2 = line.find('"', q1 == std::string::npos ? 0 : q1 + 1);
            std::string name;
            if (q1 != std::string::npos && q2 != std::string::npos) {
                name = line.substr(q1 + 1, q2 - q1 - 1);
            } else {
                const size_t sp = line.find(' ');
                if (sp != std::string::npos) {
                    name = line.substr(sp + 1);
                    const size_t sp2 = name.find(' ');
                    if (sp2 != std::string::npos) {
                        name.resize(sp2);
                    }
                }
            }
            if (name.empty()) {
                name = default_bin;
            }
            if (!name.empty() && !dir.empty() && name[0] != '/' &&
                name.find(':') == std::string::npos) {
                name = dir + "/" + name;
            }
            FileEntry entry;
            entry.path = name;
            current_file = static_cast<int>(files_.size());
            files_.push_back(entry);
        } else if (line.rfind("TRACK", 0) == 0) {
            int num = 0;
            char mode[32] = {0};
            if (std::sscanf(line.c_str(), "TRACK %d %31s", &num, mode) >= 1 && current_file >= 0) {
                pending_track = num;
                pending = true;
                if (std::strstr(mode, "2048") != nullptr) {
                    files_[static_cast<size_t>(current_file)].sector_size = kUserSize;
                } else {
                    files_[static_cast<size_t>(current_file)].sector_size = kRawSector;
                }
            }
        } else if (line.rfind("INDEX 01", 0) == 0 || line.rfind("INDEX 1 ", 0) == 0) {
            if (!pending || current_file < 0) {
                continue;
            }
            const size_t sp = line.find(' ', 6);
            if (sp == std::string::npos) {
                continue;
            }
            const uint32_t rel = cue_time_to_sectors(line.substr(sp + 1));
            Track t;
            t.number = pending_track;
            t.file_index = static_cast<uint32_t>(current_file);
            t.file_start_sector = rel;
            t.start_lba = 0;  // resolved in the second pass below
            tracks_.push_back(t);
            LOG_DEBUG("DISC", "track %u file=%d rel_sector=%u", t.number, current_file, rel);
            pending = false;
        }
    }

    for (auto& fe : files_) {
        std::FILE* tf = std::fopen(fe.path.c_str(), "rb");
        if (tf == nullptr) {
            LOG_WARN("DISC", "CUE references missing file: %s", fe.path.c_str());
            return false;
        }
        std::fseek(tf, 0, SEEK_END);
        const long size = std::ftell(tf);
        std::fclose(tf);
        if (size <= 0) {
            return false;
        }
        fe.sector_count = static_cast<uint32_t>(static_cast<uint64_t>(size) / fe.sector_size);
    }

    uint32_t global = 0;
    uint32_t prev_file = 0xFFFFFFFFu;
    uint32_t prev_file_first = 0;
    for (auto& t : tracks_) {
        if (t.file_index != prev_file) {
            if (prev_file != 0xFFFFFFFFu) {
                global += files_[prev_file].sector_count - prev_file_first;
            }
            prev_file = t.file_index;
            prev_file_first = t.file_start_sector;
            t.start_lba = global;
        } else {
            t.start_lba = global + (t.file_start_sector - prev_file_first);
        }
    }
    LOG_INFO("DISC", "opened CUE %s: %zu track(s), %zu file(s)", path.c_str(), tracks_.size(),
             files_.size());
    for (const Track& t : tracks_) {
        LOG_INFO("DISC", "track %u starts at lba %u", t.number, t.start_lba);
    }
    return !tracks_.empty();
}

void Disc::lba_to_msf(uint32_t lba, uint8_t& mm, uint8_t& ss, uint8_t& ff) {
    const uint32_t abs = lba + 150;
    mm = static_cast<uint8_t>(abs / 75 / 60);
    ss = static_cast<uint8_t>((abs / 75) % 60);
    ff = static_cast<uint8_t>(abs % 75);
}

uint32_t Disc::msf_to_lba(uint32_t mm, uint32_t ss, uint32_t ff) {
    return (mm * 60u + ss) * 75u + ff - 150u;
}

uint8_t Disc::bcd_to_bin(uint8_t v) {
    return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0Fu));
}

bool Disc::track_msf(int track, uint8_t& mm, uint8_t& ss, uint8_t& ff) const {
    for (const Track& t : tracks_) {
        if (t.number == track) {
            lba_to_msf(t.start_lba, mm, ss, ff);
            return true;
        }
    }
    return false;
}

std::FILE* Disc::file_for(uint32_t index) const {
    if (cached_ != nullptr && cached_index_ == index) {
        return cached_;
    }
    if (cached_ != nullptr) {
        std::fclose(cached_);
        cached_ = nullptr;
    }
    cached_ = std::fopen(files_[index].path.c_str(), "rb");
    cached_index_ = index;
    return cached_;
}

bool Disc::read_at(uint32_t file_index, uint32_t file_sector, uint8_t* out, uint32_t size) {
    if (file_index >= files_.size()) {
        return false;
    }
    const FileEntry& fe = files_[file_index];
    std::FILE* f = file_for(file_index);
    if (f == nullptr) {
        return false;
    }
    if (std::fseek(f, static_cast<long>(static_cast<uint64_t>(file_sector) * fe.sector_size),
                   SEEK_SET) != 0) {
        return false;
    }
    return std::fread(out, 1, size, f) == size;
}

bool Disc::read_raw(uint32_t lba, uint8_t out[kRawSector]) {
    const Track* t = nullptr;
    for (size_t i = 0; i < tracks_.size(); ++i) {
        if (lba >= tracks_[i].start_lba &&
            (i + 1 == tracks_.size() || lba < tracks_[i + 1].start_lba)) {
            t = &tracks_[i];
            break;
        }
    }
    if (t == nullptr) {
        LOG_WARN("DISC", "read_raw: lba %u beyond last track", lba);
        std::memset(out, 0, kRawSector);
        return false;
    }
    const uint32_t file_sector = t->file_start_sector + (lba - t->start_lba);
    const FileEntry& fe = files_[t->file_index];
    if (file_sector >= fe.sector_count) {
        LOG_WARN("DISC", "read_raw: lba %u maps past end of file (sector %u of %u)", lba,
                 file_sector, fe.sector_count);
        std::memset(out, 0, kRawSector);
        return false;
    }

    if (fe.sector_size == kRawSector) {
        return read_at(t->file_index, file_sector, out, kRawSector);
    }
    std::memset(out, 0, kRawSector);
    out[0] = 0x00;
    std::memset(out + 1, 0xFF, 10);
    out[11] = 0x00;
    uint8_t mm = 0, ss = 0, ff = 0;
    lba_to_msf(lba, mm, ss, ff);
    out[12] = mm;
    out[13] = ss;
    out[14] = ff;
    out[15] = 0x02;
    return read_at(t->file_index, file_sector, out + kDataOffset, kUserSize);
}

bool Disc::read_user(uint32_t lba, uint8_t out[kUserSize]) {
    uint8_t raw[kRawSector];
    if (!read_raw(lba, raw)) {
        std::memset(out, 0, kUserSize);
        return false;
    }
    std::memcpy(out, raw + kDataOffset, kUserSize);
    return true;
}

}  // namespace emups1

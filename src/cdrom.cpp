#include "cdrom.hpp"

#include "hardware.hpp"
#include "log.hpp"

#include <cstdio>
#include <cstring>

namespace emups1 {

namespace {

constexpr uint32_t kIrqCdrom = 1u << 2;

uint8_t to_bcd(uint8_t v) {
    return static_cast<uint8_t>(((v / 10) << 4) | (v % 10));
}

}  // namespace

void CDROM::reset() {
    index_ = 0;
    mode_ = 0;
    int_flags_ = 0;
    int_enable_ = 0x1F;
    params_.clear();
    response_.clear();
    reading_ = false;
    data_ready_ = false;
    data_pos_ = 0;
    cur_lba_ = 0;
    cycle_acc_ = 0;
    pending_int_ = 0;
    std::memset(sector_, 0, sizeof(sector_));
}

uint8_t CDROM::make_stat() const {
    uint8_t s = 0x02;  // spindle motor on
    if (reading_) {
        s |= 0x20;
    }
    return s;
}

void CDROM::set_int(int n) {
    if (n <= 0) {
        return;
    }
    int_flags_ |= static_cast<uint8_t>(1u << (n - 1));
    if (hw != nullptr) {
        hw->raise_irq(kIrqCdrom);
    }
}

void CDROM::respond(const uint8_t* bytes, int n, int int_num) {
    for (int i = 0; i < n; ++i) {
        response_.push_back(bytes[i]);
    }
    if (n > 0) {
        char hex[128] = {0};
        int off = 0;
        for (int i = 0; i < n && off < static_cast<int>(sizeof(hex)) - 4; ++i) {
            off += std::snprintf(hex + off, sizeof(hex) - static_cast<size_t>(off), "%02X ",
                                 bytes[i]);
        }
        LOG_DEBUG("CDROM", "response INT%d [%s]", int_num, hex);
    }
    set_int(int_num);
}

void CDROM::stat_response(int int_num) {
    const uint8_t s = make_stat();
    respond(&s, 1, int_num);
}

int CDROM::param_count(uint8_t cmd) {
    switch (cmd) {
        case 0x02: return 3;  // Setloc
        case 0x0D: return 2;  // Setfilter
        case 0x0E: return 1;  // Setmode
        case 0x14: return 1;  // GetTD
        case 0x19: return 1;  // Test
        default: return 0;
    }
}

uint8_t CDROM::read_reg(uint8_t reg) {
    switch (reg & 3) {
        case 0: {  // status
            uint8_t s = index_ & 3;
            if (params_.empty()) {
                s |= 0x08;
            }
            s |= 0x10;
            if (!response_.empty()) {
                s |= 0x20;
            }
            if (data_ready_) {
                s |= 0x40;
            }
            return s;
        }
        case 1: {  // response FIFO
            if (response_.empty()) {
                return 0;
            }
            const uint8_t v = response_.front();
            response_.pop_front();
            return v;
        }
        case 2: {  // data FIFO
            if (!data_ready_) {
                return 0;
            }
            const uint8_t v = sector_[Disc::kDataOffset + data_pos_];
            if (++data_pos_ >= Disc::kUserSize) {
                data_ready_ = false;
                data_pos_ = 0;
            }
            return v;
        }
        default:  // interrupt flags
            return static_cast<uint8_t>(int_flags_ | 0xE0);
    }
}

void CDROM::write_reg(uint8_t reg, uint8_t value) {
    switch (reg & 3) {
        case 0:  // index select
            index_ = value & 3;
            break;
        case 1:
            if (index_ == 1) {
                LOG_DEBUG("CDROM", "command %02X", value);
                exec(value);
                params_.clear();
            } else {
                LOG_TRACE("CDROM", "param %02X", value);
                params_.push_back(value);
            }
            break;
        case 2:
            if (index_ == 0) {
                int_enable_ = static_cast<uint8_t>(value & 0x1F);
            }
            break;
        case 3:
            if ((value & 0x80) != 0) {
                LOG_TRACE("CDROM", "ack %02X (flags %02X)", value, int_flags_);
                int_flags_ &= static_cast<uint8_t>(~value & 0x1F);
                if (int_flags_ == 0 && hw != nullptr) {
                    hw->i_stat &= ~kIrqCdrom;
                }
            } else {
                int_enable_ = static_cast<uint8_t>(value & 0x1F);
            }
            break;
        default:
            break;
    }
}

void CDROM::exec(uint8_t cmd) {
    uint8_t p[4] = {0, 0, 0, 0};
    const int needed = param_count(cmd);
    const size_t avail = params_.size();
    for (int i = 0; i < needed; ++i) {
        p[i] = static_cast<size_t>(i) < avail ? params_[static_cast<size_t>(i)] : 0;
    }

    switch (cmd) {
        case 0x00:  // Init
        case 0x0A:
            reading_ = false;
            stat_response(3);
            pending_int_ = 2;
            break;
        case 0x01:  // Getstat
            stat_response(3);
            break;
        case 0x02: {  // Setloc (BCD MSF)
            const uint8_t m = Disc::bcd_to_bin(p[0]);
            const uint8_t s = Disc::bcd_to_bin(p[1]);
            const uint8_t f = Disc::bcd_to_bin(p[2]);
            cur_lba_ = Disc::msf_to_lba(m, s, f);
            stat_response(3);
            break;
        }
        case 0x06:  // ReadN
        case 0x1B:  // ReadS
            stat_response(3);
            start_read();
            break;
        case 0x09:  // Pause
            reading_ = false;
            stat_response(3);
            pending_int_ = 2;
            break;
        case 0x0B:
        case 0x0C:  // Mute / Demute
            stat_response(3);
            break;
        case 0x0D:  // Setfilter
            stat_response(3);
            break;
        case 0x0E:  // Setmode
            mode_ = p[0];
            stat_response(3);
            break;
        case 0x0F: {  // Getparam
            uint8_t mm, ss, ff;
            Disc::lba_to_msf(cur_lba_, mm, ss, ff);
            const uint8_t r[5] = {make_stat(), mode_, 0x00, 0x00, mm};
            respond(r, 5, 3);
            break;
        }
        case 0x10: {  // GetlocL
            uint8_t mm, ss, ff;
            Disc::lba_to_msf(cur_lba_, mm, ss, ff);
            const uint8_t r[12] = {0x01, mm, ss, ff, 0x02, 0x01, 0x00, 0x00, 0x00, mm, ss, ff};
            respond(r, 12, 3);
            break;
        }
        case 0x11: {  // GetlocP
            uint8_t mm, ss, ff;
            Disc::lba_to_msf(cur_lba_, mm, ss, ff);
            const uint8_t r[8] = {0x01, 0x01, mm, ss, ff, 0x00, mm, ss};
            respond(r, 8, 3);
            break;
        }
        case 0x13: {  // GetTN
            const uint8_t r[3] = {make_stat(),
                                  to_bcd(static_cast<uint8_t>(disc ? disc->first_track() : 1)),
                                  to_bcd(static_cast<uint8_t>(disc ? disc->last_track() : 1))};
            respond(r, 3, 3);
            break;
        }
        case 0x14: {  // GetTD (track in BCD)
            const int track = Disc::bcd_to_bin(p[0]);
            uint8_t mm = 0, ss = 0, ff = 0;
            const bool ok = disc != nullptr && disc->track_msf(track, mm, ss, ff);
            if (ok) {
                const uint8_t r[3] = {make_stat(), to_bcd(mm), to_bcd(ss)};
                respond(r, 3, 3);
            } else {
                const uint8_t r[2] = {static_cast<uint8_t>(make_stat() | 0x01), 0x10};
                respond(r, 2, 5);
            }
            break;
        }
        case 0x15:  // SeekL
        case 0x16:  // SeekP
            reading_ = false;
            stat_response(3);
            pending_int_ = 2;
            break;
        case 0x19:  // Test
            if (p[0] == 0x20) {
                const uint8_t r[4] = {0x98, 0x06, 0x13, 0xC2};
                respond(r, 4, 3);
            } else {
                stat_response(3);
            }
            break;
        case 0x1A: {  // GetID
            stat_response(3);
            const uint8_t r1[8] = {0x02, 0x00, 0x00, 0x00, 0x20, 0x66, 0x6F, 0x72};
            respond(r1, 8, 5);
            const uint8_t r2[4] = {0x20, 0x55, 0x2F, 0x43};
            respond(r2, 4, 5);
            break;
        }
        case 0x1E:  // ReadTOC
            stat_response(3);
            pending_int_ = 2;
            break;
        default: {  // unsupported
            const uint8_t r[3] = {static_cast<uint8_t>(make_stat() | 0x01), 0x40, 0x00};
            respond(r, 3, 5);
            break;
        }
    }
}

void CDROM::start_read() {
    reading_ = true;
    cycle_acc_ = 0;
}

void CDROM::deliver_sector() {
    if (disc == nullptr) {
        reading_ = false;
        LOG_WARN("CDROM", "read at lba=%u without disc", cur_lba_);
        const uint8_t r[2] = {static_cast<uint8_t>(make_stat() | 0x01), 0x80};
        respond(r, 2, 5);
        return;
    }
    if (!disc->read_raw(cur_lba_, sector_)) {
        reading_ = false;
        LOG_WARN("CDROM", "read_raw failed at lba=%u", cur_lba_);
        const uint8_t r[2] = {static_cast<uint8_t>(make_stat() | 0x01), 0x80};
        respond(r, 2, 5);
        return;
    }
    ++cur_lba_;
    data_pos_ = 0;
    data_ready_ = true;
    LOG_DEBUG("CDROM", "sector delivered lba=%u", cur_lba_ - 1);
    set_int(1);
}

void CDROM::tick(uint32_t cycles) {
    if (pending_int_ != 0) {
        const int n = pending_int_;
        pending_int_ = 0;
        set_int(n);
    }
    if (!reading_) {
        return;
    }
    cycle_acc_ += cycles;
    while (reading_ && cycle_acc_ >= kCyclesPerSector) {
        cycle_acc_ -= kCyclesPerSector;
        deliver_sector();
    }
}

uint32_t CDROM::dma_read_word32() {
    if (!data_ready_) {
        LOG_WARN("CDROM", "DMA read with no data ready");
        return 0;
    }
    uint32_t word = 0;
    for (int i = 0; i < 4; ++i) {
        word |= static_cast<uint32_t>(sector_[Disc::kDataOffset + data_pos_]) << (i * 8);
        if (++data_pos_ >= Disc::kUserSize) {
            data_ready_ = false;
            data_pos_ = 0;
            break;
        }
    }
    return word;
}

}  // namespace emups1

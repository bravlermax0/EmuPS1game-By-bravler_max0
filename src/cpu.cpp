#include "cpu.hpp"

#include <cstring>

namespace emups1 {

CPU::CPU(Memory& memory) : mem(memory) {
    reset();
}

void CPU::reset() {
    std::memset(regs, 0, sizeof(regs));
    hi = 0;
    lo = 0;
    pc = kResetPC;
    next_pc = pc + 4;
    current_pc = pc;
    in_delay_slot = false;
    std::memset(cop0, 0, sizeof(cop0));
    std::memset(gte_data, 0, sizeof(gte_data));
    std::memset(gte_ctrl, 0, sizeof(gte_ctrl));
    cop0[kSR] = 0x10900000u;
    cop0[kPRID] = 0x00000002u;
    cop0[kCAUSE] = 0x00000000u;
    instr_count = 0;
    halted = false;
    load_valid[0] = load_valid[1] = false;
    load_reg[0] = load_reg[1] = 0;
    load_val[0] = load_val[1] = 0;
}

void CPU::commit_pending_load() {
    if (load_valid[1] && load_reg[1] != 0) {
        regs[load_reg[1]] = load_val[1];
    }
    load_valid[1] = false;
}

void CPU::shift_load_slots() {
    load_valid[1] = load_valid[0];
    load_reg[1] = load_reg[0];
    load_val[1] = load_val[0];
    load_valid[0] = false;
}

void CPU::issue_load(uint32_t reg, uint32_t value) {
    load_valid[0] = true;
    load_reg[0] = reg & 31u;
    load_val[0] = value;
}

void CPU::write_reg(uint32_t reg, uint32_t value) {
    if ((reg & 31u) != 0) {
        regs[reg & 31u] = value;
    }
}

void CPU::branch_to(uint32_t target) {
    next_pc = target;
    in_delay_slot = true;
}

void CPU::exception(uint32_t code) {
    cop0[kEPC] = in_delay_slot ? current_pc - 4 : current_pc;
    cop0[kCAUSE] = (cop0[kCAUSE] & ~0x7Fu) | (code & 0x1Fu) |
                   (in_delay_slot ? (1u << 30) : 0);
    cop0[kSR] = (cop0[kSR] & 0xFFFFFFC0u) | ((cop0[kSR] & 0x3Fu) << 2);
    const bool bev = (cop0[kSR] & (1u << 22)) != 0;
    pc = bev ? 0xBFC00200u : 0x80000080u;
    next_pc = pc + 4;
    in_delay_slot = false;
    load_valid[0] = load_valid[1] = false;
}

void CPU::leave_exception() {
    uint32_t& sr = cop0[kSR];
    sr = (sr & 0xFFFFFFF0u) | ((sr >> 2) & 0x0Fu);
}

void CPU::run(uint64_t count) {
    for (uint64_t i = 0; i < count && !halted; ++i) {
        step();
    }
}

void CPU::step() {
    const uint32_t stat = i_stat_ptr != nullptr ? *i_stat_ptr : 0u;
    const uint32_t mask = i_mask_ptr != nullptr ? *i_mask_ptr : 0u;
    if ((cop0[kSR] & 1u) != 0 && (stat & mask) != 0) {
        cop0[kCAUSE] |= 1u << 10;
        exception(0x00);
        return;
    }
    const uint32_t instr = mem.read32(pc);
    current_pc = pc;
    pc = next_pc;
    next_pc = pc + 4;
    const bool was_delay = in_delay_slot;
    in_delay_slot = false;

    ++instr_count;
    execute(instr);

    (void)was_delay;
    commit_pending_load();
    shift_load_slots();
    if ((regs[0]) != 0) {
        regs[0] = 0;
    }
}

uint32_t CPU::execute(uint32_t instr) {
    const uint32_t op = instr >> 26;
    switch (op) {
        case 0x00: return execute_special(instr, instr & 0x3Fu);
        case 0x01: return execute_regimm(instr, (instr >> 16) & 0x1Fu);
        case 0x02: branch_to((current_pc & 0xF0000000u) | ((instr & 0x03FFFFFFu) << 2)); return 0;
        case 0x03: write_reg(31, current_pc + 8);
                   branch_to((current_pc & 0xF0000000u) | ((instr & 0x03FFFFFFu) << 2)); return 0;
        case 0x04: if (regs[(instr >> 21) & 31u] == regs[(instr >> 16) & 31u])
                       branch_to(current_pc + 4 + (static_cast<int32_t>(static_cast<int16_t>(instr)) << 2));
                   return 0;
        case 0x05: if (regs[(instr >> 21) & 31u] != regs[(instr >> 16) & 31u])
                       branch_to(current_pc + 4 + (static_cast<int32_t>(static_cast<int16_t>(instr)) << 2));
                   return 0;
        case 0x06: if (static_cast<int32_t>(regs[(instr >> 21) & 31u]) <= 0)
                       branch_to(current_pc + 4 + (static_cast<int32_t>(static_cast<int16_t>(instr)) << 2));
                   return 0;
        case 0x07: if (static_cast<int32_t>(regs[(instr >> 21) & 31u]) > 0)
                       branch_to(current_pc + 4 + (static_cast<int32_t>(static_cast<int16_t>(instr)) << 2));
                   return 0;
        case 0x08: { const int32_t a = static_cast<int32_t>(regs[(instr >> 21) & 31u]);
                     const int32_t b = static_cast<int16_t>(instr);
                     write_reg((instr >> 16) & 31u, static_cast<uint32_t>(a + b)); return 0; }
        case 0x09: { const uint32_t a = regs[(instr >> 21) & 31u];
                     write_reg((instr >> 16) & 31u, a + static_cast<uint32_t>(static_cast<int16_t>(instr))); return 0; }
        case 0x0A: { const uint32_t a = regs[(instr >> 21) & 31u];
                     const int32_t b = static_cast<int16_t>(instr);
                     write_reg((instr >> 16) & 31u, static_cast<int32_t>(a) < b ? 1 : 0); return 0; }
        case 0x0B: { const uint32_t a = regs[(instr >> 21) & 31u];
                     write_reg((instr >> 16) & 31u, a < static_cast<uint32_t>(static_cast<int16_t>(instr)) ? 1 : 0); return 0; }
        case 0x0C: write_reg((instr >> 16) & 31u, regs[(instr >> 21) & 31u] & static_cast<uint16_t>(instr)); return 0;
        case 0x0D: write_reg((instr >> 16) & 31u, regs[(instr >> 21) & 31u] | static_cast<uint16_t>(instr)); return 0;
        case 0x0E: write_reg((instr >> 16) & 31u, regs[(instr >> 21) & 31u] ^ static_cast<uint16_t>(instr)); return 0;
        case 0x0F: write_reg((instr >> 16) & 31u, instr << 16); return 0;
        case 0x20: issue_load((instr >> 16) & 31u, static_cast<uint32_t>(static_cast<int8_t>(mem.read8(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)))))); return 0;
        case 0x21: issue_load((instr >> 16) & 31u, static_cast<uint32_t>(static_cast<int16_t>(mem.read16(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)))))); return 0;
        case 0x22: { const uint32_t addr = regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr));
                     const uint32_t word = mem.read32(addr & ~3u);
                     const uint32_t shift = (addr & 3u) * 8u;
                     const uint32_t rt = (instr >> 16) & 31u;
                     const uint32_t mask = 0xFFFFFFFFu << shift;
                     const uint32_t value = load_valid[0] && load_reg[0] == rt ? load_val[0] : regs[rt];
                     issue_load(rt, (word & mask) | (value & ~mask)); return 0; }
        case 0x23: issue_load((instr >> 16) & 31u, mem.read32(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)))); return 0;
        case 0x24: issue_load((instr >> 16) & 31u, mem.read8(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)))); return 0;
        case 0x25: issue_load((instr >> 16) & 31u, mem.read16(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)))); return 0;
        case 0x26: { const uint32_t addr = regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr));
                     const uint32_t word = mem.read32(addr & ~3u);
                     const uint32_t shift = (3u - (addr & 3u)) * 8u;
                     const uint32_t rt = (instr >> 16) & 31u;
                     const uint32_t mask = 0xFFFFFFFFu >> shift;
                     const uint32_t value = load_valid[0] && load_reg[0] == rt ? load_val[0] : regs[rt];
                     issue_load(rt, (word & mask) | (value & ~mask)); return 0; }
        case 0x28: mem.write8(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)), static_cast<uint8_t>(regs[(instr >> 16) & 31u])); return 0;
        case 0x29: mem.write16(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)), static_cast<uint16_t>(regs[(instr >> 16) & 31u])); return 0;
        case 0x2A: { const uint32_t addr = regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr));
                     const uint32_t shift = (addr & 3u) * 8u;
                     const uint32_t value = regs[(instr >> 16) & 31u];
                     const uint32_t old = mem.read32(addr & ~3u);
                     const uint32_t mask = 0xFFFFFFFFu >> shift;
                     mem.write32(addr & ~3u, (old & ~mask) | (value >> shift)); return 0; }
        case 0x2B: mem.write32(regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr)), regs[(instr >> 16) & 31u]); return 0;
        case 0x2E: { const uint32_t addr = regs[(instr >> 21) & 31u] + static_cast<uint32_t>(static_cast<int16_t>(instr));
                     const uint32_t shift = (3u - (addr & 3u)) * 8u;
                     const uint32_t value = regs[(instr >> 16) & 31u];
                     const uint32_t old = mem.read32(addr & ~3u);
                     const uint32_t mask = 0xFFFFFFFFu << shift;
                     mem.write32(addr & ~3u, (old & ~mask) | (value << shift)); return 0; }
        case 0x10: return execute_cop0(instr, (instr >> 21) & 31u);
        case 0x32: return 0;  // LWC2 (GTE load) — stub
        case 0x12: return execute_cop2(instr, (instr >> 21) & 31u);
        default:   return 0;
    }
}

uint32_t CPU::execute_special(uint32_t instr, uint32_t op2) {
    const uint32_t rs = (instr >> 21) & 31u;
    const uint32_t rt = (instr >> 16) & 31u;
    const uint32_t rd = (instr >> 11) & 31u;
    const uint32_t sa = (instr >> 6) & 31u;
    switch (op2) {
        case 0x00: write_reg(rd, regs[rt] << sa); return 0;
        case 0x02: write_reg(rd, regs[rt] >> sa); return 0;
        case 0x03: write_reg(rd, static_cast<uint32_t>(static_cast<int32_t>(regs[rt]) >> sa)); return 0;
        case 0x04: write_reg(rd, regs[rt] << (regs[rs] & 31u)); return 0;
        case 0x06: write_reg(rd, regs[rt] >> (regs[rs] & 31u)); return 0;
        case 0x07: write_reg(rd, static_cast<uint32_t>(static_cast<int32_t>(regs[rt]) >> (regs[rs] & 31u))); return 0;
        case 0x08: branch_to(regs[rs]); return 0;
        case 0x09: write_reg(rd != 0 ? rd : 31, current_pc + 8); branch_to(regs[rs]); return 0;
        case 0x0C: exception(0x08); return 0;
        case 0x0D: halted = true; return 0;
        case 0x10: write_reg(rd, hi); return 0;
        case 0x11: hi = regs[rs]; return 0;
        case 0x12: write_reg(rd, lo); return 0;
        case 0x13: lo = regs[rs]; return 0;
        case 0x18: { const int64_t product = static_cast<int64_t>(static_cast<int32_t>(regs[rs])) *
                                           static_cast<int64_t>(static_cast<int32_t>(regs[rt]));
                     lo = static_cast<uint32_t>(product);
                     hi = static_cast<uint32_t>(product >> 32); return 0; }
        case 0x19: { const uint64_t product = static_cast<uint64_t>(regs[rs]) * static_cast<uint64_t>(regs[rt]);
                     lo = static_cast<uint32_t>(product);
                     hi = static_cast<uint32_t>(product >> 32); return 0; }
        case 0x1A: { if (regs[rt] == 0) { lo = regs[rs] < 0x80000000u ? 0xFFFFFFFFu : 1u; hi = regs[rs]; }
                     else { const int32_t a = static_cast<int32_t>(regs[rs]);
                            const int32_t b = static_cast<int32_t>(regs[rt]);
                            lo = static_cast<uint32_t>(a == (-2147483647 - 1) && b == -1 ? a : a / b);
                            hi = static_cast<uint32_t>(a == (-2147483647 - 1) && b == -1 ? 0 : a % b); }
                     return 0; }
        case 0x1B: { if (regs[rt] == 0) { lo = 0xFFFFFFFFu; hi = regs[rs]; }
                     else { lo = regs[rs] / regs[rt]; hi = regs[rs] % regs[rt]; }
                     return 0; }
        case 0x20: { const int32_t a = static_cast<int32_t>(regs[rs]);
                     const int32_t b = static_cast<int32_t>(regs[rt]);
                     write_reg(rd, static_cast<uint32_t>(a + b)); return 0; }
        case 0x21: write_reg(rd, regs[rs] + regs[rt]); return 0;
        case 0x22: { const int32_t a = static_cast<int32_t>(regs[rs]);
                     const int32_t b = static_cast<int32_t>(regs[rt]);
                     write_reg(rd, static_cast<uint32_t>(a - b)); return 0; }
        case 0x23: write_reg(rd, regs[rs] - regs[rt]); return 0;
        case 0x24: write_reg(rd, regs[rs] & regs[rt]); return 0;
        case 0x25: write_reg(rd, regs[rs] | regs[rt]); return 0;
        case 0x26: write_reg(rd, regs[rs] ^ regs[rt]); return 0;
        case 0x27: write_reg(rd, ~(regs[rs] | regs[rt])); return 0;
        case 0x2A: write_reg(rd, static_cast<int32_t>(regs[rs]) < static_cast<int32_t>(regs[rt]) ? 1 : 0); return 0;
        case 0x2B: write_reg(rd, regs[rs] < regs[rt] ? 1 : 0); return 0;
        default: return 0;
    }
}

uint32_t CPU::execute_regimm(uint32_t instr, uint32_t op2) {
    const uint32_t rs = (instr >> 21) & 31u;
    const int32_t sval = static_cast<int32_t>(regs[rs]);
    const uint32_t target = current_pc + 4 + (static_cast<int32_t>(static_cast<int16_t>(instr)) << 2);
    switch (op2) {
        case 0x00: if (sval < 0) branch_to(target); return 0;
        case 0x01: if (sval >= 0) branch_to(target); return 0;
        case 0x10: write_reg(31, current_pc + 8); if (sval < 0) branch_to(target); return 0;
        case 0x11: write_reg(31, current_pc + 8); if (sval >= 0) branch_to(target); return 0;
        default: return 0;
    }
}

uint32_t CPU::execute_cop0(uint32_t instr, uint32_t op2) {
    const uint32_t rd = (instr >> 11) & 31u;
    const uint32_t rt = (instr >> 16) & 31u;
    switch (op2) {
        case 0x00: issue_load(rt, cop0[rd]); return 0;
        case 0x04: if (rd == kSR) cop0[kSR] = load_valid[0] && load_reg[0] == rt ? load_val[0] : regs[rt];
                   else cop0[rd] = regs[rt];
                   return 0;
        case 0x10: if (((instr >> 0) & 0x3Fu) == 0x18u) leave_exception(); return 0;
        default: return 0;
    }
}

uint32_t CPU::execute_cop2(uint32_t instr, uint32_t op2) {
    const uint32_t rd = (instr >> 11) & 31u;
    const uint32_t rt = (instr >> 16) & 31u;
    switch (op2) {
        case 0x00: issue_load(rt, gte_data[rd]); return 0;
        case 0x02: issue_load(rt, gte_ctrl[rd]); return 0;
        case 0x04: gte_data[rd] = regs[rt]; return 0;
        case 0x06: gte_ctrl[rd] = regs[rt]; return 0;
        default: return 0;  // GTE commands — stub until Stage 4
    }
}

}  // namespace emups1

#pragma once

#include <cstdint>

#include "memory.hpp"

namespace emups1 {

// MIPS R3000A interpreter with load-delay slots, branch-delay slots,
// COP0 (SR/CAUSE/EPC/PRID) and a stub COP2 (GTE) register file.
class CPU {
public:
    explicit CPU(Memory& memory);

    uint32_t regs[32] = {};
    uint32_t hi = 0;
    uint32_t lo = 0;
    uint32_t pc = 0;
    uint32_t next_pc = 0;
    uint32_t current_pc = 0;
    bool in_delay_slot = false;

    uint32_t cop0[32] = {};
    uint32_t gte_data[32] = {};
    uint32_t gte_ctrl[32] = {};

    uint64_t instr_count = 0;
    bool halted = false;

    // Interrupt controller inputs: pointers into Hardware state (null = no IRQs).
    const uint32_t* i_stat_ptr = nullptr;
    const uint32_t* i_mask_ptr = nullptr;

    static constexpr uint32_t kResetPC = 0xBFC00000u;

    static constexpr int kSR = 12;
    static constexpr int kCAUSE = 13;
    static constexpr int kEPC = 14;
    static constexpr int kPRID = 15;

    void reset();
    void step();
    void run(uint64_t count);

    uint32_t read_sr() const { return cop0[kSR]; }
    uint32_t read_epc() const { return cop0[kEPC]; }

private:
    Memory& mem;

    bool load_valid[2] = {};
    uint32_t load_reg[2] = {};
    uint32_t load_val[2] = {};

    void commit_pending_load();
    void shift_load_slots();
    void issue_load(uint32_t reg, uint32_t value);
    void write_reg(uint32_t reg, uint32_t value);
    void branch_to(uint32_t target);
    void exception(uint32_t code);
    void leave_exception();

    uint32_t execute(uint32_t instr);
    uint32_t execute_special(uint32_t instr, uint32_t op2);
    uint32_t execute_regimm(uint32_t instr, uint32_t op2);
    uint32_t execute_cop0(uint32_t instr, uint32_t op2);
    uint32_t execute_cop2(uint32_t instr, uint32_t op2);
};

}  // namespace emups1

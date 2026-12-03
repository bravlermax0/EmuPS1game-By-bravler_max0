#include "cpu.hpp"
#include "memory.hpp"

#include <cstdint>
#include <cstdio>

using emups1::CPU;
using emups1::Memory;

namespace {

int failures = 0;

void check(bool condition, const char* name) {
    if (condition) {
        std::printf("PASS %s\n", name);
    } else {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

constexpr uint32_t kBase = 0x80010000u;

struct TestRunner {
    Memory mem;
    CPU cpu{mem};
    uint32_t addr = kBase;

    void emit(uint32_t instr) {
        mem.write32(addr, instr);
        addr += 4;
    }
    void run(uint64_t steps) {
        cpu.pc = kBase;
        cpu.next_pc = cpu.pc + 4;
        cpu.run(steps);
    }
};

uint32_t i_type(uint32_t op, uint32_t rs, uint32_t rt, uint32_t imm) {
    return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFFu);
}
uint32_t r_type(uint32_t op2, uint32_t rs, uint32_t rt, uint32_t rd, uint32_t sa) {
    return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | op2;
}

void test_alu() {
    TestRunner t;
    t.emit(i_type(0x0F, 0, 8, 0x1234));            // LUI  r8, 0x1234
    t.emit(i_type(0x0D, 8, 8, 0x5678));            // ORI  r8, r8, 0x5678
    t.emit(i_type(0x09, 8, 9, 0x0002));            // ADDIU r9, r8, 2
    t.emit(r_type(0x23, 9, 8, 10, 0));             // SUBU r10, r9, r8
    t.run(4);
    check(t.cpu.regs[8] == 0x12345678u, "lui_ori");
    check(t.cpu.regs[9] == 0x1234567Au, "addiu");
    check(t.cpu.regs[10] == 2u, "subu");
}

void test_load_store() {
    TestRunner t;
    t.emit(i_type(0x0F, 0, 8, 0x8001));            // LUI r8, 0x8001
    t.emit(i_type(0x0D, 8, 8, 0x0200));            // ORI r8, 0x0200
    t.emit(i_type(0x0F, 0, 9, 0xDEAD));            // LUI r9, 0xDEAD
    t.emit(i_type(0x0D, 9, 9, 0xBEEF));            // ORI r9, 0xBEEF
    t.emit(i_type(0x2B, 8, 9, 0));                 // SW r9, 0(r8)
    t.emit(i_type(0x23, 8, 10, 0));                // LW r10, 0(r8)
    t.emit(i_type(0x24, 8, 11, 3));                // LBU r11, 3(r8)  -> 0xDE
    t.emit(i_type(0x21, 8, 12, 2));                // LH r12, 2(r8)   -> sign-extended 0xDEAD
    t.run(10);
    check(t.cpu.regs[10] == 0xDEADBEEFu, "sw_lw");
    check(t.cpu.regs[11] == 0xDEu, "lbu");
    check(t.cpu.regs[12] == 0xFFFFDEADu, "lh_signext");
}

void test_load_delay_slot() {
    TestRunner t;
    t.emit(i_type(0x0F, 0, 8, 0x8001));            // LUI r8, 0x8001
    t.emit(i_type(0x0D, 8, 8, 0x0200));            // ORI r8, 0x0200 -> r8 = &word
    t.emit(i_type(0x0F, 0, 9, 0x0001));            // LUI r9, 1
    t.emit(i_type(0x0D, 9, 9, 1));                 // ORI r9, 1 -> r9 = 0x00010001
    t.emit(i_type(0x2B, 8, 9, 0));                 // SW r9, 0(r8)
    t.emit(i_type(0x23, 8, 10, 0));                // LW r10, 0(r8) (issues load)
    t.emit(r_type(0x21, 0, 10, 11, 0));            // ADDU r11, r0, r10 (delay slot: OLD r10 = 0)
    t.emit(r_type(0x21, 0, 10, 12, 0));            // ADDU r12, r0, r10 (after delay: new r10)
    t.run(8);
    check(t.cpu.regs[11] == 0u, "load_delay_old_value");
    check(t.cpu.regs[12] == 0x00010001u, "load_delay_new_value");
}

void test_branch_delay_slot() {
    TestRunner t;
    const uint32_t target = kBase + 0x20u;
    t.emit(i_type(0x04, 0, 0, 5));                 // BEQ r0, r0, +5
    t.emit(i_type(0x09, 0, 1, 1));                 // ADDIU r1, r0, 1 (delay slot must execute)
    t.emit(i_type(0x09, 0, 2, 2));                 // skipped
    t.emit(i_type(0x09, 0, 3, 3));                 // skipped
    t.emit(i_type(0x09, 0, 4, 4));                 // skipped
    t.emit(i_type(0x09, 0, 5, 5));                 // skipped
    t.mem.write32(target, i_type(0x09, 0, 6, 6));  // executed at target
    t.run(6);
    check(t.cpu.regs[1] == 1u, "branch_delay_slot_executed");
    check(t.cpu.regs[2] == 0u && t.cpu.regs[6] == 6u, "branch_taken_to_target");
}

void test_jal_jr() {
    TestRunner t;
    const uint32_t func = kBase + 0x20u;
    t.emit(i_type(0x03, 0, 0, (func >> 2) & 0x03FFFFFFu));  // JAL func
    t.emit(i_type(0x09, 0, 1, 1));                          // delay slot
    t.emit(i_type(0x09, 0, 2, 2));                          // after return
    for (int i = 0; i < 5; ++i) {
        t.emit(0);
    }
    t.mem.write32(func, r_type(0x08, 31, 0, 0, 0));         // JR r31
    t.mem.write32(func + 4, i_type(0x09, 0, 7, 7));         // delay slot of JR
    t.run(6);
    check(t.cpu.regs[31] == kBase + 8u, "jal_link_register");
    check(t.cpu.regs[7] == 7u, "jr_delay_slot");
    check(t.cpu.regs[2] == 2u, "returned_after_jal");
}

void test_mult_div() {
    TestRunner t;
    t.emit(i_type(0x0F, 0, 8, 0x0000));            // LUI r8, 0
    t.emit(i_type(0x0D, 8, 8, 7));                 // ORI r8, 7
    t.emit(i_type(0x0F, 0, 9, 0x0000));            // LUI r9, 0
    t.emit(i_type(0x0D, 9, 9, 6));                 // ORI r9, 6
    t.emit(r_type(0x18, 8, 9, 0, 0));              // MULT r8, r9
    t.emit(r_type(0x12, 0, 0, 10, 0));             // MFLO r10
    t.emit(r_type(0x10, 0, 0, 11, 0));             // MFHI r11
    t.emit(r_type(0x1A, 9, 8, 0, 0));              // DIV r9, r8
    t.emit(r_type(0x12, 0, 0, 12, 0));             // MFLO r12
    t.emit(r_type(0x10, 0, 0, 13, 0));             // MFHI r13
    t.run(10);
    check(t.cpu.regs[10] == 42u, "mult_lo");
    check(t.cpu.regs[11] == 0u, "mult_hi");
    check(t.cpu.regs[12] == 0u, "div_lo");
    check(t.cpu.regs[13] == 6u, "div_hi");
}

void test_slt() {
    TestRunner t;
    t.emit(i_type(0x0F, 0, 8, 0xFFFF));            // LUI r8, 0xFFFF
    t.emit(i_type(0x0D, 8, 8, 0xFFFF));            // ORI -> 0xFFFFFFFF (-1)
    t.emit(i_type(0x0A, 0, 9, 0));                 // SLTI r9, r0, 0 -> 0 < 0 is false
    t.emit(r_type(0x2A, 8, 0, 10, 0));             // SLT r10, r8, r0 -> (-1 < 0) = 1
    t.emit(r_type(0x2B, 8, 0, 11, 0));             // SLTU r11, r8, r0 -> unsigned false = 0
    t.run(5);
    check(t.cpu.regs[9] == 0u, "slti");
    check(t.cpu.regs[10] == 1u, "slt_signed");
    check(t.cpu.regs[11] == 0u, "sltu_unsigned");
}

void test_syscall_exception() {
    TestRunner t;
    t.cpu.cop0[CPU::kSR] = 0x3u;                   // IEc | KUc
    t.emit(i_type(0x0F, 0, 8, 0x0001));            // LUI r8, 1
    t.emit(r_type(0x0C, 0, 0, 0, 0));              // SYSCALL
    t.emit(i_type(0x09, 0, 9, 9));                 // not reached
    t.run(2);
    check(t.cpu.read_epc() == kBase + 4u, "syscall_epc");
    check((t.cpu.read_sr() & 0x3Fu) == 0x0Cu, "syscall_sr_stack");
    const uint32_t handler = 0xBFC00200u;
    t.mem.write32(handler, (0x10u << 26) | (0x10u << 21) | 0x18u);  // RFE
    t.cpu.pc = handler;
    t.cpu.next_pc = handler + 4;
    t.cpu.step();
    check((t.cpu.read_sr() & 0x3Fu) == 0x03u, "rfe_restores_sr");
}

void test_cop0_mfc0() {
    TestRunner t;
    t.emit((0x10u << 26) | (0x00u << 21) | (15u << 16) | (15u << 11));  // MFC0 r15, PRID
    t.run(1);
    t.cpu.step();  // commit load delay
    check(t.cpu.regs[15] == 0x2u, "mfc0_prid");
}

}  // namespace

int main() {
    test_alu();
    test_load_store();
    test_load_delay_slot();
    test_branch_delay_slot();
    test_jal_jr();
    test_mult_div();
    test_slt();
    test_syscall_exception();
    test_cop0_mfc0();
    if (failures != 0) {
        std::printf("%d test(s) FAILED\n", failures);
        return 1;
    }
    std::printf("All CPU tests passed\n");
    return 0;
}

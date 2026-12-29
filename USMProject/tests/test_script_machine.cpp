#include "test_harness.h"
#include "core/script_machine.h"

#include <limits>

using namespace openusm::script;

OPENUSM_TEST(ScriptMachine, waits_for_the_requested_signal_then_resumes_at_the_next_instruction) {
    Machine machine({{Op::Push,5},{Op::Store,0},{Op::WaitSignal,42},
                     {Op::Load,0},{Op::Call,6},{Op::Halt},
                     {Op::Push,2},{Op::Add},{Op::Return}});
    CHECK_TRUE(machine.run(8) == Status::Waiting);
    CHECK_EQ(machine.instruction(),std::size_t{2});
    CHECK_TRUE(machine.run(8,41) == Status::Waiting);
    CHECK_TRUE(machine.run(1,42) == Status::Ready);
    CHECK_EQ(machine.instruction(),std::size_t{3});
    CHECK_TRUE(machine.run(8) == Status::Halted);
    CHECK_TRUE(machine.value() == 7);
}

OPENUSM_TEST(ScriptMachine, loops_yield_to_budget_and_bad_operands_leave_a_fault) {
    Machine loop({{Op::Jump,0}});
    CHECK_TRUE(loop.run(500) == Status::Ready);
    CHECK_EQ(loop.instruction(),std::size_t{0});
    Machine bad_jump({{Op::Push,0},{Op::JumpIfZero,-1}});
    CHECK_TRUE(bad_jump.run(4) == Status::Faulted);
    CHECK_TRUE(bad_jump.fault() == Fault::Target && bad_jump.value() == 0);
    Machine recursion({{Op::Call,0}});
    CHECK_TRUE(recursion.run(30) == Status::Faulted && recursion.fault() == Fault::CallDepth);
    Machine overflow({{Op::Push,std::numeric_limits<std::int32_t>::max()},{Op::Push,1},{Op::Add}});
    CHECK_TRUE(overflow.run(4) == Status::Faulted && overflow.fault() == Fault::IntegerOverflow);
}

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace openusm::script {

// Instructions for native scripts. Operands are instruction indices, local
// indices, integer literals or signal IDs according to the operation.
enum class Op { Push, Load, Store, Add, Equal, Jump, JumpIfZero, Call, Return, WaitSignal, Halt };
struct Instruction {
    Op op;
    std::int32_t operand = 0;
};

enum class Status { Ready, Waiting, Halted, Faulted };
enum class Fault { None, Target, Local, StackUnderflow, StackOverflow, ReturnWithoutCall,
                   CallDepth, IntegerOverflow, InvalidOperation };

class Machine {
public:
    explicit Machine(std::vector<Instruction> program);

    // A slice executes at most budget instructions. A waiting instruction
    // advances only when its signal is supplied on a later slice.
    Status run(std::size_t budget, std::optional<std::int32_t> signal = {});
    Status status() const { return status_; }
    Fault fault() const { return fault_; }
    std::size_t instruction() const { return pc_; }
    std::optional<std::int32_t> value() const;

private:
    std::vector<Instruction> program_;
    std::array<std::int32_t,64> stack_{};
    std::array<std::int32_t,16> locals_{};
    std::array<std::size_t,16> returns_{};
    std::size_t pc_ = 0, size_ = 0, depth_ = 0;
    Status status_ = Status::Ready;
    Fault fault_ = Fault::None;
};

} // namespace openusm::script

#include "core/script_machine.h"

#include <limits>
#include <utility>

namespace openusm::script {

Machine::Machine(std::vector<Instruction> program) : program_(std::move(program)) {}

std::optional<std::int32_t> Machine::value() const {
    if (!size_) return std::nullopt;
    return stack_[size_-1];
}

Status Machine::run(std::size_t budget, std::optional<std::int32_t> signal) {
    if (status_ == Status::Faulted || status_ == Status::Halted || !budget) return status_;
    const auto fail = [&](Fault fault) {
        fault_ = fault;
        status_ = Status::Faulted;
        return status_;
    };
    if (status_ == Status::Waiting) {
        if (!signal || *signal != program_[pc_].operand) return status_;
        ++pc_;
        --budget;
        status_ = Status::Ready;
    }
    for (std::size_t step = 0; step < budget; ++step) {
        if (pc_ >= program_.size()) return fail(Fault::Target);
        const auto instruction = program_[pc_];
        const auto index = static_cast<std::size_t>(instruction.operand);
        switch (instruction.op) {
        case Op::Load:
        case Op::Push:
            if (instruction.op == Op::Load && index >= locals_.size()) return fail(Fault::Local);
            if (size_ == stack_.size()) return fail(Fault::StackOverflow);
            stack_[size_++] = instruction.op == Op::Load ? locals_[index] : instruction.operand;
            break;
        case Op::Store:
            if (index >= locals_.size()) return fail(Fault::Local);
            if (!size_) return fail(Fault::StackUnderflow);
            locals_[index] = stack_[--size_];
            break;
        case Op::Add:
        case Op::Equal: {
            if (size_ < 2) return fail(Fault::StackUnderflow);
            const auto lhs = stack_[size_-2], rhs = stack_[size_-1];
            const std::int64_t result = instruction.op == Op::Equal ? lhs == rhs :
                static_cast<std::int64_t>(lhs) + rhs;
            if (result < std::numeric_limits<std::int32_t>::min() || result > std::numeric_limits<std::int32_t>::max())
                return fail(Fault::IntegerOverflow);
            --size_;
            stack_[size_-1] = static_cast<std::int32_t>(result);
            break;
        }
        case Op::JumpIfZero:
            if (!size_) return fail(Fault::StackUnderflow);
            if (index >= program_.size()) return fail(Fault::Target);
            if (stack_[--size_] != 0) break;
            pc_ = index;
            continue;
        case Op::Jump:
        case Op::Call:
            if (index >= program_.size()) return fail(Fault::Target);
            if (instruction.op == Op::Call) {
                if (depth_ == returns_.size()) return fail(Fault::CallDepth);
                returns_[depth_++] = pc_+1;
            }
            pc_ = index;
            continue;
        case Op::Return:
            if (!depth_) return fail(Fault::ReturnWithoutCall);
            pc_ = returns_[--depth_];
            continue;
        case Op::WaitSignal:
            status_ = Status::Waiting;
            return status_;
        case Op::Halt:
            status_ = Status::Halted;
            return status_;
        default:
            return fail(Fault::InvalidOperation);
        }
        ++pc_;
    }
    return status_;
}

} // namespace openusm::script

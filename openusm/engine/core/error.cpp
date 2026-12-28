#include "core/result.h"

namespace openusm {

const char* to_string(Error e) noexcept {
    switch (e) {
        case Error::Ok:                 return "ok";
        case Error::FileNotFound:       return "file not found";
        case Error::ReadFailed:         return "read failed";
        case Error::TruncatedInput:     return "truncated input";
        case Error::BadMagic:           return "bad magic";
        case Error::BadSize:            return "bad size";
        case Error::BadVersion:         return "bad version";
        case Error::FileTooLarge:      return "file too large";
        case Error::OffsetOutOfRange:   return "offset out of range";
        case Error::MisalignedOffset:   return "misaligned offset";
        case Error::NegativeSize:       return "negative size";
        case Error::UnknownClassId:     return "unknown class id";
        case Error::ValidationFailed:   return "validation failed";
        case Error::OutOfMemory:        return "out of memory";
    }
    return "unknown error";
}

}  // namespace openusm
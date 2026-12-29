#include "resource/pack.h"

#include <fstream>
#include <iterator>

namespace openusm::resource {
namespace {

// The directory is walked by scanning 4-byte-aligned positions, exactly as
// P1.4's evidence tooling does. This is a permissive test by design: the
// directory is a generic mash whose members are materialised arrays, so there is
// no length prefix to trust. Acceptance therefore requires ALL of:
//   * the position is inside the directory region and 4-byte aligned
//   * type = word1 & 0xFF is 1..12
//   * size = word1 >> 8 is non-zero
//   * rel_offset + size fits in the payload span that follows data_base
// The strict `>` on the last test matters: a resource at rel 0 whose size
// equals the whole payload span is legal and does occur, and using `>=` there
// silently dropped real banks in P1.4.
constexpr std::size_t kScanStep = 4;

}  // namespace

Result<Pack> Pack::from_bytes(std::vector<std::uint8_t> image) {
    Pack pack;
    pack.image_ = std::move(image);
    auto v = pack.validate();
    if (!v) {
        return v.error();
    }
    return pack;
}

Result<Pack> Pack::open(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Error::FileNotFound;
    }
    std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    if (image.empty()) {
        return Error::ReadFailed;
    }
    return from_bytes(std::move(image));
}

Result<void> Pack::validate() {
    stats_ = PackStats{};
    stats_.file_size = image_.size();

    auto hdr = format::parse_resource_pack_header(image_.data(), image_.size());
    if (!hdr) {
        return hdr.error();
    }
    header_ = *hdr;

    // directory_offset must be inside the file before anything is read through
    // it. Checked as `> size` before any subtraction so a huge value cannot wrap.
    if (header_.directory_offset > image_.size()) {
        return Error::OffsetOutOfRange;
    }
    stats_.directory_offset = header_.directory_offset;

    auto mash = format::parse_resource_mash_header(
        image_.data(), image_.size(), header_.directory_offset);
    if (!mash) {
        return mash.error();
    }
    mash_ = *mash;
    if (!mash_.safety_key_matches()) {
        ++stats_.safety_key_failures;
        return Error::ValidationFailed;
    }

    // data_base = directory_offset + field_8. Both are u32, so the sum is done
    // in 64-bit and range-checked before it is used as a size_t.
    const std::uint64_t base = static_cast<std::uint64_t>(header_.directory_offset) +
                               static_cast<std::uint64_t>(mash_.field_8);
    if (base > image_.size()) {
        return Error::OffsetOutOfRange;
    }
    stats_.data_base = static_cast<std::uint32_t>(base);
    stats_.res_dir_mash_size = header_.res_dir_mash_size;
    stats_.directory_end_identity_holds =
        format::directory_end_identity_holds(header_, mash_) ? 1u : 0u;

    // The scan region is [0, res_dir_mash_size), which is what the P1.4 evidence
    // tool scans -- it starts at 0, not at directory_offset. That is deliberate
    // here too: the count it produces (19,634 over 618 packs) is the corpus
    // figure the PCMESH/PCANIM/DDS/WBK bounds all rest on, and a runtime that
    // scanned a different range would quietly disagree with those artefacts.
    // method 12 -- one definition of a predicate. analysis/pcpack_directory.py
    // `iter_entries` is the definition; this is a transcription of it.
    //
    // A res_dir_mash_size past EOF is clamped and COUNTED rather than trusted,
    // so a corrupt header degrades to "fewer entries" instead of a wild read.
    std::size_t dir_end = header_.res_dir_mash_size;
    if (dir_end > image_.size()) {
        dir_end = image_.size();
        ++stats_.res_dir_mash_size_past_eof;
    }

    const std::size_t payload_span = image_.size() - stats_.data_base;
    resources_.clear();
    scan_candidates_.clear();
    // The scan START is 0, not directory_offset. That is deliberate and it is
    // load-bearing: the count this produces (19,634 over 618 packs) is the corpus
    // figure the PCMESH/PCANIM/DDS/WBK bounds all rest on, so a runtime that
    // scanned a different range would quietly disagree with those artefacts.
    // method 12 -- one definition of a predicate.
    // analysis/pcpack_directory.py `iter_entries` is the definition; this is a
    // transcription of it, and starting at directory_offset instead was measured
    // to change the population.
    //
    // The stride and the stop condition are NOT free parameters either. Both
    // come from the same place (analysis/pcpack_directory.py:158):
    //
    //     for o in range(0, min(end, n) - ENTRY_SIZE + 1, 4):
    //
    // i.e. step 4, over positions where a WHOLE 12-byte entry fits inside
    // min(declared directory end, file size). Narrowing this to a 12-byte step
    // looks tidier and is WRONG: it drops real entries, and it was caught on
    // the real corpus by the two `count_of(pack's own name hash) > 0` tests
    // (306 passed / 3 failed). A tighter scan is not a stricter test, it is a
    // smaller population.
    for (std::size_t at = 0; at + format::kResourceEntrySize <= dir_end; at += kScanStep) {
        // Bounded by dir_end, not image_.size(): those are different bounds, and
        // the file size would let the scan run past the declared directory
        // whenever res_dir_mash_size was clamped above.
        auto e = format::parse_resource_directory_entry(image_.data(), dir_end, at,
                                                        static_cast<std::uint32_t>(at));
        DirectoryCandidate rec;
        rec.scan_offset = static_cast<std::uint32_t>(at);
        if (!e) {
            rec.status = DirectoryCandidate::Status::kRejectedTruncated;
            scan_candidates_.push_back(rec);
            continue;
        }
        rec.name_hash = e->name_hash;
        rec.type_and_size = e->type_and_size;
        rec.rel_offset = e->rel_offset;
        const std::uint16_t type = e->type();
        const std::uint32_t size = e->size();
        if (!format::is_known_resource_type(type)) {
            rec.status = DirectoryCandidate::Status::kRejectedUnknownType;
            scan_candidates_.push_back(rec);
            continue;
        }
        // The three rejections, in the evidence tool's order. Note the strict
        // `>` in the third: a resource at rel 0 whose size equals the whole
        // payload span is LEGAL and does occur (P1.4 error #4 -- a `>=` there
        // dropped 2 of 188 banks). `size > payload_span` is rejected first so
        // the subtraction below cannot wrap.
        if (size == 0 || size > payload_span) {
            rec.status = DirectoryCandidate::Status::kRejectedInvalidSize;
            scan_candidates_.push_back(rec);
            continue;
        }
        if (e->rel_offset > payload_span - size) {
            rec.status = DirectoryCandidate::Status::kRejectedOffsetPastPayload;
            scan_candidates_.push_back(rec);
            continue;
        }
        rec.status = DirectoryCandidate::Status::kAcceptedByP14Predicate;
        scan_candidates_.push_back(rec);
        ResourceRef ref;
        ref.name_hash = e->name_hash;
        ref.type = type;
        ref.size = size;
        ref.rel_offset = e->rel_offset;
        ref.entry_offset = e->entry_offset;
        // The single, explicit combination of the two coordinate bases.
        ref.offset = stats_.data_base + e->rel_offset;
        resources_.push_back(ref);
        ++stats_.directory_entries;
        if (ref.has_known_type()) {
            ++stats_.entries_with_known_type;
        }
    }

    // Build the name index from the entries just collected. Done HERE, as the
    // last step of validate(), rather than lazily on first lookup: a lazy index
    // would make the first find() pay for every later one, would be a mutable
    // member on a class that is otherwise read-only after open(), and would
    // give two different answers depending on call order.
    std::vector<RetailStringHash> names;
    names.reserve(resources_.size());
    for (const auto& r : resources_) {
        names.push_back(r.name_hash);
    }
    index_.build(names);
    return Result<void>{};
}

const ResourceRef* Pack::find(RetailStringHash name) const noexcept {
    const std::uint32_t i = index_.first(name);
    if (i == ResourceIndex::kNoIndex) {
        return nullptr;
    }
    // Defensive: the index is built from this very vector, so i is always in
    // range. Checked anyway, because an out-of-range index here would be a
    // wild read and the whole point of the index is to be safe to consult.
    if (i >= resources_.size()) {
        return nullptr;
    }
    return &resources_[i];
}

std::vector<const ResourceRef*> Pack::find_all(RetailStringHash name) const {
    std::vector<const ResourceRef*> out;
    const auto* slots = index_.slots(name);
    if (slots == nullptr) {
        return out;
    }
    out.reserve(slots->size());
    for (const std::uint32_t i : *slots) {
        if (i < resources_.size()) {
            out.push_back(&resources_[i]);
        }
    }
    return out;
}

std::size_t Pack::count_of(RetailStringHash name) const noexcept {
    return index_.count(name);
}

const ResourceRef* Pack::find_first_of_type(format::ResourceType type) const noexcept {
    const auto raw = static_cast<std::uint16_t>(type);
    for (const auto& r : resources_) {
        if (r.type == raw) {
            return &r;
        }
    }
    return nullptr;
}

Result<const std::uint8_t*> Pack::view(const ResourceRef& ref) const noexcept {
    // Validate independently of how the ref was obtained, so a hand-built or
    // stale ref cannot walk off the end.
    const std::size_t start = ref.offset;
    const std::size_t want = ref.size;
    if (start > image_.size() || image_.size() - start < want) {
        return Error::OffsetOutOfRange;
    }
    if (want == 0) {
        return Error::NegativeSize;
    }
    return image_.data() + start;
}

Result<std::vector<std::uint8_t>> Pack::read(const ResourceRef& ref) const {
    auto p = view(ref);
    if (!p) {
        return p.error();
    }
    return std::vector<std::uint8_t>(*p, *p + ref.size);
}

}  // namespace openusm::resource

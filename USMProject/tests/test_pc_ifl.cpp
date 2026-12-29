#include "core/retail_string_hash.h"
#include "format/pc_ifl.h"
#include "test_harness.h"

OPENUSM_TEST(PcIfl, expands_holds_and_preserves_order) {
    using openusm::retail_hash;
    const auto frames = openusm::format::parse_pc_ifl(" a.tga 2\r\nb.TGA\t\r\nc.dds 0\n\na.tga");
    CHECK_OK(frames,"IFL sequence");
    CHECK_TRUE(*frames == (std::vector<std::uint32_t>{retail_hash("a"),retail_hash("a"),
                                                      retail_hash("b"),retail_hash("a")}));
    CHECK_FALSE(openusm::format::parse_pc_ifl("a.tga 1025").has_value());
    CHECK_FALSE(openusm::format::parse_pc_ifl("a.tga 2 extra").has_value());
}

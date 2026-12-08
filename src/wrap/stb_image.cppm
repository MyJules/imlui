// Module wrapper around stb_image (external/stb/stb_image.h), built with only the PNG and JPEG decoders and no stdio
// (see external/CMakeLists.txt). Nothing else in the project includes the header.
module;

#include <stddef.h> // size_t, before `import std`

#include "stb_image.h"

extern "C" { // external/imlui_stb_image.c
void imlui_stbi_set_allocation_limit(size_t bytes);
int imlui_stbi_limit_exceeded(void);
}

export module stb_image;

import std;

export namespace stbi {

using ::stbi_failure_reason;
using ::stbi_image_free;
using ::stbi_info_from_memory;
using ::stbi_is_16_bit_from_memory;
using ::stbi_load_from_memory;
using ::stbi_uc;

/// While it lives, an allocation of stb_image's on this thread that is larger than `bytes` fails, and with it the
/// decode that wanted it ("outofmem"). One at a time; without one nothing is limited.
class AllocationLimit {
public:
    explicit AllocationLimit(std::size_t bytes);
    ~AllocationLimit();
    AllocationLimit(const AllocationLimit&) = delete;
    AllocationLimit& operator=(const AllocationLimit&) = delete;

    /// Whether an allocation failed over the limit.
    [[nodiscard]] bool exceeded() const;
};

} // namespace stbi

module :private;

namespace stbi {

AllocationLimit::AllocationLimit(std::size_t bytes) { imlui_stbi_set_allocation_limit(bytes); }
AllocationLimit::~AllocationLimit() { imlui_stbi_set_allocation_limit(0); }
bool AllocationLimit::exceeded() const { return imlui_stbi_limit_exceeded() != 0; }

} // namespace stbi

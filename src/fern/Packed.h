#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace fern {

// Artwork kept compressed in flash (raw deflate), see scripts/fern_art.py.
struct Packed {
  const uint8_t* data;
  size_t length;
  size_t size;  // unpacked
};

// Null when memory ran out.
std::unique_ptr<uint8_t[]> unpack(const Packed& packed);

}  // namespace fern

#include "Gunzip.h"

#include <Memory.h>
#include <MinizConfig.h>

namespace {
constexpr size_t MAX_HEADER_BYTES = 1024;
}

Gunzip::Gunzip()
    : inflator(makeUniqueNoThrow<tinfl_decompressor>()), window(makeUniqueNoThrow<uint8_t[]>(TINFL_LZ_DICT_SIZE)) {
  if (inflator) tinfl_init(inflator.get());
}

Gunzip::~Gunzip() = default;

int Gunzip::headerLength(const std::string& input) {
  enum Flag : uint8_t { Checksum = 2, Extra = 4, Name = 8, Comment = 16 };
  if (input.size() < 10) return 0;
  const auto byte = [&input](const size_t i) { return static_cast<uint8_t>(input[i]); };
  if (byte(0) != 0x1F || byte(1) != 0x8B || byte(2) != 8) return -1;
  const uint8_t flags = byte(3);
  size_t length = 10;
  if (flags & Extra) {
    if (input.size() < length + 2) return 0;
    length += 2 + byte(length) + (byte(length + 1) << 8);
  }
  for (const Flag text : {Name, Comment}) {
    if (!(flags & text)) continue;
    const size_t end = input.find('\0', length);
    if (end == std::string::npos) return 0;
    length = end + 1;
  }
  if (flags & Checksum) length += 2;
  return input.size() < length ? 0 : static_cast<int>(length);
}

bool Gunzip::write(const uint8_t* data, size_t length, const Output& output) {
  if (!inflator || !window) return false;
  if (done) return true;  // the checksum after the data
  if (!started) {
    header.append(reinterpret_cast<const char*>(data), length);
    const int skip = headerLength(header);
    if (skip < 0 || (skip == 0 && header.size() > MAX_HEADER_BYTES)) return false;
    if (skip == 0) return true;
    started = true;
    const std::string rest = header.substr(static_cast<size_t>(skip));
    header = std::string();
    return rest.empty() || write(reinterpret_cast<const uint8_t*>(rest.data()), rest.size(), output);
  }
  while (true) {
    size_t used = length;
    size_t made = TINFL_LZ_DICT_SIZE - position;
    const tinfl_status status = tinfl_decompress(inflator.get(), data, &used, window.get(), window.get() + position,
                                                 &made, TINFL_FLAG_HAS_MORE_INPUT);
    data += used;
    length -= used;
    if (made > 0 && !output(window.get() + position, made)) return false;
    position = (position + made) % TINFL_LZ_DICT_SIZE;
    if (status < TINFL_STATUS_DONE) return false;
    if (status == TINFL_STATUS_DONE) {
      done = true;
      return true;
    }
    if (status == TINFL_STATUS_NEEDS_MORE_INPUT && length == 0) return true;
  }
}

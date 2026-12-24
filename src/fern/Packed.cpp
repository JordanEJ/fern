#include "Packed.h"

#include <InflateStream.h>
#include <Logging.h>
#include <Memory.h>

namespace fern {

std::unique_ptr<uint8_t[]> unpack(const Packed& packed) {
  auto out = makeUniqueNoThrow<uint8_t[]>(packed.size);
  InflateStream stream;
  if (!out || !stream.init(false)) {
    LOG_ERR("ART", "OOM: %u bytes", static_cast<unsigned>(packed.size));
    return nullptr;
  }
  stream.setSource(packed.data, packed.length);
  if (!stream.read(out.get(), packed.size)) {
    LOG_ERR("ART", "Damaged artwork");
    return nullptr;
  }
  return out;
}

}  // namespace fern

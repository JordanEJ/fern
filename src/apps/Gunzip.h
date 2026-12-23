#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

struct tinfl_decompressor_tag;

// Unpacks a gzip body as it arrives. Some servers, iCloud among them, compress their answers
// without being asked to.
class Gunzip {
 public:
  using Output = std::function<bool(const uint8_t* data, size_t length)>;

  Gunzip();
  ~Gunzip();
  // False when memory ran out, the data is damaged or the output refused it.
  bool write(const uint8_t* data, size_t length, const Output& output);
  bool finished() const { return done; }

 private:
  // Length of the gzip header at the start of the input, 0 while it is incomplete, -1 when it is none.
  static int headerLength(const std::string& input);

  std::string header;  // the start of the input until its header is complete
  std::unique_ptr<tinfl_decompressor_tag> inflator;
  std::unique_ptr<uint8_t[]> window;
  size_t position = 0;
  bool started = false;
  bool done = false;
};

#pragma once

#include <cstddef>
#include <cstdint>

/**
 * Contiguous PSRAM slab allocator for sandboxed Lua apps. From Inkade (MIT), see licenses/borrowed-code.txt.
 *
 * All app VM allocations are serviced out of a single fixed PSRAM block
 * acquired on app launch and freed in O(1) on exit, preventing internal DRAM
 * exhaustion and global PSRAM fragmentation across app sessions.
 */
class AppArena {
 public:
  static constexpr size_t kMinQuotaBytes = 256 * 1024;
  static constexpr size_t kDefaultQuotaBytes = 2048 * 1024;
  static constexpr size_t kMaxQuotaBytes = 4096 * 1024;
  static constexpr size_t kNumBins = 16;

  AppArena() = default;
  ~AppArena();

  AppArena(const AppArena&) = delete;
  AppArena& operator=(const AppArena&) = delete;

  // Allocate a contiguous PSRAM slab clamped to [kMinQuotaBytes, kMaxQuotaBytes].
  bool init(size_t quotaBytes);

  // Use a caller-owned slab (for deterministic unit testing on host).
  bool initWithBuffer(uint8_t* buffer, size_t sizeBytes);

  // Release the entire arena immediately.
  void reset();

  void* alloc(size_t size);
  void* realloc(void* ptr, size_t newSize);
  void free(void* ptr);

  // Direct lua_Alloc callback (ud must be AppArena*).
  static void* luaAlloc(void* ud, void* ptr, size_t osize, size_t nsize);

  bool isInitialized() const { return slab_ != nullptr; }
  size_t quotaBytes() const { return capacity_; }
  size_t usedBytes() const { return usedBytes_; }
  size_t freeBytes() const { return capacity_ >= usedBytes_ ? (capacity_ - usedBytes_) : 0; }
  size_t peakBytes() const { return peakBytes_; }

  // Counts free bytes by walking all physical blocks (for unit test integrity checks).
  bool verifyIntegrity(size_t* outBlockCount = nullptr) const;

 private:
  struct BlockHeader;

  uint8_t* slab_ = nullptr;
  bool ownsPsramBuffer_ = false;
  bool ownsMallocBuffer_ = false;
  size_t capacity_ = 0;
  size_t usedBytes_ = 0;
  size_t peakBytes_ = 0;
  uint32_t freeHeads_[kNumBins] = {};

  void initFreeBlock();
  static size_t alignUp16(size_t n);
  static size_t binIndex(size_t blockSize);
  BlockHeader* blockAt(uint32_t offset) const;
  uint32_t offsetOf(const BlockHeader* blk) const;
  void insertFreeBlock(BlockHeader* blk);
  void removeFreeBlock(BlockHeader* blk);
  BlockHeader* nextPhysical(const BlockHeader* blk) const;
  BlockHeader* prevPhysical(const BlockHeader* blk) const;
};

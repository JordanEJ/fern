#include "AppArena.h"

#include <HalMemory.h>
#include <Logging.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint32_t kArenaMagicAllocated = 0x494E4B41u;  // 'INKA'
constexpr uint32_t kArenaMagicFree = 0x494E4B46u;       // 'INKF'
constexpr uint32_t kNullOffset = 0xFFFFFFFFu;
constexpr uint32_t kFlagAllocated = 1u << 0;
constexpr uint32_t kSizeMask = ~0xFu;

constexpr size_t kHeaderSize = 16;
constexpr size_t kMinBlockSize = 32;  // 16-byte header + 16-byte min payload (holds FreeLinks)

struct FreeLinks {
  uint32_t prevOffset;
  uint32_t nextOffset;
};
}  // namespace

struct AppArena::BlockHeader {
  uint32_t prevSize;
  uint32_t sizeAndFlags;
  uint32_t requestedSize;
  uint32_t magic;

  size_t blockSize() const { return static_cast<size_t>(sizeAndFlags & kSizeMask); }
  bool isAllocated() const { return (sizeAndFlags & kFlagAllocated) != 0; }
  void setSizeAndAllocated(size_t sz, bool allocated) {
    sizeAndFlags = static_cast<uint32_t>(sz & kSizeMask) | (allocated ? kFlagAllocated : 0u);
    magic = allocated ? kArenaMagicAllocated : kArenaMagicFree;
  }
  FreeLinks* freeLinks() { return reinterpret_cast<FreeLinks*>(reinterpret_cast<uint8_t*>(this) + kHeaderSize); }
  const FreeLinks* freeLinks() const {
    return reinterpret_cast<const FreeLinks*>(reinterpret_cast<const uint8_t*>(this) + kHeaderSize);
  }
  uint8_t* payload() { return reinterpret_cast<uint8_t*>(this) + kHeaderSize; }
};

AppArena::~AppArena() { reset(); }

size_t AppArena::alignUp16(size_t n) { return (n + 15u) & ~size_t(15u); }

size_t AppArena::binIndex(size_t blockSize) {
  static constexpr size_t kBinMax[kNumBins - 1] = {32,  48,   64,   96,   128,  192,   256,  384,
                                                   512, 1024, 2048, 4096, 8192, 16384, 65536};
  for (size_t i = 0; i < kNumBins - 1; ++i) {
    if (blockSize <= kBinMax[i]) return i;
  }
  return kNumBins - 1;
}

AppArena::BlockHeader* AppArena::blockAt(uint32_t offset) const {
  if (offset == kNullOffset || offset >= capacity_) return nullptr;
  return reinterpret_cast<BlockHeader*>(slab_ + offset);
}

uint32_t AppArena::offsetOf(const BlockHeader* blk) const {
  return static_cast<uint32_t>(reinterpret_cast<const uint8_t*>(blk) - slab_);
}

AppArena::BlockHeader* AppArena::nextPhysical(const BlockHeader* blk) const {
  const uint32_t nextOff = offsetOf(blk) + static_cast<uint32_t>(blk->blockSize());
  return (nextOff < capacity_) ? blockAt(nextOff) : nullptr;
}

AppArena::BlockHeader* AppArena::prevPhysical(const BlockHeader* blk) const {
  if (blk->prevSize == 0) return nullptr;
  const uint32_t curOff = offsetOf(blk);
  if (blk->prevSize > curOff) return nullptr;
  return blockAt(curOff - blk->prevSize);
}

void AppArena::insertFreeBlock(BlockHeader* blk) {
  const size_t bin = binIndex(blk->blockSize());
  const uint32_t off = offsetOf(blk);
  FreeLinks* links = blk->freeLinks();
  links->prevOffset = kNullOffset;
  links->nextOffset = freeHeads_[bin];
  if (freeHeads_[bin] != kNullOffset) {
    if (BlockHeader* head = blockAt(freeHeads_[bin])) {
      head->freeLinks()->prevOffset = off;
    }
  }
  freeHeads_[bin] = off;
}

void AppArena::removeFreeBlock(BlockHeader* blk) {
  const size_t bin = binIndex(blk->blockSize());
  FreeLinks* links = blk->freeLinks();
  if (links->prevOffset != kNullOffset) {
    if (BlockHeader* prev = blockAt(links->prevOffset)) {
      prev->freeLinks()->nextOffset = links->nextOffset;
    }
  } else {
    freeHeads_[bin] = links->nextOffset;
  }
  if (links->nextOffset != kNullOffset) {
    if (BlockHeader* next = blockAt(links->nextOffset)) {
      next->freeLinks()->prevOffset = links->prevOffset;
    }
  }
  links->prevOffset = kNullOffset;
  links->nextOffset = kNullOffset;
}

void AppArena::initFreeBlock() {
  std::fill(std::begin(freeHeads_), std::end(freeHeads_), kNullOffset);
  usedBytes_ = 0;
  peakBytes_ = 0;
  auto* first = reinterpret_cast<BlockHeader*>(slab_);
  first->prevSize = 0;
  first->requestedSize = 0;
  first->setSizeAndAllocated(capacity_, false);
  insertFreeBlock(first);
}

bool AppArena::init(size_t quotaBytes) {
  reset();
  const size_t clamped = std::clamp(quotaBytes, kMinQuotaBytes, kMaxQuotaBytes) & ~size_t(15u);

  HalMemory::PsramBuffer psram = HalMemory::allocatePsram(clamped);
  if (psram) {
    slab_ = psram.release();
    ownsPsramBuffer_ = true;
    ownsMallocBuffer_ = false;
    capacity_ = clamped;
    initFreeBlock();
    return true;
  }

#if defined(SIMULATOR) || defined(APP_ARENA_HOST_TEST)
  slab_ = static_cast<uint8_t*>(std::malloc(clamped));
  if (slab_) {
    ownsPsramBuffer_ = false;
    ownsMallocBuffer_ = true;
    capacity_ = clamped;
    initFreeBlock();
    return true;
  }
#endif

  LOG_ERR("ARENA", "Failed to allocate %u bytes PSRAM arena", static_cast<unsigned>(clamped));
  return false;
}

bool AppArena::initWithBuffer(uint8_t* buffer, size_t sizeBytes) {
  reset();
  if (!buffer || sizeBytes < 64) return false;
  const uintptr_t raw = reinterpret_cast<uintptr_t>(buffer);
  const uintptr_t aligned = (raw + 15u) & ~uintptr_t(15u);
  const size_t lost = static_cast<size_t>(aligned - raw);
  if (sizeBytes <= lost) return false;
  const size_t alignedCap = (sizeBytes - lost) & ~size_t(15u);
  if (alignedCap < kMinBlockSize) return false;

  slab_ = reinterpret_cast<uint8_t*>(aligned);
  ownsPsramBuffer_ = false;
  ownsMallocBuffer_ = false;
  capacity_ = alignedCap;
  initFreeBlock();
  return true;
}

void AppArena::reset() {
  if (slab_) {
    if (ownsPsramBuffer_) {
      HalMemory::PsramBuffer tmp(slab_);
      tmp.reset();
    } else if (ownsMallocBuffer_) {
      std::free(slab_);
    }
  }
  slab_ = nullptr;
  ownsPsramBuffer_ = false;
  ownsMallocBuffer_ = false;
  capacity_ = 0;
  usedBytes_ = 0;
  peakBytes_ = 0;
  std::fill(std::begin(freeHeads_), std::end(freeHeads_), kNullOffset);
}

void* AppArena::alloc(size_t size) {
  if (!slab_) return nullptr;
  const size_t wanted = std::max<size_t>(1, size);
  if (wanted > capacity_) return nullptr;
  const size_t neededBlock = std::max(kMinBlockSize, kHeaderSize + alignUp16(wanted));
  if (neededBlock > capacity_) return nullptr;

  BlockHeader* chosen = nullptr;
  for (size_t bin = binIndex(neededBlock); bin < kNumBins && !chosen; ++bin) {
    uint32_t curOff = freeHeads_[bin];
    while (curOff != kNullOffset) {
      BlockHeader* cand = blockAt(curOff);
      if (!cand) break;
      if (cand->blockSize() >= neededBlock) {
        chosen = cand;
        break;
      }
      curOff = cand->freeLinks()->nextOffset;
    }
  }

  if (!chosen) return nullptr;

  removeFreeBlock(chosen);
  const size_t origSize = chosen->blockSize();
  const size_t remainder = origSize - neededBlock;

  if (remainder >= kMinBlockSize) {
    chosen->setSizeAndAllocated(neededBlock, true);
    chosen->requestedSize = static_cast<uint32_t>(wanted);

    BlockHeader* split = nextPhysical(chosen);
    split->prevSize = static_cast<uint32_t>(neededBlock);
    split->requestedSize = 0;
    split->setSizeAndAllocated(remainder, false);
    if (BlockHeader* afterSplit = nextPhysical(split)) {
      afterSplit->prevSize = static_cast<uint32_t>(remainder);
    }
    insertFreeBlock(split);
    usedBytes_ += neededBlock;
  } else {
    chosen->setSizeAndAllocated(origSize, true);
    chosen->requestedSize = static_cast<uint32_t>(wanted);
    usedBytes_ += origSize;
  }

  peakBytes_ = std::max(peakBytes_, usedBytes_);
  return chosen->payload();
}

void AppArena::free(void* ptr) {
  if (!ptr || !slab_) return;
  auto* addr = static_cast<uint8_t*>(ptr);
  if (addr < slab_ + kHeaderSize || addr >= slab_ + capacity_) {
    LOG_ERR("ARENA", "free() pointer outside arena");
    return;
  }

  BlockHeader* blk = reinterpret_cast<BlockHeader*>(addr - kHeaderSize);
  if (blk->magic != kArenaMagicAllocated || !blk->isAllocated()) {
    LOG_ERR("ARENA", "free() corrupt or double-free block");
    return;
  }

  const size_t freedSize = blk->blockSize();
  usedBytes_ = (usedBytes_ >= freedSize) ? (usedBytes_ - freedSize) : 0;
  blk->requestedSize = 0;
  blk->setSizeAndAllocated(freedSize, false);

  // Coalesce forward
  if (BlockHeader* next = nextPhysical(blk)) {
    if (!next->isAllocated()) {
      removeFreeBlock(next);
      const size_t merged = blk->blockSize() + next->blockSize();
      blk->setSizeAndAllocated(merged, false);
      if (BlockHeader* after = nextPhysical(blk)) {
        after->prevSize = static_cast<uint32_t>(merged);
      }
    }
  }

  // Coalesce backward
  if (BlockHeader* prev = prevPhysical(blk)) {
    if (!prev->isAllocated()) {
      removeFreeBlock(prev);
      const size_t merged = prev->blockSize() + blk->blockSize();
      prev->setSizeAndAllocated(merged, false);
      if (BlockHeader* after = nextPhysical(prev)) {
        after->prevSize = static_cast<uint32_t>(merged);
      }
      blk = prev;
    }
  }

  insertFreeBlock(blk);
}

void* AppArena::realloc(void* ptr, size_t newSize) {
  if (!ptr) return alloc(newSize);
  if (newSize == 0) {
    free(ptr);
    return nullptr;
  }
  if (!slab_ || newSize > capacity_) return nullptr;

  auto* addr = static_cast<uint8_t*>(ptr);
  if (addr < slab_ + kHeaderSize || addr >= slab_ + capacity_) return nullptr;
  BlockHeader* blk = reinterpret_cast<BlockHeader*>(addr - kHeaderSize);
  if (blk->magic != kArenaMagicAllocated || !blk->isAllocated()) return nullptr;

  const size_t neededBlock = std::max(kMinBlockSize, kHeaderSize + alignUp16(newSize));
  const size_t curBlockSize = blk->blockSize();

  if (neededBlock <= curBlockSize) {
    const size_t remainder = curBlockSize - neededBlock;
    blk->requestedSize = static_cast<uint32_t>(newSize);
    if (remainder >= kMinBlockSize) {
      blk->setSizeAndAllocated(neededBlock, true);
      BlockHeader* split = nextPhysical(blk);
      split->prevSize = static_cast<uint32_t>(neededBlock);
      split->requestedSize = 0;
      split->setSizeAndAllocated(remainder, false);
      usedBytes_ -= remainder;
      if (BlockHeader* after = nextPhysical(split)) {
        if (!after->isAllocated()) {
          removeFreeBlock(after);
          const size_t merged = remainder + after->blockSize();
          split->setSizeAndAllocated(merged, false);
          if (BlockHeader* after2 = nextPhysical(split)) {
            after2->prevSize = static_cast<uint32_t>(merged);
          }
        } else {
          after->prevSize = static_cast<uint32_t>(remainder);
        }
      }
      insertFreeBlock(split);
    }
    return ptr;
  }

  // Try growing in-place into the following free block
  if (BlockHeader* next = nextPhysical(blk)) {
    if (!next->isAllocated() && curBlockSize + next->blockSize() >= neededBlock) {
      removeFreeBlock(next);
      const size_t combined = curBlockSize + next->blockSize();
      const size_t remainder = combined - neededBlock;
      if (remainder >= kMinBlockSize) {
        blk->setSizeAndAllocated(neededBlock, true);
        blk->requestedSize = static_cast<uint32_t>(newSize);
        BlockHeader* split = nextPhysical(blk);
        split->prevSize = static_cast<uint32_t>(neededBlock);
        split->requestedSize = 0;
        split->setSizeAndAllocated(remainder, false);
        if (BlockHeader* after = nextPhysical(split)) {
          after->prevSize = static_cast<uint32_t>(remainder);
        }
        insertFreeBlock(split);
        usedBytes_ += (neededBlock - curBlockSize);
      } else {
        blk->setSizeAndAllocated(combined, true);
        blk->requestedSize = static_cast<uint32_t>(newSize);
        if (BlockHeader* after = nextPhysical(blk)) {
          after->prevSize = static_cast<uint32_t>(combined);
        }
        usedBytes_ += (combined - curBlockSize);
      }
      peakBytes_ = std::max(peakBytes_, usedBytes_);
      return ptr;
    }
  }

  void* moved = alloc(newSize);
  if (!moved) return nullptr;
  const size_t copyBytes = std::min<size_t>(blk->requestedSize, newSize);
  std::memcpy(moved, ptr, copyBytes);
  free(ptr);
  return moved;
}

void* AppArena::luaAlloc(void* ud, void* ptr, size_t, size_t nsize) {
  auto* arena = static_cast<AppArena*>(ud);
  if (!arena) return nullptr;
  if (nsize == 0) {
    arena->free(ptr);
    return nullptr;
  }
  if (!ptr) {
    return arena->alloc(nsize);
  }
  return arena->realloc(ptr, nsize);
}

bool AppArena::verifyIntegrity(size_t* outBlockCount) const {
  if (!slab_) return false;
  uint32_t off = 0;
  uint32_t prevSize = 0;
  size_t totalAlloc = 0;
  size_t blocks = 0;
  while (off < capacity_) {
    const BlockHeader* blk = blockAt(off);
    if (!blk) return false;
    const uint32_t expectedMagic = blk->isAllocated() ? kArenaMagicAllocated : kArenaMagicFree;
    if (blk->magic != expectedMagic || blk->prevSize != prevSize) return false;
    const size_t bsz = blk->blockSize();
    if (bsz < kMinBlockSize || off + bsz > capacity_) return false;
    if (blk->isAllocated()) totalAlloc += bsz;
    prevSize = static_cast<uint32_t>(bsz);
    off += static_cast<uint32_t>(bsz);
    ++blocks;
  }
  if (off != capacity_ || totalAlloc != usedBytes_) return false;
  if (outBlockCount) *outBlockCount = blocks;
  return true;
}

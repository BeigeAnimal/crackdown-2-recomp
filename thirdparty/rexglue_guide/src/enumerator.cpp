#include "enumerator.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <rex/system/kernel_state.h>
#include <rex/system/xtypes.h>

#include "guest.h"

namespace rexglue_guide::enumerator {

uint8_t* StaticEnumerator::AppendItem() {
  items_.resize(items_.size() + item_size());
  ++count_;
  return items_.data() + items_.size() - item_size();
}

uint32_t StaticEnumerator::WriteItems(uint32_t, uint8_t* buffer, uint32_t* written_count) {
  const uint32_t count = std::min<uint32_t>(count_ - current_, uint32_t(items_per_enumerate()));
  if (!count) return kNoMoreFiles;
  std::memcpy(buffer, items_.data() + size_t(current_) * item_size(), size_t(count) * item_size());
  current_ += count;
  if (written_count) *written_count = count;
  return 0;
}

uint32_t Create(std::unique_ptr<Enumerator> e, uint32_t user, uint32_t app, uint32_t open, uint32_t close,
                uint32_t flags, uint32_t extra, uint8_t** private_data) {
  if (private_data) *private_data = nullptr;
  auto* ks = rex::system::KernelState::shared();
  if (!ks || !e) return 0;
  // Transfer ownership to XObject refcount (object_table retains it on Initialize).
  Enumerator* raw = e.release();
  void* extra_buf = nullptr;
  const rex::X_STATUS st = raw->Initialize(user, app, open, close, flags, extra, extra ? &extra_buf : nullptr);
  if (XFAILED(st)) {
    raw->Release();
    return 0;
  }
  if (private_data && extra && extra_buf) {
    *private_data = static_cast<uint8_t*>(extra_buf);
  }
  const uint32_t handle = raw->handle();
  // Release our local creation ref; the object table holds the guest handle ref.
  raw->Release();
  return handle;
}

}  // namespace rexglue_guide::enumerator

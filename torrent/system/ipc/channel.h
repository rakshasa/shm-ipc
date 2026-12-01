#ifndef LIBTORRENT_TORRENT_SYSTEM_IPC_CHANNEL_H
#define LIBTORRENT_TORRENT_SYSTEM_IPC_CHANNEL_H

#include <torrent/common.h>

// Channels are intended for one writer, one reader, of data blocks less than ~1/10th the channel
// size.
//
// Querying available write space selects the largest of the contiguous free spaces, so when
// wrapping the free space may be smaller than total free space.
//
// A write that doesn't fit at the end of the buffer is split into two records with the same id if
// at least 'split_threshold' bytes remain at the end, otherwise it is written whole after the wrap.

namespace torrent::system::ipc {

class LIBTORRENT_EXPORT Channel {
public:
  struct [[gnu::packed]] header_type {
    uint32_t    size{};
    uint32_t    id{};
    char        data[];
  };

  using write_func = std::function<void(void* data, uint32_t size)>;

  static constexpr uint32_t flag_polling     = 0x1;
  static constexpr uint32_t flag_interrupted = 0x2;

  static constexpr uint32_t header_size      = sizeof(header_type);
  static constexpr uint32_t cache_line_size  = LT_SMP_CACHE_BYTES;

  // Minimum space left at the end of the buffer for a write to be split instead of wrapped.
  static constexpr uint32_t split_threshold  = 4 * cache_line_size;

  void                initialize(uint32_t size);

  auto&               consumer_state();
  auto&               producer_state();

  // Check if the producer or consumer is polling and not already interrupted.
  //
  // TODO: Adaptive batching & watermark heuristics to prevent sleep/wake thrashing:
  //
  // - Reader asleep (buffer empty): commit small first chunk (~25%) to wake reader early, then fill rest.
  // - Both light (latency-focused): commit & wake immediately (or tiny batches) to keep data hot in L1/L2 cache.
  // - Heavy reader / light writer: let writer fill 100% and sleep; wake writer only after draining 50-75%.
  // - Heavy writer / both heavy or variable: batch ~25-50% chunks before waking; wake writer at ~50% free.

  bool                should_wake_consumer();
  bool                should_wake_producer();

  // Like POSIX write(), returns the number of payload bytes written which may be less than 'size',
  // or -1 with errno set to EAGAIN if there is no space.
  //
  // 'wake_reader' is set if the reader should be woken; when it was possibly out of data, or at
  // least 'write_threshold' bytes are unread.
  //
  // TODO: Add a write() that takes a callback to fill the data.

  int                 write(uint32_t id, uint32_t size, void* data);
  int                 write(uint32_t id, uint32_t size, write_func fill_data);

  uint32_t            write_threshold() const { return m_write_threshold; }
  void                set_write_threshold(uint32_t threshold) { m_write_threshold = threshold; }

  header_type*        read_header();
  void                consume_header(header_type* header);

private:
  Channel() = delete;
  ~Channel() = delete;

  inline header_type* header_at_offset(uint32_t offset);

  bool                verify_read_header(header_type* header);

  uint32_t            write_to_header(uint32_t id, uint32_t offset, uint32_t size, void* data);
  void                write_padding_header(uint32_t offset);

  // Constant values:

  uint32_t              m_size{};

  // Only used by the writer:

  uint32_t              m_write_threshold{};

  align_cacheline

  std::atomic<uint32_t> m_read_offset{};
  std::atomic<uint32_t> m_write_offset{};

  std::atomic<uint32_t> m_consumer_state{};
  std::atomic<uint32_t> m_producer_state{};

  align_cacheline

  char                  m_addr[];
};

inline auto& Channel::consumer_state() { return m_consumer_state; }
inline auto& Channel::producer_state() { return m_producer_state; }

inline bool
Channel::should_wake_consumer() {
  uint32_t expected = flag_polling;
  return m_consumer_state.compare_exchange_strong(expected, expected | flag_interrupted, std::memory_order_acq_rel, std::memory_order_acquire);
}

inline bool
Channel::should_wake_producer() {
  uint32_t expected = flag_polling;
  return m_producer_state.compare_exchange_strong(expected, expected | flag_interrupted, std::memory_order_acq_rel, std::memory_order_acquire);
}

} // namespace torrent::system::ipc

#endif

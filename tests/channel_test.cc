#include "torrent/system/ipc/channel.h"

#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using torrent::system::ipc::Channel;

namespace {

struct TestChannel {
  static constexpr uint32_t size = sizeof(Channel) + 8 * Channel::cache_line_size;
  void* memory = std::aligned_alloc(Channel::cache_line_size, size);
  Channel* channel = static_cast<Channel*>(memory);

  TestChannel() {
    assert(memory != nullptr);
    std::memset(memory, 0, size);
    channel->initialize(size);
  }

  ~TestChannel() { std::free(memory); }
};

void consume(Channel* channel, uint32_t id, const std::string& expected) {
  auto* header = channel->read_header();
  assert(header != nullptr);
  assert(header->id == id);
  assert(header->size == expected.size());
  assert(std::string(header->data, header->size) == expected);
  channel->consume_header(header);
}

void test_direct_write() {
  TestChannel test;
  std::string payload(200, 'a');
  size_t position = 0;
  int calls = 0;
  auto fill = [&](void* dest, uint32_t size) {
    ++calls;
    std::memcpy(dest, payload.data() + position, size);
    position += size;
  };

  assert(test.channel->write(1, payload.size(), Channel::write_func(fill)) == 200);
  assert(calls == 1 && position == payload.size());
  consume(test.channel, 1, payload);
  assert(test.channel->read_header() == nullptr);
}

void test_split_and_exception() {
  TestChannel test;
  std::string first(200, 'a');
  std::string second(100, 'b');
  std::string payload(200, 'c');
  assert(test.channel->write(1, first.size(), first.data()) == 200);
  assert(test.channel->write(2, second.size(), second.data()) == 100);
  consume(test.channel, 1, first);

  int calls = 0;
  try {
    test.channel->write(3, payload.size(), Channel::write_func([&](void* dest, uint32_t size) {
      std::memset(dest, 'x', size);
      if (++calls == 2)
        throw std::runtime_error("fill failed");
    }));
    assert(false);
  } catch (const std::runtime_error&) {
    assert(calls == 2);
  }

  size_t position = 0;
  std::vector<uint32_t> chunks;
  assert(test.channel->write(3, payload.size(), Channel::write_func([&](void* dest, uint32_t size) {
    chunks.push_back(size);
    std::memcpy(dest, payload.data() + position, size);
    position += size;
  })) == 200);
  assert((chunks == std::vector<uint32_t>{120, 80}));
  consume(test.channel, 2, second);
  consume(test.channel, 3, payload.substr(0, 120));
  consume(test.channel, 3, payload.substr(120));
  assert(test.channel->read_header() == nullptr);
}

void test_partial_and_full() {
  TestChannel test;
  std::string payload(200, 'd');
  assert(test.channel->write(1, payload.size(), payload.data()) == 200);
  assert(test.channel->write(2, payload.size(), payload.data()) == 200);

  int calls = 0;
  auto fill = [&](void* dest, uint32_t size) {
    ++calls;
    std::memset(dest, 'e', size);
  };
  errno = 0;
  assert(test.channel->write(3, payload.size(), Channel::write_func(fill)) == -1);
  assert(errno == EAGAIN && calls == 0);

  consume(test.channel, 1, payload);
  assert(test.channel->write(3, payload.size(), Channel::write_func(fill)) == 184);
  assert(calls == 1);
  consume(test.channel, 2, payload);
  consume(test.channel, 3, std::string(184, 'e'));
}

void test_threshold_and_invalid_input() {
  TestChannel test;
  std::string first(200, 'a');
  std::string second(100, 'b');
  assert(test.channel->write(1, first.size(), first.data()) == 200);
  assert(test.channel->write(2, second.size(), second.data()) == 100);
  consume(test.channel, 1, first);
  test.channel->set_write_threshold(400);

  int calls = 0;
  Channel::write_func fill = [&](void*, uint32_t) { ++calls; };
  errno = 0;
  assert(test.channel->write(3, 400, fill) == -1);
  assert(errno == EAGAIN && calls == 0);

  try {
    test.channel->write(0, 1, fill);
    assert(false);
  } catch (const std::exception&) {
  }
  try {
    test.channel->write(3, 1, Channel::write_func{});
    assert(false);
  } catch (const std::exception&) {
  }
  try {
    test.channel->write(3, 0, fill);
    assert(false);
  } catch (const std::exception&) {
  }
  assert(calls == 0);
  consume(test.channel, 2, second);
  assert(test.channel->read_header() == nullptr);
}

void test_exception_on_empty_channel() {
  TestChannel test;
  try {
    test.channel->write(1, 10, Channel::write_func([](void*, uint32_t) {
      throw std::runtime_error("fill failed");
    }));
    assert(false);
  } catch (const std::runtime_error&) {
  }
  assert(test.channel->read_header() == nullptr);
}

} // namespace

int main() {
  test_direct_write();
  test_split_and_exception();
  test_partial_and_full();
  test_threshold_and_invalid_input();
  test_exception_on_empty_channel();
}

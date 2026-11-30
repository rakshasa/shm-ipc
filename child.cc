#include "shm-common.h"

#include <algorithm>
#include <iostream>
#include <signal.h>

#include "torrent/common.h"

#include "torrent/exceptions.h"
#include "torrent/system/poll.h"
#include "torrent/system/ipc/channel.h"
#include "torrent/system/ipc/control_fd.h"
#include "torrent/system/ipc/router.h"
#include "torrent/system/ipc/segment.h"


struct ChildHandler {
  void on_read(void* data, uint32_t size);

  void on_error(void* data, uint32_t size) {
    std::cout << "CHILD:HANDLER: received error:   id:" << id << " size:" << size << " : " << std::string(static_cast<char*>(data), size) << std::endl;
    throw std::runtime_error("CHILD:HANDLER throwing error as test");
  }

  torrent::system::ipc::Router*     router;
  uint32_t                  id;
  std::vector<TestHandler*> channels;
};

void
ChildHandler::on_read(void* data, uint32_t size) {
  if (size == 0) {
    std::cout << "CHILD:HANDLER: received close message: id:" << id << std::endl;
    return;
  }

  // Add a new channel id:
  if (size != sizeof(NewChannelMessage))
    throw std::runtime_error("CHILD:HANDLER: received message with invalid size for new channel message");

  auto* msg = static_cast<NewChannelMessage*>(data);
  std::cout << "CHILD:HANDLER: received new channel message with id: " << msg->id << std::endl;

  auto handler = new TestHandler{};
  handler->id = msg->id;

  channels.push_back(handler);

  router->register_handler(handler->id,
                           [handler](void* data, uint32_t size) { handler->on_read(data, size); },
                           [handler](void* data, uint32_t size) { handler->on_error(data, size); });
}


//
// Child process:
//

constexpr auto message_interval = 2s;

void
child_process(torrent::system::ipc::Router* router) {
  // std::this_thread::sleep_for(20s);

  g_poll = torrent::system::Poll::create();

  register_signal_shutdown();

  // router->control_fd().register_interrupt_handler([]()                  { });
  //router->control_fd().register_interrupt_handler([]()                  { std::cout << "CHILD: received control interrupt" << std::endl; });
  router->control_fd().register_message_handler([](auto msg)            { handle_control_message("CHILD:CONTROL", msg); });
  router->control_fd().register_closed_handler([router](int error_code) { handle_control_closed(router, "CHILD:CONTROL", error_code); });
  router->control_fd().register_shutdown_handler([](bool graceful)      { handle_control_shutdown("CHILD:CONTROL", graceful); });

  std::cout << "CHILD: started: fd." << std::endl;

  auto child_handler = new ChildHandler{};
  child_handler->id = 1;
  child_handler->router = router;

  router->register_handler(1,
                           [child_handler](void* data, uint32_t size) { child_handler->on_read(data, size); },
                           [child_handler](void* data, uint32_t size) { child_handler->on_error(data, size); });

  std::chrono::steady_clock::time_point shutdown_timestamp{};

  [[maybe_unused]] auto start_time = std::chrono::steady_clock::now();
  auto                  last_write = std::chrono::steady_clock::now();

  router->open_fds();

  try {

    torrent::this_thread::poll()->init_thread();

    for (int i = 0; ; ++i) {
      if (g_should_shutdown) {

        if (g_control_fd_closed) {
          if (g_should_graceful_shutdown)
            std::cout << "CHILD: control fd closed, graceful shutdown complete, exiting." << std::endl;
          else if (g_should_forced_shutdown)
            std::cout << "CHILD: control fd closed, forceful shutdown complete, exiting." << std::endl;
          else
            std::cout << "CHILD: control fd closed, shutdown was of unknown type, exiting." << std::endl;

          // std::cout << "CHILD: control fd closed, exiting immediately." << std::endl;
          break;
        }

        // TODO: Graceful shutdown should wait for all channels to be closed, or time out.

        if (g_should_graceful_shutdown) {
          std::cout << "CHILD: graceful shutdown signal received, exiting immediately..." << std::endl;
          break;
        }

        if (g_should_forced_shutdown) {
          std::cout << "CHILD: forceful shutdown signal received, exiting immediately..." << std::endl;
          break;
        }

        if (shutdown_timestamp.time_since_epoch() == 0s) {
          shutdown_timestamp = std::chrono::steady_clock::now();

          std::cout << "CHILD: shutdown signal received, waiting for graceful shutdown..." << std::endl;

          router->send_graceful_shutdown();
          continue;
        }

        if (std::chrono::steady_clock::now() - shutdown_timestamp > 5s) {
          std::cout << "CHILD: graceful shutdown timeout exceeded, exiting..." << std::endl;
          router->send_forceful_shutdown();
          break;
        }
      }

      // std::cout << "CHILD: checking for message..." << std::endl;

      if (std::chrono::steady_clock::now() - last_write > message_interval) {
        std::cout << "CHILD: writing message..." << std::endl;

        if (child_handler->channels.empty()) {
          std::cout << "CHILD: no channels to write to, waiting..." << std::endl;
          last_write = std::chrono::steady_clock::now();

          ///////////////////

        } else {
          uint32_t id = child_handler->channels[i % child_handler->channels.size()]->id;

          // const char* message = "Hello from CHILD process!";

          // Create 10000 byte message with not just x

          constexpr size_t message_size = 100000000;
          constexpr size_t chunk_size = message_size / 10;

          std::string message = "Hello from CHILD process! message #" + std::to_string(i) + " " + //std::string(10000, 'x');
            std::string(chunk_size, 'a') + std::string(chunk_size, 'b') + std::string(chunk_size, 'c') + std::string(chunk_size, 'd') + std::string(chunk_size, 'e') +
            std::string(chunk_size, 'f') + std::string(chunk_size, 'g') + std::string(chunk_size, 'h') + std::string(chunk_size, 'i') + std::string(chunk_size, 'j');

          // while (!router->write(id, strlen(message) + 1, (void*)message)) {
          // if (router->write(id, strlen(message), (void*)message) < 0) {
          //   std::cout << "CHILD: channel full, waiting..." << std::endl;
          //   std::this_thread::sleep_for(100ms);

          //   i--;

          //   /////////////
          // } else {
          //   last_write = std::chrono::steady_clock::now();
          // }

          router->write_async([id, message = std::move(message), pos=size_t{}](auto* channel) mutable {
              std::cout << "CHILD: writing message to channel id:" << id << " size:" << message.size() << " pos:" << pos << std::endl;

              if (pos >= message.size())
                return 0;

              errno = 0;

              auto remaining = message.size() - pos;
              auto written   = channel->write(id, remaining, (void*)(message.data() + pos));

              if (written == -1) {
                if (errno == EAGAIN) {
                  std::cout << "CHILD: channel full, waiting..." << std::endl;
                  return -1;
                } else {
                  std::cout << "CHILD: write error: " << strerror(errno) << std::endl;
                  return -1;
                }
              }

              pos += written;

              if (pos >= message.size()) {
                std::cout << "CHILD: wrote message to channel id:" << id << " size:" << message.size() << std::endl;
                return 0;
              }

              std::cout << "CHILD: wrote " << written << " bytes to channel id:" << id << ", remaining: " << (message.size() - pos) << std::endl;
              return written;
            });

          last_write = std::chrono::steady_clock::now();
        }
      }

      // // send SIGSEGV to self after 30 seconds to test that parent detects it and exits.
      // if (std::chrono::steady_clock::now() - start_time > 30s) {
      //   std::cout << "CHILD: sending SIGSEGV to self to test parent shutdown on child crash..." << std::endl;
      //   raise(SIGSEGV);
      // }

      //
      // Thread:
      //

      router->process_reads_pre_polling();

      // TODO: Add a sleep here to test flags for avoiding interrupts.

      auto timeout = message_interval - (std::chrono::steady_clock::now() - last_write);

      // std::cout << "CHILD: calculated timeout: " << std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count() << " ms" << std::endl;

      if (timeout < std::chrono::steady_clock::duration::zero())
        timeout = std::chrono::steady_clock::duration::zero();

      // if (!m_scheduler->empty())
      //   timeout = std::min(timeout, m_scheduler->next_timeout());

      std::cout << "CHILD: polling with timeout: " << std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count() << " ms" << std::endl;

      [[maybe_unused]] int event_count = torrent::this_thread::poll()->do_poll(std::chrono::duration_cast<std::chrono::microseconds>(timeout).count());

      router->process_reads_post_polling();

      if (event_count > 0) {
        std::cout << "CHILD: poll returned with event count: " << event_count << std::endl;

        torrent::this_thread::poll()->process();
      }
    }

  } catch (...) {
    router->close_fds();
    torrent::this_thread::poll()->cleanup_thread();

    throw;
  }

  router->close_fds();
  torrent::this_thread::poll()->cleanup_thread();
}

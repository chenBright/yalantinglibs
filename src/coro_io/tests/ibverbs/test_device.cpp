#include <ylt/coro_io/ibverbs/ib_device.hpp>

#include "doctest.h"

using namespace coro_io;

TEST_CASE("test device list") {
  auto& inst = detail::ib_devices_t::instance();
  auto list = inst.get_devices();
  CHECK(!list.empty());
  CHECK(inst.size());
  auto dev = inst.at(list[0]->name);
  CHECK(dev != nullptr);

  CHECK(inst.at("") == dev);

  for (auto dev : list) {
    ELOG_INFO << dev->dev_name;
  }

  CHECK_THROWS_AS(inst[inst.size()], std::out_of_range);
  CHECK_THROWS_AS(inst.at("no such a device"), std::out_of_range);
}

TEST_CASE("test device") {
  auto dev = ib_device_t::create({});

  auto name = dev->name();
  CHECK(!name.empty());
  auto ctx = dev->context();
  CHECK(ctx);
  auto pd = dev->pd();
  CHECK(pd);
  CHECK(dev->port() == 1);
  CHECK(dev->gid_index() >= 0);
  auto& attr = dev->attr();
}

TEST_CASE("test device invalid") {
  CHECK_THROWS_AS(ib_device_t::create({"", 3}), std::system_error);
  CHECK_THROWS_AS(ib_device_t::create({"no such"}), std::out_of_range);
}

TEST_CASE("device watcher stops across threads and unregisters") {
  using manager = ib_device_t::async_event_watcher_manager_t;
  using state = ib_device_t::async_event_watcher_state_t;
  state uninitialized;
  uninitialized.stop();
  CHECK(uninitialized.stopped);

  auto& pool = g_io_context_pool();
  for (int i = 0; i < 16; ++i) {
    auto dev = ib_device_t::create({});
    // Inspect the registry only on the watcher's single-threaded executor.
    using watcher_ptr = std::shared_ptr<state>;
    using executor_ptr = coro_io::ExecutorWrapper<>*;
    auto lookup = [key = dev.get()](executor_ptr executor) {
      auto p = std::make_shared<std::promise<std::shared_ptr<state>>>();
      auto result = p->get_future();
      executor->schedule([p, executor, key] {
        auto* table = executor->get_data<manager>(manager::key);
        p->set_value(table && table->count(key) ? table->at(key).lock()
                                                : nullptr);
      });
      return result.get();
    };
    auto executors = pool.get_all_executor();
    const auto hint = pool.current_io_context() % pool.pool_size();
    executor_ptr executor = nullptr;
    watcher_ptr watcher;
    const auto locate_deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(2);
    do {
      watcher = lookup(executors[hint].get());
      if (watcher) {
        executor = executors[hint].get();
        break;
      }
      for (auto& candidate : executors) {
        if (candidate.get() == executors[hint].get()) {
          continue;
        }
        watcher = lookup(candidate.get());
        if (watcher) {
          executor = candidate.get();
          break;
        }
      }
      if (executor) {
        break;
      }
      std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < locate_deadline);
    REQUIRE(watcher);
    auto lookup_registered = [&] {
      return lookup(executor);
    };
    std::thread closer([dev = std::move(dev)]() mutable {
      dev.reset();
    });
    if (i % 2) {
      watcher->stop();
    }
    closer.join();
    {
      std::lock_guard lock(watcher->mtx);
      CHECK(watcher->stopped);
      CHECK_FALSE(watcher->fd);
    }
    const auto unregister_deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (lookup_registered() &&
           std::chrono::steady_clock::now() < unregister_deadline) {
      std::this_thread::yield();
    }
    CHECK_FALSE(lookup_registered());
  }
}

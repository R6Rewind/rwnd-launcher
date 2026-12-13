#include "core/device_identity.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/util.h"

namespace rwnd::device_identity {

std::string HashComponent(std::string_view kind, std::string_view normalized) {
    std::string input;
    input.reserve(kind.size() + 1 + normalized.size());
    input.append(kind).append(":").append(normalized);
    return Sha256Hex(std::string_view(input));
}

struct Pending {
    std::mutex mutex;
    std::condition_variable ready;
    bool done = false;
    std::vector<Component> components;
};

std::shared_ptr<Pending> Begin(const Extra& extra) {
    static std::mutex startMutex;
    static std::shared_ptr<Pending> running;
    std::lock_guard lock(startMutex);
    if (running) {
        std::lock_guard state(running->mutex);
        if (!running->done) return running;
    }
    auto pending = std::make_shared<Pending>();
    try {
        std::thread([pending, extra] {
            std::vector<Component> components;
            try {
                components = Collect(extra).components;
            } catch (...) {
            }
            {
                std::lock_guard state(pending->mutex);
                pending->components = std::move(components);
                pending->done = true;
            }
            pending->ready.notify_all();
        }).detach();
    } catch (...) {
        return nullptr;
    }
    running = pending;
    return pending;
}

std::vector<Component> Finish(const std::shared_ptr<Pending>& pending, int timeoutMs) {
    if (!pending) return {};
    std::unique_lock state(pending->mutex);
    if (!pending->ready.wait_for(state, std::chrono::milliseconds(timeoutMs), [&] { return pending->done; })) return {};
    return pending->components;
}

}

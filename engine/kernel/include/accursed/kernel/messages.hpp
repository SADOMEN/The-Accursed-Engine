// Made by AI
#pragma once

#include <functional>
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace accursed {

namespace detail {
struct MessageHandler {
    std::function<void(const void*)> call;
    bool active = true;
};
} // namespace detail

// Keeps a handler listening. The handler stops when this is destroyed or reset.
class Subscription {
public:
    Subscription() = default;
    explicit Subscription(std::shared_ptr<detail::MessageHandler> handler) : handler_(std::move(handler)) {}
    Subscription(Subscription&& other) noexcept : handler_(std::move(other.handler_)) {}
    Subscription& operator=(Subscription&& other) noexcept {
        if (this != &other) {
            reset();
            handler_ = std::move(other.handler_);
        }
        return *this;
    }
    ~Subscription() { reset(); }

    void reset() noexcept {
        if (handler_) handler_->active = false;
        handler_.reset();
    }

private:
    std::shared_ptr<detail::MessageHandler> handler_;
};

// Lets modules tell each other things without knowing who is listening.
// Any copyable type can be a message. Handlers run at once, in the order they subscribed.
class MessageBus {
public:
    template <typename Message>
    [[nodiscard]] Subscription subscribe(std::function<void(const Message&)> handler) {
        auto entry = std::make_shared<detail::MessageHandler>();
        entry->call = [handler = std::move(handler)](const void* message) {
            handler(*static_cast<const Message*>(message));
        };
        handlers_[typeid(Message)].push_back(entry);
        return Subscription(std::move(entry));
    }

    template <typename Message>
    void publish(const Message& message) {
        const auto found = handlers_.find(typeid(Message));
        if (found == handlers_.end()) return;
        std::erase_if(found->second, [](const auto& handler) { return !handler->active; });
        // A copy, so a handler may subscribe or unsubscribe while it runs.
        const auto current = found->second;
        for (const auto& handler : current) {
            if (handler->active) handler->call(&message);
        }
    }

private:
    std::unordered_map<std::type_index, std::vector<std::shared_ptr<detail::MessageHandler>>> handlers_;
};

} // namespace accursed

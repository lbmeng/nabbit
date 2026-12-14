#pragma once

#include <atomic>
#include <mutex>

namespace nabbit {
// SDL builds a frame and Vulkan consumes its draw lists before the next
// NewFrame can recycle them. Never take the Vulkan lock on the SDL side.
struct ImGuiFrame {
    std::mutex lock;
    std::atomic<bool> visible{false};
    bool pending = false;
};

inline ImGuiFrame frame;
} // namespace nabbit

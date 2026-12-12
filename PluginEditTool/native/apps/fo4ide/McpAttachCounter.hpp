#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

#include <nlohmann/json.hpp>

// Invariant: the probe in attachMcpToGui and the counter in AppTarget must use this same tag.
inline constexpr const char* kMcpAttachProbe = "mcp-attach";

class McpAttachCounter {
public:
    void note(const nlohmann::json& args) {
        if (!args.is_array() || args.empty() || args[0] != kMcpAttachProbe) return;
        ++count_;
        last_ = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    nlohmann::json fields() const {
        return {{"mcpAttaches", count_.load()}, {"lastMcpAttachEpoch", last_.load()}};
    }

private:
    std::atomic<std::uint64_t> count_{0};
    std::atomic<long long> last_{0};
};

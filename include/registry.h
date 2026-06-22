#pragma once

#include "agent.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <fstream>
#include <mutex>
#include <optional>

namespace mad {

/**
 * @brief Agent Registry - maintains all registered agents
 */
class AgentRegistry {
public:
    static AgentRegistry& instance();

    // Agent management
    void register_agent(const AgentInfo& agent);
    void unregister_agent(const std::string& agent_id);
    std::optional<AgentInfo> get_agent(const std::string& agent_id) const;
    std::vector<AgentInfo> list_agents() const;
    std::vector<AgentInfo> find_agents_by_capability(Capability cap) const;

    // Persistence
    bool load_from_file(const std::string& path);
    bool save_to_file(const std::string& path) const;

    // Status
    std::unordered_map<std::string, AgentStatus> get_all_status() const;

private:
    AgentRegistry() = default;
    AgentRegistry(const AgentRegistry&) = delete;
    AgentRegistry& operator=(const AgentRegistry&) = delete;

    std::unordered_map<std::string, AgentInfo> agents_;
    mutable std::mutex mutex_;
};

} // namespace mad
#include "registry.h"
#include "json_util.h"
#include "logger.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#include <sstream>

namespace mad {

AgentRegistry& AgentRegistry::instance() {
    static AgentRegistry inst;
    return inst;
}

void AgentRegistry::register_agent(const AgentInfo& agent) {
    if (agent.id.empty()) {
        Logger::instance().warn("register_agent: refused empty id");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    agents_[agent.id] = agent;
    Logger::instance().debug("registered agent: " + agent.id);
}

void AgentRegistry::unregister_agent(const std::string& agent_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto n = agents_.erase(agent_id);
    if (n > 0) Logger::instance().debug("unregistered agent: " + agent_id);
}

std::optional<AgentInfo> AgentRegistry::get_agent(const std::string& agent_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = agents_.find(agent_id);
    if (it != agents_.end()) return it->second;
    return std::nullopt;
}

std::vector<AgentInfo> AgentRegistry::list_agents() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<AgentInfo> result;
    result.reserve(agents_.size());
    for (const auto& [_, a] : agents_) result.push_back(a);
    std::sort(result.begin(), result.end(),
              [](const AgentInfo& a, const AgentInfo& b) { return a.id < b.id; });
    return result;
}

std::vector<AgentInfo> AgentRegistry::find_agents_by_capability(Capability cap) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<AgentInfo> result;
    for (const auto& [_, a] : agents_) {
        if (std::find(a.capabilities.begin(), a.capabilities.end(), cap) != a.capabilities.end()) {
            result.push_back(a);
        }
    }
    return result;
}

bool AgentRegistry::load_from_file(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        Logger::instance().warn("load_from_file: cannot open " + path);
        return false;
    }
    std::stringstream buf;
    buf << file.rdbuf();
    const std::string text = buf.str();

    nlohmann::json j;
    try {
        j = nlohmann::json::parse(text);
    } catch (const std::exception& e) {
        Logger::instance().error(std::string("load_from_file: parse error: ") + e.what());
        return false;
    }

    Json::RegistrySnapshot snap;
    try {
        snap = Json::from_snapshot_json(j);
    } catch (const std::exception& e) {
        Logger::instance().error(std::string("load_from_file: schema error: ") + e.what());
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        agents_.clear();
        for (const auto& a : snap.agents) {
            if (!a.id.empty()) agents_[a.id] = a;
        }
    }
    Logger::instance().info("load_from_file: loaded "
                            + std::to_string(snap.agents.size()) + " agents from " + path);
    return true;
}

bool AgentRegistry::save_to_file(const std::string& path) const {
    Json::RegistrySnapshot snap;
    snap.version = "1.0.0";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap.agents.reserve(agents_.size());
        for (const auto& [_, a] : agents_) snap.agents.push_back(a);
    }
    std::sort(snap.agents.begin(), snap.agents.end(),
              [](const AgentInfo& a, const AgentInfo& b) { return a.id < b.id; });

    std::ofstream file(path);
    if (!file.is_open()) {
        Logger::instance().error("save_to_file: cannot open " + path);
        return false;
    }
    try {
        file << Json::to_json(snap).dump(2) << '\n';
    } catch (const std::exception& e) {
        Logger::instance().error(std::string("save_to_file: serialize error: ") + e.what());
        return false;
    }
    Logger::instance().info("save_to_file: wrote "
                            + std::to_string(snap.agents.size()) + " agents to " + path);
    return true;
}

std::unordered_map<std::string, AgentStatus> AgentRegistry::get_all_status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::unordered_map<std::string, AgentStatus> result;
    for (const auto& [id, a] : agents_) result[id] = a.status;
    return result;
}

} // namespace mad
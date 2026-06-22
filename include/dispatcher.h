#pragma once

#include "agent.h"
#include "registry.h"
#include <string>
#include <vector>
#include <future>
#include <functional>

namespace mad {

/**
 * @brief Dispatch result with agent identification
 */
struct DispatchResult {
    std::string agent_id;
    TaskResult result;
};

/**
 * @brief Core dispatcher for cross-agent task execution
 */
class AgentDispatcher {
public:
    explicit AgentDispatcher(AgentRegistry& registry);

    // Single task dispatch
    TaskResult dispatch(const std::string& agent_id,
                        const std::string& action,
                        const std::unordered_map<std::string, std::string>& params);

    // Parallel dispatch of independent tasks
    std::vector<DispatchResult> parallel_dispatch(const std::vector<Task>& tasks);

    // Chain dispatch for dependent tasks
    std::vector<DispatchResult> chain_dispatch(const std::vector<ChainStep>& steps);

    // Async variants
    std::future<TaskResult> dispatch_async(const std::string& agent_id,
                                           const std::string& action,
                                           const std::unordered_map<std::string, std::string>& params);

private:
    AgentRegistry& registry_;

    TaskResult dispatch_to_hermes(const std::string& action,
                                  const std::unordered_map<std::string, std::string>& params);
    TaskResult dispatch_to_kimi_webbridge(const std::string& action,
                                          const std::unordered_map<std::string, std::string>& params);
    TaskResult dispatch_to_ollama(const std::string& action,
                                  const std::unordered_map<std::string, std::string>& params);
    TaskResult dispatch_to_codex(const std::string& action,
                                 const std::unordered_map<std::string, std::string>& params);
    TaskResult dispatch_to_claude_code(const std::string& action,
                                       const std::unordered_map<std::string, std::string>& params);
};

} // namespace mad
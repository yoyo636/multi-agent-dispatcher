#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <memory>

namespace mad {

/**
 * @brief Agent capability enum
 */
enum class Capability {
    BrowserAutomation,
    CodeGeneration,
    CodeReview,
    PlatformIntegration,
    Memory,
    Feishu,
    Scheduling,
    LocalInference,
    GeneralReasoning,
    TaskPlanning,
    WebScraping,
    Screenshot,
    FormFill,
    TabManagement
};

/**
 * @brief Agent status
 */
enum class AgentStatus {
    Unknown,
    Running,
    Stopped,
    Error,
    Active
};

/**
 * @brief Agent information structure
 */
struct AgentInfo {
    std::string id;
    std::string name;
    std::string endpoint;
    std::vector<Capability> capabilities;
    AgentStatus status;
    std::unordered_map<std::string, std::string> methods;
};

/**
 * @brief Task definition for dispatching
 */
struct Task {
    std::string agent_id;
    std::string action;
    std::unordered_map<std::string, std::string> params;
};

/**
 * @brief Task result structure
 */
struct TaskResult {
    bool success;
    std::string data;
    std::string error;
    int http_code;
};

/**
 * @brief Chain task step
 */
struct ChainStep {
    std::string agent_id;
    std::string action;
    std::unordered_map<std::string, std::string> params;
};

} // namespace mad
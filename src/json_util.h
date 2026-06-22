#pragma once

// Unified JSON helpers for the dispatcher. Wraps nlohmann/json so the rest
// of the code doesn't depend on a specific JSON library choice.
//
// Header-only with inline functions: nlohmann/json is already heavy and
// json_util.h is in src/ (private include), so consumers are limited.

#include "agent.h"
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace mad {

namespace Json {

using nlohmann::json;

// ---------------------------------------------------------------------------
// Capability <-> string
// ---------------------------------------------------------------------------
inline const char* capability_to_string(Capability c) {
    switch (c) {
        case Capability::BrowserAutomation: return "BrowserAutomation";
        case Capability::CodeGeneration:    return "CodeGeneration";
        case Capability::CodeReview:        return "CodeReview";
        case Capability::PlatformIntegration: return "PlatformIntegration";
        case Capability::Memory:            return "Memory";
        case Capability::Feishu:            return "Feishu";
        case Capability::Scheduling:        return "Scheduling";
        case Capability::LocalInference:    return "LocalInference";
        case Capability::GeneralReasoning:  return "GeneralReasoning";
        case Capability::TaskPlanning:      return "TaskPlanning";
        case Capability::WebScraping:       return "WebScraping";
        case Capability::Screenshot:        return "Screenshot";
        case Capability::FormFill:          return "FormFill";
        case Capability::TabManagement:     return "TabManagement";
    }
    return "Unknown";
}

inline Capability capability_from_string(const std::string& s) {
    if (s == "BrowserAutomation")    return Capability::BrowserAutomation;
    if (s == "CodeGeneration")       return Capability::CodeGeneration;
    if (s == "CodeReview")           return Capability::CodeReview;
    if (s == "PlatformIntegration")  return Capability::PlatformIntegration;
    if (s == "Memory")               return Capability::Memory;
    if (s == "Feishu")               return Capability::Feishu;
    if (s == "Scheduling")           return Capability::Scheduling;
    if (s == "LocalInference")       return Capability::LocalInference;
    if (s == "GeneralReasoning")     return Capability::GeneralReasoning;
    if (s == "TaskPlanning")         return Capability::TaskPlanning;
    if (s == "WebScraping")          return Capability::WebScraping;
    if (s == "Screenshot")           return Capability::Screenshot;
    if (s == "FormFill")             return Capability::FormFill;
    if (s == "TabManagement")        return Capability::TabManagement;
    throw std::invalid_argument("Unknown capability: " + s);
}

inline std::string agent_status_to_string(AgentStatus s) {
    switch (s) {
        case AgentStatus::Unknown: return "Unknown";
        case AgentStatus::Running: return "Running";
        case AgentStatus::Stopped: return "Stopped";
        case AgentStatus::Error:   return "Error";
        case AgentStatus::Active:  return "Active";
    }
    return "Unknown";
}

inline AgentStatus agent_status_from_string(const std::string& s) {
    if (s == "Running") return AgentStatus::Running;
    if (s == "Stopped") return AgentStatus::Stopped;
    if (s == "Error")   return AgentStatus::Error;
    if (s == "Active")  return AgentStatus::Active;
    return AgentStatus::Unknown;
}

// ---------------------------------------------------------------------------
// AgentInfo <-> JSON
// ---------------------------------------------------------------------------
inline json to_json(const AgentInfo& agent) {
    json caps = json::array();
    for (auto c : agent.capabilities) caps.push_back(capability_to_string(c));

    return json{
        {"id",           agent.id},
        {"name",         agent.name},
        {"endpoint",     agent.endpoint},
        {"status",       agent_status_to_string(agent.status)},
        {"capabilities", std::move(caps)},
        {"methods",      agent.methods},
    };
}

inline AgentInfo from_json(const json& j) {
    AgentInfo a;
    a.id       = j.at("id").get<std::string>();
    a.name     = j.at("name").get<std::string>();
    a.endpoint = j.at("endpoint").get<std::string>();

    if (j.contains("status") && j["status"].is_string()) {
        a.status = agent_status_from_string(j["status"].get<std::string>());
    } else {
        a.status = AgentStatus::Unknown;
    }

    if (j.contains("capabilities") && j["capabilities"].is_array()) {
        for (const auto& c : j["capabilities"]) {
            if (c.is_string()) {
                a.capabilities.push_back(capability_from_string(c.get<std::string>()));
            }
        }
    }

    if (j.contains("methods") && j["methods"].is_object()) {
        for (auto it = j["methods"].begin(); it != j["methods"].end(); ++it) {
            if (it.value().is_string()) {
                a.methods[it.key()] = it.value().get<std::string>();
            }
        }
    }

    return a;
}

// ---------------------------------------------------------------------------
// Registry snapshot
// ---------------------------------------------------------------------------
struct RegistrySnapshot {
    std::string version;
    std::vector<AgentInfo> agents;
};

inline json to_json(const RegistrySnapshot& snap) {
    json arr = json::array();
    for (const auto& a : snap.agents) arr.push_back(Json::to_json(a));
    return json{
        {"version", snap.version},
        {"agents",  std::move(arr)},
    };
}

inline RegistrySnapshot from_snapshot_json(const json& j) {
    RegistrySnapshot snap;
    snap.version = j.value("version", "1.0.0");
    if (j.contains("agents") && j["agents"].is_array()) {
        for (const auto& el : j["agents"]) {
            snap.agents.push_back(Json::from_json(el));
        }
    } else if (j.contains("agents") && j["agents"].is_object()) {
        // Tolerate map form: {"agents": {"id1": {...}, "id2": {...}}}
        // The map key is the authoritative id when the value omits one.
        for (auto it = j["agents"].begin(); it != j["agents"].end(); ++it) {
            AgentInfo a;
            const json& v = it.value();
            if (v.contains("id") && v["id"].is_string()) {
                a.id = v["id"].get<std::string>();
            } else {
                a.id = it.key();
            }
            if (v.contains("name") && v["name"].is_string()) {
                a.name = v["name"].get<std::string>();
            }
            if (v.contains("endpoint") && v["endpoint"].is_string()) {
                a.endpoint = v["endpoint"].get<std::string>();
            }
            if (v.contains("status") && v["status"].is_string()) {
                a.status = agent_status_from_string(v["status"].get<std::string>());
            }
            if (v.contains("capabilities") && v["capabilities"].is_array()) {
                for (const auto& c : v["capabilities"]) {
                    if (c.is_string()) {
                        try {
                            a.capabilities.push_back(
                                capability_from_string(c.get<std::string>()));
                        } catch (const std::exception&) {
                            // skip unknown capability
                        }
                    }
                }
            }
            if (v.contains("methods") && v["methods"].is_object()) {
                for (auto m = v["methods"].begin(); m != v["methods"].end(); ++m) {
                    if (m.value().is_string()) {
                        a.methods[m.key()] = m.value().get<std::string>();
                    }
                }
            }
            if (!a.id.empty()) snap.agents.push_back(std::move(a));
        }
    }
    return snap;
}

// ---------------------------------------------------------------------------
// Body builders used by dispatcher dispatch_* helpers
// ---------------------------------------------------------------------------
inline std::string dump(const json& j) { return j.dump(); }

inline std::string make_chat_body(const std::string& message) {
    return json{{"message", message}}.dump();
}

inline std::string make_post_body(const std::string& action,
                                  const std::unordered_map<std::string, std::string>& args,
                                  const std::string& session) {
    json args_obj = json::object();
    for (const auto& [k, v] : args) args_obj[k] = v;
    return json{
        {"action",  action},
        {"args",    std::move(args_obj)},
        {"session", session},
    }.dump();
}

inline std::string make_ollama_body(const std::string& model, const std::string& message) {
    return json{
        {"model", model},
        {"messages", json::array({
            {{"role", "user"}, {"content", message}}
        })},
    }.dump();
}

// ---------------------------------------------------------------------------
// TaskResult <-> JSON (for CLI / MCP outputs)
// ---------------------------------------------------------------------------
inline json to_json(const TaskResult& r) {
    return json{
        {"success",   r.success},
        {"data",      r.data},
        {"error",     r.error},
        {"http_code", r.http_code},
    };
}

inline std::string dump_task_result(const TaskResult& r) {
    return to_json(r).dump();
}

} // namespace Json

} // namespace mad
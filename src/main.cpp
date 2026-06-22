// dispatcher_example — demo CLI for the multi-agent dispatcher.
//
// Usage:
//   dispatcher_example                            # use built-in defaults (real endpoints)
//   dispatcher_example --self-contained           # run with local mocks; works offline
//   dispatcher_example --config agents.json       # load registry from JSON file
//   dispatcher_example --save agents.json         # save current registry, then exit
//   dispatcher_example --list                     # list registered agents (human-readable)
//   dispatcher_example --list --json              # same, but machine-readable JSON
//   dispatcher_example --dispatch-json '{...}'    # single dispatch; stdin if "-" or omit
//                                                 # JSON: {"agent_id":"...","action":"...","params":{...}}
//
// In `--self-contained` mode the demo brings up three in-process MockHttpServer
// instances (hermes / kimi_webbridge / ollama) on random localhost ports, points
// the registry at them, and dispatches as usual. Codex and Claude Code still
// return structured descriptors. Net result: every "connection" succeeds
// without any external service running.
//
// In default or `--config` mode, the demo hits real HTTP endpoints and reports
// whatever they return.

#include "dispatcher.h"
#include "registry.h"
#include "http_client.h"
#include "mock_http_server.h"
#include "logger.h"
#include "json_util.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <cstdlib>

using namespace mad;

namespace {

void print_result(const std::string& agent, const TaskResult& r) {
    std::cout << "=== " << agent << " ===\n";
    std::cout << "  http_code : " << r.http_code << "\n";
    std::cout << "  success   : " << (r.success ? "true" : "false") << "\n";
    if (!r.error.empty()) std::cout << "  error     : " << r.error << "\n";
    if (!r.data.empty()) {
        std::string preview = r.data.size() > 240 ? r.data.substr(0, 240) + "..." : r.data;
        std::cout << "  body      : " << preview << "\n";
    }
    std::cout << "\n";
}

void register_defaults(AgentRegistry& reg) {
    auto add = [&](std::string id, std::string name, std::string endpoint,
                   std::vector<Capability> caps, AgentStatus st) {
        AgentInfo a;
        a.id = std::move(id);
        a.name = std::move(name);
        a.endpoint = std::move(endpoint);
        a.capabilities = std::move(caps);
        a.status = st;
        reg.register_agent(a);
    };

    add("hermes",         "Hermes",         "http://127.0.0.1:8642",
        {Capability::PlatformIntegration, Capability::Memory, Capability::Scheduling},
        AgentStatus::Running);

    add("kimi_webbridge", "Kimi WebBridge", "http://127.0.0.1:10086",
        {Capability::BrowserAutomation, Capability::Screenshot, Capability::TabManagement},
        AgentStatus::Running);

    add("ollama",         "Ollama",         "http://127.0.0.1:11434",
        {Capability::LocalInference},
        AgentStatus::Running);

    add("codex",          "Codex",          "stdio://codex",
        {Capability::CodeGeneration, Capability::CodeReview},
        AgentStatus::Stopped);

    add("claude_code",    "Claude Code",    "current_session",
        {Capability::GeneralReasoning, Capability::TaskPlanning, Capability::CodeGeneration},
        AgentStatus::Active);
}

// ---------------------------------------------------------------------------
// Self-contained mode: spin up three MockHttpServer instances and register
// agents pointing at them.
// ---------------------------------------------------------------------------
struct MockBackends {
    std::unique_ptr<MockHttpServer> hermes;
    std::unique_ptr<MockHttpServer> kimi;
    std::unique_ptr<MockHttpServer> ollama;
};

std::unique_ptr<MockHttpServer> start_hermes_mock() {
    auto s = std::make_unique<MockHttpServer>();
    if (!s->start()) return nullptr;
    s->add_rule({"GET",  "/health",  200, "application/json",
                 R"({"status":"ok","platform":"mock-hermes"})"});
    s->add_rule({"POST", "/chat",    200, "application/json",
                 R"({"reply":"Hello from mock Hermes!"})"});
    return s;
}

std::unique_ptr<MockHttpServer> start_kimi_mock() {
    auto s = std::make_unique<MockHttpServer>();
    if (!s->start()) return nullptr;
    s->add_rule({"POST", "/command", 200, "application/json",
                 R"({"ok":true,"tabs":[{"id":"t1","title":"example.com"}]})"});
    return s;
}

std::unique_ptr<MockHttpServer> start_ollama_mock() {
    auto s = std::make_unique<MockHttpServer>();
    if (!s->start()) return nullptr;
    s->add_rule({"POST", "/api/chat", 200, "application/json",
                 R"({"message":{"role":"assistant","content":"Mock Ollama reply."}})"});
    return s;
}

bool register_self_contained(AgentRegistry& reg, MockBackends& mb) {
    mb.hermes = start_hermes_mock();
    mb.kimi   = start_kimi_mock();
    mb.ollama = start_ollama_mock();
    if (!mb.hermes || !mb.kimi || !mb.ollama) {
        std::cerr << "Failed to start one or more mock servers\n";
        return false;
    }

    auto add = [&](std::string id, std::string name, const std::string& url,
                   std::vector<Capability> caps, AgentStatus st) {
        AgentInfo a;
        a.id = std::move(id);
        a.name = std::move(name);
        a.endpoint = url;
        a.capabilities = std::move(caps);
        a.status = st;
        reg.register_agent(a);
    };

    add("hermes",         "Hermes (mock)",         mb.hermes->base_url(),
        {Capability::PlatformIntegration, Capability::Memory, Capability::Scheduling},
        AgentStatus::Running);

    add("kimi_webbridge", "Kimi WebBridge (mock)", mb.kimi->base_url(),
        {Capability::BrowserAutomation, Capability::Screenshot, Capability::TabManagement},
        AgentStatus::Running);

    add("ollama",         "Ollama (mock)",         mb.ollama->base_url(),
        {Capability::LocalInference},
        AgentStatus::Running);

    add("codex",          "Codex",                 "stdio://codex",
        {Capability::CodeGeneration, Capability::CodeReview},
        AgentStatus::Stopped);

    add("claude_code",    "Claude Code",           "current_session",
        {Capability::GeneralReasoning, Capability::TaskPlanning, Capability::CodeGeneration},
        AgentStatus::Active);

    return true;
}

// ---------------------------------------------------------------------------
// Reporting
// ---------------------------------------------------------------------------
void list_agents(AgentRegistry& reg) {
    std::cout << "Registered agents:\n";
    for (const auto& a : reg.list_agents()) {
        std::cout << "  - " << a.name << " (" << a.id << ") -> " << a.endpoint
                  << " [" << a.capabilities.size() << " caps]\n";
    }
    std::cout << "\n";
}

int run_demo(AgentDispatcher& dispatcher, AgentRegistry& reg) {
    (void)reg;
    int failures = 0;

    // Hermes health check (raw HTTP, not via dispatcher)
    {
        auto hermes = reg.get_agent("hermes");
        if (hermes) {
            HttpClient client;
            auto r = client.get(hermes->endpoint + "/health");
            std::cout << "Hermes /health: code=" << r.status_code
                      << " body=" << r.body << "\n\n";
        }
    }

    // Kimi WebBridge navigate + list_tabs
    {
        std::unordered_map<std::string, std::string> nav{
            {"url", "https://example.com"},
            {"session", "demo"},
        };
        auto r1 = dispatcher.dispatch("kimi_webbridge", "navigate", nav);
        print_result("kimi_webbridge#navigate", r1);

        auto r2 = dispatcher.dispatch("kimi_webbridge", "list_tabs",
                                      {{"session", "demo"}});
        print_result("kimi_webbridge#list_tabs", r2);
        if (!r2.success) ++failures;
    }

    // Ollama chat
    {
        std::unordered_map<std::string, std::string> p{
            {"model", "llama3"}, {"message", "Say hello in 5 words."}};
        auto r = dispatcher.dispatch("ollama", "chat", p);
        print_result("ollama#chat", r);
        if (!r.success) ++failures;
    }

    // Hermes chat via dispatcher
    {
        std::unordered_map<std::string, std::string> p{{"message", "hi"}};
        auto r = dispatcher.dispatch("hermes", "chat", p);
        print_result("hermes#chat", r);
        if (!r.success) ++failures;
    }

    // Codex (expected: not_supported)
    {
        auto r = dispatcher.dispatch("codex", "review", {});
        print_result("codex#review", r);
        // Not a failure for the demo — it's a known limitation.
    }

    // Claude Code (expected: structured descriptor)
    {
        std::unordered_map<std::string, std::string> p{{"message", "summarize logs"}};
        auto r = dispatcher.dispatch("claude_code", "chat", p);
        print_result("claude_code#chat", r);
    }

    // Parallel dispatch demo
    {
        std::vector<Task> tasks = {
            {"kimi_webbridge", "list_tabs", {{"session", "demo"}}},
            {"ollama",         "chat",      {{"model", "llama3"}, {"message", "hi"}}},
            {"hermes",         "chat",      {{"message", "hi"}}},
        };
        std::cout << "=== Parallel dispatch ===\n";
        for (const auto& dr : dispatcher.parallel_dispatch(tasks)) {
            print_result(dr.agent_id, dr.result);
            if (!dr.result.success) ++failures;
        }
    }

    return failures;
}

} // namespace

int main(int argc, char* argv[]) {
    Logger::instance().set_level(LogLevel::Info);

    std::string config_path;
    std::string save_path;
    bool list_only = false;
    bool self_contained = false;
    bool json_output = false;
    std::string dispatch_json;     ///< value for --dispatch-json
    std::string dispatch_json_file; ///< value for --dispatch-json-file

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if      (arg == "--config"        && i + 1 < argc) config_path     = argv[++i];
        else if (arg == "--save"          && i + 1 < argc) save_path       = argv[++i];
        else if (arg == "--list")                          list_only       = true;
        else if (arg == "--json")                          json_output     = true;
        else if (arg == "--self-contained"
                 || arg == "--mock"
                 || arg == "--demo")                       self_contained  = true;
        else if (arg == "--verbose")                       Logger::instance().set_level(LogLevel::Debug);
        else if (arg == "--dispatch-json" && i + 1 < argc) dispatch_json   = argv[++i];
        else if (arg == "--dispatch-json-file" && i + 1 < argc) dispatch_json_file = argv[++i];
        else if (arg == "-h" || arg == "--help") {
            std::cout <<
                "Usage: dispatcher_example [options]\n"
                "  --config FILE             load registry from JSON\n"
                "  --save FILE               dump current registry to JSON, then exit\n"
                "  --list [--json]           print registry; JSON form if --json\n"
                "  --self-contained          run demo against in-process mocks (offline)\n"
                "  --dispatch-json JSON      run single dispatch, output TaskResult JSON\n"
                "                            JSON shape: {\"agent_id\":\"...\",\"action\":\"...\",\"params\":{...}}\n"
                "  --dispatch-json-file PATH same, read JSON spec from file\n"
                "  --verbose                 DEBUG-level logs\n";
            return 0;
        }
    }

    AgentRegistry& reg = AgentRegistry::instance();
    MockBackends mocks;

    if (self_contained) {
        Logger::instance().info("self-contained mode: starting local mock servers");
        if (!register_self_contained(reg, mocks)) return 2;
    } else if (!config_path.empty()) {
        if (!reg.load_from_file(config_path)) {
            std::cerr << "Failed to load config from " << config_path << "\n";
            return 2;
        }
    } else {
        register_defaults(reg);
    }

    if (!save_path.empty()) {
        if (!reg.save_to_file(save_path)) {
            std::cerr << "Failed to save config to " << save_path << "\n";
            return 2;
        }
        std::cout << "Saved registry to " << save_path << "\n";
    }

    // ----- --list [--json] -----
    if (list_only) {
        if (json_output) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& a : reg.list_agents()) arr.push_back(Json::to_json(a));
            std::cout << arr.dump(2) << "\n";
        } else {
            list_agents(reg);
        }
        return 0;
    }

    // ----- --dispatch-json -----
    if (!dispatch_json.empty() || !dispatch_json_file.empty()) {
        std::string spec_text;
        if (!dispatch_json_file.empty()) {
            std::ifstream f(dispatch_json_file);
            if (!f.is_open()) {
                std::cerr << "Cannot open " << dispatch_json_file << "\n";
                return 2;
            }
            std::stringstream ss; ss << f.rdbuf(); spec_text = ss.str();
        } else {
            spec_text = dispatch_json;
        }

        nlohmann::json spec;
        try {
            spec = nlohmann::json::parse(spec_text);
        } catch (const std::exception& e) {
            nlohmann::json err = {{"success", false}, {"error", std::string("invalid JSON spec: ") + e.what()}};
            std::cout << err.dump() << "\n";
            return 2;
        }

        std::string agent_id = spec.value("agent_id", "");
        std::string action   = spec.value("action",   "");
        std::unordered_map<std::string, std::string> params;
        if (spec.contains("params") && spec["params"].is_object()) {
            for (auto it = spec["params"].begin(); it != spec["params"].end(); ++it) {
                if (it.value().is_string()) params[it.key()] = it.value().get<std::string>();
                else                        params[it.key()] = it.value().dump();
            }
        }

        if (agent_id.empty() || action.empty()) {
            nlohmann::json err = {{"success", false}, {"error", "spec must include agent_id and action"}};
            std::cout << err.dump() << "\n";
            return 2;
        }

        AgentDispatcher dispatcher(reg);
        TaskResult r = dispatcher.dispatch(agent_id, action, params);
        std::cout << Json::dump_task_result(r) << "\n";
        return r.success ? 0 : 1;
    }

    // ----- default: full demo -----
    list_agents(reg);
    AgentDispatcher dispatcher(reg);
    return run_demo(dispatcher, reg) == 0 ? 0 : 1;
}
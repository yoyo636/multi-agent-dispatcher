#include "dispatcher.h"
#include "http_client.h"
#include "json_util.h"
#include "logger.h"
#include <future>
#include <sstream>

namespace mad {

namespace {

// Treat 2xx as success, anything else (including network-level 0) as failure.
bool http_ok(const HttpResponse& r) {
    return r.status_code >= 200 && r.status_code < 300;
}

TaskResult from_http(const HttpResponse& r, bool fallback_success = false) {
    TaskResult out;
    out.http_code = static_cast<int>(r.status_code);
    if (http_ok(r)) {
        out.success = true;
        out.data    = r.body;
        out.error   = "";
        return out;
    }
    // Transport-level failure (no HTTP response at all)
    if (r.status_code == 0) {
        out.success = false;
        out.data    = "";
        out.error   = "transport error: " + r.error;
        return out;
    }
    // HTTP-level failure (4xx/5xx with body)
    out.success = fallback_success;  // some agents signal success inside body
    out.data    = r.body;
    std::ostringstream oss;
    oss << "HTTP " << r.status_code;
    if (!r.error.empty()) oss << " (" << r.error << ")";
    out.error = oss.str();
    return out;
}

} // namespace

AgentDispatcher::AgentDispatcher(AgentRegistry& registry) : registry_(registry) {}

TaskResult AgentDispatcher::dispatch(
    const std::string& agent_id,
    const std::string& action,
    const std::unordered_map<std::string, std::string>& params) {

    Logger::instance().debug("dispatch: agent=" + agent_id
                             + " action=" + action
                             + " params=" + std::to_string(params.size()));

    auto agent_opt = registry_.get_agent(agent_id);
    if (!agent_opt) {
        return {false, "", "Unknown agent: " + agent_id, 0};
    }

    if (agent_id == "hermes")        return dispatch_to_hermes(action, params);
    if (agent_id == "kimi_webbridge") return dispatch_to_kimi_webbridge(action, params);
    if (agent_id == "ollama")        return dispatch_to_ollama(action, params);
    if (agent_id == "codex")         return dispatch_to_codex(action, params);
    if (agent_id == "claude_code")   return dispatch_to_claude_code(action, params);

    return {false, "", "Unsupported agent: " + agent_id, 0};
}

// ---------------------------------------------------------------------------
// Per-agent dispatchers
// ---------------------------------------------------------------------------

TaskResult AgentDispatcher::dispatch_to_hermes(
    const std::string& /*action*/,
    const std::unordered_map<std::string, std::string>& params) {

    auto agent_opt = registry_.get_agent("hermes");
    if (!agent_opt) return {false, "", "Hermes not found in registry", 0};

    HttpClient client;
    std::string body = Json::make_chat_body(
        params.count("message") ? params.at("message") : std::string{});

    auto resp = client.post(agent_opt->endpoint + "/chat", body);
    return from_http(resp);
}

TaskResult AgentDispatcher::dispatch_to_kimi_webbridge(
    const std::string& action,
    const std::unordered_map<std::string, std::string>& params) {

    auto agent_opt = registry_.get_agent("kimi_webbridge");
    if (!agent_opt) return {false, "", "Kimi WebBridge not found in registry", 0};

    HttpClient client;
    std::string session = params.count("session") ? params.at("session") : "default";
    std::string body    = Json::make_post_body(action, params, session);

    auto resp = client.post(agent_opt->endpoint + "/command", body);

    // Kimi convention: body has "ok":true/false. If transport succeeded but the
    // action itself failed, surface that distinctly. HTTP-level errors are
    // still treated as failures via from_http().
    if (http_ok(resp)) {
        TaskResult out = from_http(resp);
        if (out.success && resp.body.find("\"ok\":false") != std::string::npos) {
            out.success = false;
            out.error   = "Kimi WebBridge reported action failure";
        }
        return out;
    }
    return from_http(resp);
}

TaskResult AgentDispatcher::dispatch_to_ollama(
    const std::string& /*action*/,
    const std::unordered_map<std::string, std::string>& params) {

    auto agent_opt = registry_.get_agent("ollama");
    if (!agent_opt) return {false, "", "Ollama not found in registry", 0};

    HttpClient client;
    std::string model   = params.count("model")   ? params.at("model")   : "llama3";
    std::string message = params.count("message") ? params.at("message") : std::string{};

    std::string body = Json::make_ollama_body(model, message);
    auto resp = client.post(agent_opt->endpoint + "/api/chat", body);
    return from_http(resp);
}

TaskResult AgentDispatcher::dispatch_to_codex(
    const std::string& /*action*/,
    const std::unordered_map<std::string, std::string>& /*params*/) {

    // Codex (OpenAI CLI) requires interactive stdio. The dispatcher cannot
    // bridge it via HTTP. Surface this explicitly so callers know the gap.
    TaskResult out;
    out.success   = false;
    out.http_code = 0;
    out.data      = nlohmann::json{
        {"agent",    "codex"},
        {"status",   "not_supported"},
        {"reason",   "Codex requires interactive stdio; dispatch over HTTP is not implemented."},
    }.dump();
    out.error = "not_supported";
    return out;
}

TaskResult AgentDispatcher::dispatch_to_claude_code(
    const std::string& action,
    const std::unordered_map<std::string, std::string>& params) {

    // Claude Code runs the current session; it cannot dispatch to itself.
    // Return a structured descriptor the caller can decide how to use.
    TaskResult out;
    out.success   = true;
    out.http_code = 200;
    std::string message = params.count("message") ? params.at("message") : std::string{};
    out.data = nlohmann::json{
        {"agent",            "claude_code"},
        {"status",           "current_session"},
        {"requested_action", action},
        {"requested_message", message},
        {"note",             "Claude Code cannot dispatch to itself; "
                             "invoke `claude -p \"...\"` from another agent to run tasks here."},
    }.dump();
    out.error = "";
    return out;
}

// ---------------------------------------------------------------------------
// Parallel & chain
// ---------------------------------------------------------------------------

std::vector<DispatchResult> AgentDispatcher::parallel_dispatch(const std::vector<Task>& tasks) {
    std::vector<std::future<TaskResult>> futures;
    futures.reserve(tasks.size());
    for (const auto& task : tasks) {
        futures.push_back(dispatch_async(task.agent_id, task.action, task.params));
    }

    std::vector<DispatchResult> results;
    results.reserve(tasks.size());
    for (size_t i = 0; i < tasks.size(); ++i) {
        results.push_back({tasks[i].agent_id, futures[i].get()});
    }
    return results;
}

std::vector<DispatchResult> AgentDispatcher::chain_dispatch(const std::vector<ChainStep>& steps) {
    std::vector<DispatchResult> results;
    std::string previous_output;

    for (size_t i = 0; i < steps.size(); ++i) {
        auto params = steps[i].params;

        // Pass previous result only when the step explicitly opts in.
        if (!previous_output.empty() && params.count("previous_result")) {
            params["previous_result"] = previous_output;
        }

        auto result = dispatch(steps[i].agent_id, steps[i].action, params);
        results.push_back({steps[i].agent_id, result});

        if (!result.success) {
            Logger::instance().warn("chain_dispatch: step " + std::to_string(i)
                                    + " (" + steps[i].agent_id + ") failed: " + result.error);
            // Continue the chain even on failure — callers can inspect results.
        }
        if (result.success) previous_output = result.data;
    }
    return results;
}

std::future<TaskResult> AgentDispatcher::dispatch_async(
    const std::string& agent_id,
    const std::string& action,
    const std::unordered_map<std::string, std::string>& params) {

    return std::async(std::launch::async, [this, agent_id, action, params]() {
        return dispatch(agent_id, action, params);
    });
}

} // namespace mad
#include "dispatcher.h"
#include "registry.h"
#include "http_client.h"
#include "mock_http_server.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace mad;

namespace {

// Build a clean registry for tests (singleton carries state across tests).
void reset_registry() {
    auto& reg = AgentRegistry::instance();
    for (const auto& a : reg.list_agents()) reg.unregister_agent(a.id);
}

AgentInfo make_kimi(const std::string& endpoint) {
    AgentInfo a;
    a.id = "kimi_webbridge";
    a.name = "Kimi WebBridge";
    a.endpoint = endpoint;
    a.capabilities = {Capability::BrowserAutomation, Capability::TabManagement};
    a.status = AgentStatus::Running;
    a.methods["list_tabs"] = "POST /command";
    return a;
}

AgentInfo make_ollama(const std::string& endpoint) {
    AgentInfo a;
    a.id = "ollama";
    a.name = "Ollama";
    a.endpoint = endpoint;
    a.capabilities = {Capability::LocalInference};
    a.status = AgentStatus::Running;
    return a;
}

AgentInfo make_hermes(const std::string& endpoint) {
    AgentInfo a;
    a.id = "hermes";
    a.name = "Hermes";
    a.endpoint = endpoint;
    a.capabilities = {Capability::PlatformIntegration};
    a.status = AgentStatus::Running;
    return a;
}

} // namespace

TEST(DispatcherTest, DispatchToUnknownAgentReturnsError) {
    reset_registry();
    AgentRegistry& reg = AgentRegistry::instance();
    AgentDispatcher d(reg);

    auto r = d.dispatch("nonexistent", "anything", {});
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.http_code, 0);
    EXPECT_NE(r.error.find("Unknown agent"), std::string::npos);
}

TEST(DispatcherTest, CodexIsExplicitNotSupported) {
    reset_registry();
    AgentInfo codex;
    codex.id = "codex";
    codex.name = "Codex";
    codex.endpoint = "stdio://codex";
    codex.status = AgentStatus::Stopped;
    AgentRegistry::instance().register_agent(codex);

    AgentDispatcher d(AgentRegistry::instance());
    auto r = d.dispatch("codex", "review", {});
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.http_code, 0);
    EXPECT_EQ(r.error, "not_supported");
    auto j = nlohmann::json::parse(r.data);
    EXPECT_EQ(j["status"], "not_supported");
}

TEST(DispatcherTest, ClaudeCodeReturnsDescriptor) {
    reset_registry();
    AgentInfo cc;
    cc.id = "claude_code";
    cc.name = "Claude Code";
    cc.endpoint = "current_session";
    cc.status = AgentStatus::Active;
    AgentRegistry::instance().register_agent(cc);

    AgentDispatcher d(AgentRegistry::instance());
    auto r = d.dispatch("claude_code", "chat", {{"message", "hi"}});
    EXPECT_TRUE(r.success);
    EXPECT_EQ(r.http_code, 200);
    auto j = nlohmann::json::parse(r.data);
    EXPECT_EQ(j["status"], "current_session");
    EXPECT_EQ(j["requested_action"], "chat");
    EXPECT_EQ(j["requested_message"], "hi");
}

TEST(DispatcherTest, KimiDispatchSucceedsAgainstEcho) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 200, "application/json",
                  R"({"ok":true,"tabs":[]})"});
    srv.add_rule({"GET", "/health", 200, "text/plain", "ok"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto r = d.dispatch("kimi_webbridge", "list_tabs", {{"session", "t1"}});
    EXPECT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.http_code, 200);

    auto log = srv.received();
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].method, "POST");
    EXPECT_EQ(log[0].path, "/command");

    auto body = nlohmann::json::parse(log[0].body);
    EXPECT_EQ(body["action"], "list_tabs");
    EXPECT_EQ(body["session"], "t1");

    srv.stop();
}

TEST(DispatcherTest, KimiDispatchDetectsOkFalse) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 200, "application/json",
                  R"({"ok":false,"reason":"action denied"})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto r = d.dispatch("kimi_webbridge", "screenshot", {{"session", "t2"}});
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.http_code, 200);  // HTTP ok, action-level failure
    EXPECT_NE(r.error.find("reported action failure"), std::string::npos);

    srv.stop();
}

TEST(DispatcherTest, DispatchSurfacesHttpError) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 500, "application/json",
                  R"({"error":"boom"})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto r = d.dispatch("kimi_webbridge", "list_tabs", {});
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.http_code, 500);
    EXPECT_NE(r.error.find("HTTP 500"), std::string::npos);

    srv.stop();
}

TEST(DispatcherTest, HermesChatDispatch) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/chat", 200, "application/json",
                  R"({"reply":"hello back"})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_hermes(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto r = d.dispatch("hermes", "chat", {{"message", "hi"}});
    EXPECT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.http_code, 200);

    auto log = srv.received();
    ASSERT_EQ(log.size(), 1u);
    auto body = nlohmann::json::parse(log[0].body);
    EXPECT_EQ(body["message"], "hi");

    srv.stop();
}

TEST(DispatcherTest, OllamaDispatchBuildsExpectedBody) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/api/chat", 200, "application/json",
                  R"({"message":{"content":"reply"}})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_ollama(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto r = d.dispatch("ollama", "chat",
                        {{"model", "llama3"}, {"message", "ping"}});
    EXPECT_TRUE(r.success) << r.error;

    auto log = srv.received();
    ASSERT_EQ(log.size(), 1u);
    auto body = nlohmann::json::parse(log[0].body);
    EXPECT_EQ(body["model"], "llama3");
    ASSERT_TRUE(body["messages"].is_array());
    EXPECT_EQ(body["messages"][0]["role"], "user");
    EXPECT_EQ(body["messages"][0]["content"], "ping");

    srv.stop();
}

TEST(DispatcherTest, ParallelDispatchCollectsAllResults) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 200, "application/json", R"({"ok":true})"});
    srv.add_rule({"POST", "/api/chat", 200, "application/json", R"({"message":{"content":"ok"}})"});
    srv.add_rule({"POST", "/chat",     200, "application/json", R"({"reply":"ok"})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentRegistry::instance().register_agent(make_ollama(srv.base_url()));
    AgentRegistry::instance().register_agent(make_hermes(srv.base_url()));

    AgentDispatcher d(AgentRegistry::instance());
    std::vector<Task> tasks = {
        {"kimi_webbridge", "list_tabs", {{"session", "p"}}},
        {"ollama",         "chat",      {{"message", "hi"}, {"model", "llama3"}}},
        {"hermes",         "chat",      {{"message", "hi"}}},
    };
    auto results = d.parallel_dispatch(tasks);
    EXPECT_EQ(results.size(), 3u);
    for (const auto& r : results) EXPECT_TRUE(r.result.success) << r.result.error;

    srv.stop();
}

TEST(DispatcherTest, ChainDispatchContinuesAfterFailure) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 500, "application/json", R"({"error":"x"})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    std::vector<ChainStep> steps = {
        {"kimi_webbridge", "list_tabs", {{"session", "c"}}},
        {"kimi_webbridge", "list_tabs", {{"session", "c"}, {"previous_result", "<auto>"}}},
    };
    auto results = d.chain_dispatch(steps);
    ASSERT_EQ(results.size(), 2u);
    EXPECT_FALSE(results[0].result.success);
    EXPECT_FALSE(results[1].result.success);

    srv.stop();
}

TEST(DispatcherTest, FindAgentByCapability) {
    reset_registry();
    AgentInfo k = make_kimi("http://localhost:1");
    k.capabilities.push_back(Capability::Screenshot);
    AgentRegistry::instance().register_agent(k);

    auto found = AgentRegistry::instance().find_agents_by_capability(Capability::Screenshot);
    EXPECT_EQ(found.size(), 1u);

    auto missing = AgentRegistry::instance().find_agents_by_capability(Capability::Feishu);
    EXPECT_TRUE(missing.empty());
}

TEST(DispatcherTest, AsyncDispatchMatchesSync) {
    MockHttpServer srv;
    ASSERT_TRUE(srv.start());
    srv.add_rule({"POST", "/command", 200, "application/json", R"({"ok":true})"});

    reset_registry();
    AgentRegistry::instance().register_agent(make_kimi(srv.base_url()));
    AgentDispatcher d(AgentRegistry::instance());

    auto fut = d.dispatch_async("kimi_webbridge", "list_tabs", {{"session", "a"}});
    auto r = fut.get();
    EXPECT_TRUE(r.success);
    EXPECT_EQ(r.http_code, 200);

    srv.stop();
}
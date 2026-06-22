#include "registry.h"
#include "json_util.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdio>
#include <fstream>
#include <string>

using namespace mad;

namespace {

void reset_registry() {
    auto& reg = AgentRegistry::instance();
    for (const auto& a : reg.list_agents()) reg.unregister_agent(a.id);
}

std::string tmp_path(const std::string& suffix) {
    std::ostringstream oss;
    oss << "/tmp/mad_registry_test_" << ::getpid() << "_" << suffix << ".json";
    return oss.str();
}

bool write_file(const std::string& path, const std::string& content) {
    std::ofstream f(path);
    if (!f.is_open()) return false;
    f << content;
    return f.good();
}

} // namespace

TEST(AgentRegistryTest, RegisterAndGet) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    AgentInfo a;
    a.id = "test_agent";
    a.name = "Test Agent";
    a.endpoint = "http://localhost:9999";
    a.status = AgentStatus::Running;
    reg.register_agent(a);

    auto got = reg.get_agent("test_agent");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->name, "Test Agent");
    EXPECT_EQ(got->endpoint, "http://localhost:9999");
}

TEST(AgentRegistryTest, RegisterRefusesEmptyId) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    AgentInfo a;
    a.id = "";
    a.name = "nameless";
    a.endpoint = "x";
    reg.register_agent(a);

    auto list = reg.list_agents();
    for (const auto& x : list) EXPECT_FALSE(x.id.empty());
}

TEST(AgentRegistryTest, ListAgentsIsSorted) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    auto make = [](const std::string& id) {
        AgentInfo a;
        a.id = id;
        a.name = id;
        a.endpoint = "x";
        return a;
    };
    reg.register_agent(make("zeta"));
    reg.register_agent(make("alpha"));
    reg.register_agent(make("mu"));

    auto list = reg.list_agents();
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].id, "alpha");
    EXPECT_EQ(list[1].id, "mu");
    EXPECT_EQ(list[2].id, "zeta");
}

TEST(AgentRegistryTest, SaveAndLoadRoundTripPreservesFields) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    AgentInfo a;
    a.id = "kimi";
    a.name = "Kimi WebBridge";
    a.endpoint = "http://127.0.0.1:10086";
    a.status = AgentStatus::Running;
    a.capabilities = {Capability::BrowserAutomation, Capability::Screenshot};
    a.methods["navigate"]   = "POST /command";
    a.methods["list_tabs"]  = "POST /command";
    reg.register_agent(a);

    auto path = tmp_path("roundtrip");
    ASSERT_TRUE(reg.save_to_file(path));

    // wipe and reload
    reset_registry();
    EXPECT_TRUE(reg.list_agents().empty());
    ASSERT_TRUE(reg.load_from_file(path));

    auto reloaded = reg.get_agent("kimi");
    ASSERT_TRUE(reloaded.has_value());
    EXPECT_EQ(reloaded->name, "Kimi WebBridge");
    EXPECT_EQ(reloaded->endpoint, "http://127.0.0.1:10086");
    EXPECT_EQ(reloaded->status, AgentStatus::Running);
    ASSERT_EQ(reloaded->capabilities.size(), 2u);
    EXPECT_EQ(reloaded->capabilities[0], Capability::BrowserAutomation);
    EXPECT_EQ(reloaded->capabilities[1], Capability::Screenshot);
    EXPECT_EQ(reloaded->methods.at("navigate"), "POST /command");
    EXPECT_EQ(reloaded->methods.at("list_tabs"), "POST /command");

    std::remove(path.c_str());
}

TEST(AgentRegistryTest, LoadToleratesMapForm) {
    auto path = tmp_path("map_form");
    ASSERT_TRUE(write_file(path, R"({
        "version": "1.0.0",
        "agents": {
            "kimi": {
                "name": "Kimi",
                "endpoint": "http://127.0.0.1:10086",
                "status": "Running",
                "capabilities": ["BrowserAutomation"],
                "methods": {"list_tabs": "POST /command"}
            }
        }
    })"));

    reset_registry();
    ASSERT_TRUE(AgentRegistry::instance().load_from_file(path));
    auto a = AgentRegistry::instance().get_agent("kimi");
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->id, "kimi");
    EXPECT_EQ(a->name, "Kimi");

    std::remove(path.c_str());
}

TEST(AgentRegistryTest, LoadRejectsMalformedJson) {
    auto path = tmp_path("bad");
    ASSERT_TRUE(write_file(path, "{this is not json"));
    reset_registry();
    EXPECT_FALSE(AgentRegistry::instance().load_from_file(path));
    std::remove(path.c_str());
}

TEST(AgentRegistryTest, LoadFromMissingFileReturnsFalse) {
    reset_registry();
    EXPECT_FALSE(AgentRegistry::instance().load_from_file("/tmp/mad_definitely_not_existing.json"));
}

TEST(AgentRegistryTest, UnregisterRemovesAgent) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    AgentInfo a;
    a.id = "tmp";
    a.name = "tmp";
    a.endpoint = "x";
    reg.register_agent(a);
    EXPECT_TRUE(reg.get_agent("tmp").has_value());

    reg.unregister_agent("tmp");
    EXPECT_FALSE(reg.get_agent("tmp").has_value());

    // idempotent
    reg.unregister_agent("tmp");
}

TEST(AgentRegistryTest, GetAllStatusReturnsMap) {
    reset_registry();
    auto& reg = AgentRegistry::instance();

    auto mk = [](const std::string& id, AgentStatus s) {
        AgentInfo a;
        a.id = id;
        a.name = id;
        a.endpoint = "x";
        a.status = s;
        return a;
    };
    reg.register_agent(mk("a", AgentStatus::Running));
    reg.register_agent(mk("b", AgentStatus::Stopped));

    auto all = reg.get_all_status();
    EXPECT_EQ(all.at("a"), AgentStatus::Running);
    EXPECT_EQ(all.at("b"), AgentStatus::Stopped);
}

TEST(AgentRegistryJsonUtilTest, CapabilityRoundTrip) {
    for (auto c : {Capability::BrowserAutomation, Capability::CodeGeneration,
                   Capability::CodeReview, Capability::PlatformIntegration,
                   Capability::Memory, Capability::Feishu,
                   Capability::Scheduling, Capability::LocalInference,
                   Capability::GeneralReasoning, Capability::TaskPlanning,
                   Capability::WebScraping, Capability::Screenshot,
                   Capability::FormFill, Capability::TabManagement}) {
        EXPECT_EQ(Json::capability_from_string(Json::capability_to_string(c)), c);
    }
}

TEST(AgentRegistryJsonUtilTest, UnknownCapabilityThrows) {
    EXPECT_THROW(Json::capability_from_string("NotARealCapability"), std::invalid_argument);
}
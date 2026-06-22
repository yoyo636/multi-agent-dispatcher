# multi-agent-dispatcher

C++17 库 + 命令行工具，用于跨多个 Agent（Hermes、Kimi WebBridge、Ollama、Claude Code 等）派发任务。一个进程、一个注册中心、多个端点 —— 通过 HTTP 提供统一的 `TaskResult` 接口，支持单任务 / 并行 / 链式派发。

## 目录结构

```
include/        公共头文件
src/            实现（json_util.h 是 header-only）
tests/          gtest 单元测试 + 用于 Mock 的进程内 echo server
config/         示例 agents.json
CMakeLists.txt
```

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

依赖（由 CMake 的 `FetchContent` 自动拉取）：

- [nlohmann/json](https://github.com/nlohmann/json) v3.11.3（header-only）
- [googletest](https://github.com/google/googletest) v1.14.0（仅测试用）
- libcurl（系统包：macOS `brew install curl`，Debian/Ubuntu `apt install libcurl4-openssl-dev`）

## 命令行

```bash
./build/dispatcher_example                       # 使用内置默认值（真实端点）
./build/dispatcher_example --list                # 打印注册信息后退出
./build/dispatcher_example --config agents.json  # 从 JSON 文件加载注册中心
./build/dispatcher_example --save agents.json    # 导出当前注册信息
./build/dispatcher_example --self-contained      # 离线 demo：进程内起 mock，所有 HTTP 连接都成功
./build/dispatcher_example --verbose             # DEBUG 级别日志
```

退出码：`0` 表示成功；预期成功的 Agent 出错时为 `1`；配置文件错误时为 `2`。

### `--self-contained` 模式

不需要 Hermes / Kimi WebBridge / Ollama 任何外部服务。CLI 会自动：

1. 在 `127.0.0.1` 随机端口启动 3 个 in-process `MockHttpServer`（hermes / kimi / ollama）
2. 把这 3 个 server 的地址注册到 registry
3. 跑完整 demo：单任务 + 并行 + 链式

预期结果：所有 HTTP 调用都返回 `200`，成功体来自本地 mock。`codex` 仍然返回 `not_supported`，`claude_code` 仍然返回描述符（这两个是有意为之的桩）。

适合场景：第一次试用、CI 烟测、新机器上验证构建是否正确、给别人 demo 而不暴露真实内网端点。

## 编程使用

```cpp
#include "dispatcher.h"
#include "registry.h"

using namespace mad;

int main() {
    auto& reg = AgentRegistry::instance();
    reg.load_from_file("agents.json");

    AgentDispatcher d(reg);

    // 单任务派发
    auto r = d.dispatch("kimi_webbridge", "list_tabs", {{"session", "demo"}});
    if (!r.success) std::cerr << r.error << "\n";

    // 并行派发
    std::vector<Task> tasks = {
        {"kimi_webbridge", "screenshot", {{"session", "demo"}}},
        {"ollama",         "chat",       {{"model", "llama3"}, {"message", "summarize"}}},
    };
    auto results = d.parallel_dispatch(tasks);

    // 链式派发（每一步可读取上一步的 previous_result）
    std::vector<ChainStep> steps = {
        {"kimi_webbridge", "screenshot", {{"session", "demo"}, {"previous_result", "<auto>"}}},
        {"ollama",         "chat",       {{"message", "describe this"}}},
    };
    auto chained = d.chain_dispatch(steps);
}
```

## `TaskResult`

```cpp
struct TaskResult {
    bool        success;     // 当且仅当 HTTP 2xx（且 Kimi 等需额外满足动作级成功）时为 true
    std::string data;        // 原始响应体
    std::string error;       // 人类可读的错误信息，成功时为空
    int         http_code;   // 传输层失败时为 0（没有 HTTP 响应）
};
```

对于 `codex` 和 `claude_code`，`dispatch` 返回的是放在 `data` 中的结构化 JSON 描述符；
只有 `codex` 会在 `error` 中填入非空值（明确表示不支持）。

## 支持的 Agent

| id              | 端点模式                       | 成功判据                                           |
| --------------- | ------------------------------ | -------------------------------------------------- |
| `hermes`        | `POST {endpoint}/chat`         | HTTP 2xx                                           |
| `kimi_webbridge`| `POST {endpoint}/command`      | HTTP 2xx **且** body 中包含 `"ok":true`            |
| `ollama`        | `POST {endpoint}/api/chat`     | HTTP 2xx                                           |
| `codex`         | （不适用）                      | 始终 `success=false`，`error="not_supported"`       |
| `claude_code`   | （不适用）                      | 始终 `success=true`，`data` 中返回描述符            |

新增 Agent：在 `src/dispatcher.cpp` 的 `dispatch()` 中再加一个 `if (agent_id == "...") return dispatch_to_...(...);` 分支，并添加对应的私有方法即可，注册中心不需要改动。

## 日志

`Logger::instance()` 是一个线程安全的单例，按 ISO-8601 格式输出到 stderr。默认级别为 `Info`；
调试时可设置为 `LogLevel::Debug`（或 `Trace`）。命令行通过 `--verbose` 开启。

## 限制

- 仅支持 HTTP。Codex 和 Claude Code 的桩函数有意返回描述符。
- 没有重试和熔断。需要的话在 `HttpClient` 边界处加。
- Capability 只是描述性元数据，并不强制检查。如果需要严格的能力路由，在 `dispatch()` 之前加一个强制层即可。

## MCP 集成（让 Claude Code / Cursor 直接调用）

`mcp_server/dispatch_mcp_server.py` 是一个 Python MCP server，把 C++ dispatcher 包成 MCP 工具。注册后，Claude Code / Cursor 里就能直接用这些工具：

| 工具 | 作用 |
|---|---|
| `list_agents` | 列出所有已注册的 agent（id / endpoint / capabilities / methods） |
| `dispatch` | 单次派发：传 `agent_id` + `action` + `params_json`，返回 `TaskResult` JSON |
| `dispatcher_self_test` | 跑一次 `claude_code#ping` 自检，确认整条链路通 |

### 一次性安装

```bash
cd ~/Projects/multi-agent-dispatcher

# 1. 构建 C++ 库 + CLI
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 2. 创建 venv 并装 mcp 库
/opt/homebrew/bin/python3 -m venv .venv
.venv/bin/pip install mcp
```

### 在 Claude Code 里注册

把 `mcp_server/example.mcp.json` 复制 / 合并到 Claude Code 的配置文件：

- 用户级：`~/.config/claude/mcp.json`
- 项目级：项目根目录的 `.mcp.json`

合并后大致长这样：

```json
{
  "mcpServers": {
    "multi-agent-dispatcher": {
      "command": "/Users/wuyuanduo/Projects/multi-agent-dispatcher/.venv/bin/python",
      "args": ["/Users/wuyuanduo/Projects/multi-agent-dispatcher/mcp_server/dispatch_mcp_server.py"],
      "env": {
        "MAD_DISPATCHER":     "/Users/wuyuanduo/Projects/multi-agent-dispatcher/build/dispatcher_example",
        "MAD_AGENTS_CONFIG":  "/Users/wuyuanduo/Projects/multi-agent-dispatcher/config/agents.json"
      }
    }
  }
}
```

### 从 Claude Code 里用

注册成功后，Claude Code 会看到工具 `mcp__multi-agent-dispatcher__dispatch` 等。直接对 Claude Code 说：

> 先用 Hermes 总结今天的工作（`dispatch("hermes", "chat", '{"message":"总结今天的任务"}')`），再用 Kimi WebBridge 截一下日报页面的屏（`dispatch("kimi_webbridge", "screenshot", '{"session":"daily"}')`）

Claude Code 会自动：
1. 先调 `list_agents` 查可用的 agent
2. 按顺序执行 `dispatch` 调用
3. 解析 JSON 返回，把 Hermes 的结果喂给下一步

### 想换真实端点 / 加 agent

直接改 `config/agents.json`，重启 Claude Code 即可生效（CLI 会自动重读）。
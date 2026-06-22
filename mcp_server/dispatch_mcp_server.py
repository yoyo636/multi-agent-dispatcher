#!/usr/bin/env python3
"""MCP server wrapping the C++ multi-agent-dispatcher.

Exposes two tools over MCP (JSON-RPC over stdio):
  - list_agents():   enumerate registered agents with capabilities & status
  - dispatch(...):   run a single TaskResult against a registered agent

The Python layer is a thin protocol adapter — all real dispatch logic lives
in the C++ dispatcher_example binary, which this server shells out to.

Configuration via env vars:
  MAD_DISPATCHER      path to dispatcher_example binary (required)
  MAD_AGENTS_CONFIG   path to agents.json registry (required)

Claude Code / Cursor / etc. registration example (in .mcp.json or settings):
  {
    "mcpServers": {
      "multi-agent-dispatcher": {
        "command": "/path/to/.venv/bin/python",
        "args": ["/path/to/mcp_server/dispatch_mcp_server.py"],
        "env": {
          "MAD_DISPATCHER":    "/path/to/build/dispatcher_example",
          "MAD_AGENTS_CONFIG": "/path/to/config/agents.json"
        }
      }
    }
  }
"""

import json
import os
import subprocess
import sys
from pathlib import Path

try:
    from mcp.server.fastmcp import FastMCP
except ImportError:
    sys.stderr.write(
        "ERROR: mcp library not installed. Run:\n"
        "  python3 -m venv .venv && .venv/bin/pip install mcp\n"
    )
    sys.exit(1)


DISPATCHER_BIN = os.environ.get("MAD_DISPATCHER", "")
AGENTS_CONFIG  = os.environ.get("MAD_AGENTS_CONFIG", "")
DISPATCH_TIMEOUT = int(os.environ.get("MAD_DISPATCH_TIMEOUT", "60"))


def _err(msg: str) -> str:
    return json.dumps({"success": False, "error": msg}, ensure_ascii=False)


def _require_paths() -> str | None:
    if not DISPATCHER_BIN:
        return "MAD_DISPATCHER env var not set (path to dispatcher_example binary)"
    if not Path(DISPATCHER_BIN).exists():
        return f"MAD_DISPATCHER points to non-existent file: {DISPATCHER_BIN}"
    if not AGENTS_CONFIG:
        return "MAD_AGENTS_CONFIG env var not set (path to agents.json)"
    if not Path(AGENTS_CONFIG).exists():
        return f"MAD_AGENTS_CONFIG points to non-existent file: {AGENTS_CONFIG}"
    return None


# ----------------------------------------------------------------------------
# FastMCP server
# ----------------------------------------------------------------------------
mcp = FastMCP("multi-agent-dispatcher")


@mcp.tool()
def list_agents() -> str:
    """List all registered agents with id, name, endpoint, capabilities, status, and methods.

    Use this first to discover what agent_ids are available before calling dispatch().
    """
    err = _require_paths()
    if err:
        return _err(err)
    try:
        config = json.loads(Path(AGENTS_CONFIG).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as e:
        return _err(f"failed to read {AGENTS_CONFIG}: {e}")

    # Accept both array form and map form
    raw = config.get("agents", [])
    if isinstance(raw, dict):
        agents = [{"id": k, **v} for k, v in raw.items()]
    else:
        agents = list(raw)

    summary = []
    for a in agents:
        summary.append({
            "id":           a.get("id", ""),
            "name":         a.get("name", ""),
            "endpoint":     a.get("endpoint", ""),
            "status":       a.get("status", "Unknown"),
            "capabilities": a.get("capabilities", []),
            "methods":      a.get("methods", {}),
        })
    return json.dumps(summary, indent=2, ensure_ascii=False)


@mcp.tool()
def dispatch(agent_id: str, action: str, params_json: str = "{}") -> str:
    """Dispatch a single task to a registered agent.

    Args:
        agent_id:  The agent's id (use list_agents() to discover).
        action:    The action/verb for the agent. Common values:
                     - hermes: "chat"
                     - kimi_webbridge: "navigate", "screenshot", "list_tabs"
                     - ollama: "chat"
                     - codex: any (returns "not_supported" descriptor)
                     - claude_code: any (returns current-session descriptor)
        params_json: JSON object string of params. Default "{}".

    Returns:
        A JSON string with the TaskResult:
          {
            "success":   bool,
            "data":      str (raw response body, or structured descriptor),
            "error":     str (empty on success),
            "http_code": int (0 means transport-level failure)
          }

    Example:
        dispatch("hermes", "chat", '{"message":"summarize this"}')
    """
    err = _require_paths()
    if err:
        return _err(err)

    try:
        params = json.loads(params_json)
        if not isinstance(params, dict):
            return _err("params_json must be a JSON object, e.g. '{\"message\":\"hi\"}'")
    except json.JSONDecodeError as e:
        return _err(f"invalid params_json: {e}")

    spec = {"agent_id": agent_id, "action": action, "params": params}

    try:
        proc = subprocess.run(
            [DISPATCHER_BIN, "--dispatch-json", json.dumps(spec, ensure_ascii=False)],
            capture_output=True,
            text=True,
            timeout=DISPATCH_TIMEOUT,
        )
    except subprocess.TimeoutExpired:
        return _err(f"dispatch timed out after {DISPATCH_TIMEOUT}s")
    except OSError as e:
        return _err(f"failed to spawn dispatcher: {e}")

    # Find the first JSON line in stdout (the TaskResult). Other lines may be
    # log output written to stderr — those go to the host's stderr.
    for line in proc.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            return line

    return _err(
        f"dispatcher produced no JSON (exit={proc.returncode}); "
        f"stdout={proc.stdout[:200]!r} stderr={proc.stderr[:200]!r}"
    )


@mcp.tool()
def dispatcher_self_test() -> str:
    """Run a single dispatch to claude_code (current session) to verify the
    full toolchain is wired up. Returns the descriptor the C++ layer emits.
    Useful as a sanity check after install.
    """
    return dispatch("claude_code", "ping", "{}")


def main() -> None:
    # FastMCP.run() picks stdio transport by default — exactly what
    # Claude Code / Cursor / etc. expect for local MCP servers.
    mcp.run()


if __name__ == "__main__":
    main()
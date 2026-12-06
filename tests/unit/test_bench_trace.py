"""bench.py keeps each run's tool calls, to explain outliers, and never what the tools returned."""
import json
import os
import sys

import pytest

pytestmark = pytest.mark.unit


def test_benchmark_traces_keep_tool_calls_but_never_tool_results():
    sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research"))
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research", "bench.py"),
               encoding="utf-8").read()
    ns = {}
    exec(compile(src[src.index("def trace(raw):"):src.index("def run(task, agent):")], "bench", "exec"),
         {"json": json}, ns)
    raw = "\n".join(json.dumps(e) for e in [
        {"type": "assistant", "message": {"content": [
            {"type": "tool_use", "name": "mcp__hidfi-agent__sh", "input": {"cmd": "ls"}}]}},
        {"type": "user", "message": {"content": [{"type": "tool_result", "content": "SECRET screen text"}]}},
        {"type": "result", "num_turns": 2, "result": "done"}])
    d, calls = ns["trace"](raw)
    assert d["num_turns"] == 2 and calls == [{"tool": "sh", "args": '{"cmd": "ls"}'}]
    assert "SECRET" not in json.dumps(calls)

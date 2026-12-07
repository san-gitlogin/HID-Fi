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
    ns = {"json": json, "os": os}
    exec(compile(src[src.index("import re  # noqa"):src.index("def run(task, agent):")], "bench", "exec"), ns)
    raw = "\n".join(json.dumps(e) for e in [
        {"type": "assistant", "message": {"content": [
            {"type": "tool_use", "id": "a", "name": "mcp__hidfi-agent__sh", "input": {"cmd": "ls"}}]}},
        {"type": "user", "message": {"content": [{"type": "tool_result", "tool_use_id": "a",
                                                  "content": [{"type": "text", "text": "exit 0\nSECRET file"}]}]}},
        {"type": "assistant", "message": {"content": [
            {"type": "tool_use", "id": "b", "name": "mcp__hidfi-agent__see", "input": {"what": "text"}}]}},
        {"type": "user", "message": {"content": [{"type": "tool_result", "tool_use_id": "b",
                                                  "content": "SECRET screen text"}]}},
        {"type": "assistant", "message": {"content": [
            {"type": "tool_use", "id": "c", "name": "mcp__hidfi-agent__sh", "input": {"cmd": "x"}}]}},
        {"type": "user", "message": {"content": [{"type": "tool_result", "tool_use_id": "c", "is_error": True,
                                                  "content": "FocusLost: could not keep the terminal in front"}]}},
        {"type": "result", "num_turns": 2, "result": "done"}])
    d, calls = ns["trace"](raw)
    assert d["num_turns"] == 2
    assert calls[0] == {"tool": "sh", "args": '{"cmd": "ls"}', "error": False, "status": "exit 0"}
    assert calls[1] == {"tool": "see", "args": '{"what": "text"}', "error": False}
    assert calls[2]["status"].startswith("FocusLost:") and calls[2]["error"]
    assert "SECRET" not in json.dumps(calls)


def test_bench_cleanup_sees_every_textedit_copy():
    # the cached app list missed `open -n` copies; they piled up with bench documents (2026-12-07)
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research", "bench.py"),
               encoding="utf-8").read()
    body = src[src.index("def close_textedit_extras"):src.index("def fonts_open")]
    assert "textedit_pids()" in body and "app_named" not in body and "runningApplications" not in body


def test_the_benchmark_stops_before_the_persons_plan_runs_out():
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research", "bench.py"),
               encoding="utf-8").read()
    ns = {"json": json, "os": os}
    exec(compile(src[src.index("import re  # noqa"):src.index("def run(task, agent):")], "bench", "exec"), ns)
    raw = "\n".join(json.dumps(e) for e in [
        {"type": "rate_limit_event", "rate_limit_info": {"rateLimitType": "seven_day", "utilization": 0.77,
                                                        "unifiedWindows": {"five_hour": {"utilization": 0.86},
                                                                           "seven_day": {"utilization": 0.77}}}},
        {"type": "result", "num_turns": 3}])
    d, _ = ns["trace"](raw)
    assert d["_usage"] == {"five_hour": 0.86, "seven_day": 0.77}
    assert "five_hour 86%" in ns["usage_over"](d["_usage"])
    assert ns["usage_over"]({"five_hour": 0.5, "seven_day": 0.6}) is None
    d, _ = ns["trace"](raw.split("\n")[0])                  # a run that never finished still reports usage
    assert d["_usage"]["five_hour"] == 0.86



def test_the_benchmark_stops_when_the_broker_is_down():
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research", "bench.py"),
               encoding="utf-8").read()
    assert "headroom.check() or broker_down()" in src

"""The prototype's rules against the same list the Rust policy is held to."""
import json, pathlib
import pytest
from policy import classify
T = {k: v for k, v in json.loads((pathlib.Path(__file__).resolve().parents[3] / "tests/vectors/ask_policy_sh.json").read_text(encoding="utf-8")).items() if k[0] != "_"}
@pytest.mark.parametrize("want,cmd", [(k, c) for k, v in T.items() for c in v])
def test_kind(want, cmd): assert classify(cmd)[0] == want

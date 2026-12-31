"""macOS's `say`, with an end. On 2026-12-31 one `say` of a run on the real boards never came back, and the run stood still for two hours.

A sentence takes about half a second to make; one that hangs is stopped and asked for once more. Every test that needs `say` asks here
(tests/unit/test_spoken.py)."""
import subprocess

SECONDS, TRIES = 30, 2


def say(*args, seconds=SECONDS):
    """`say` with these arguments; what it printed. Raises when it fails, or when it hung every time."""
    for left in reversed(range(TRIES)):
        try:
            return subprocess.run(["say", *map(str, args)], check=True, capture_output=True, text=True, timeout=seconds).stdout
        except subprocess.TimeoutExpired:
            if not left:
                raise

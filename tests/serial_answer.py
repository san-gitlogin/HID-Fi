"""Which line on the board's COM port answers the command a serial script just sent.

The serial scripts used to take the first line with a "reply" or a "status" as the
answer. The v4.7.1 release run showed why that fails: a stray line (the reply to
another command, or an event) was read as the status reply, and every status field
came back None. One rule, shared by every serial script, guarded by
tests/unit/test_serial_script_answers.py.
"""

# A read command answers with this reply name and nothing else does (read from the
# firmware's replies). A line naming one of these answers only that command.
REPLY = {
    "ping": "pong",
    "status": "status",
    "wifi_status": "wifi_status",
    "power_mode": "power_mode",
    "storage_info": "storage_info",
    "pc_list": "pc_list",
    "macro_list": "macro_list",
    "clients": "clients",
    "vault_list": "vault_list",
}
READ_REPLIES = frozenset(REPLY.values())


def is_answer(cmd, resp):
    if "event" in resp:
        return False
    if resp.get("status") == "error":
        # An error names the command it refused: a garbled or another command's is not ours.
        return resp.get("cmd", cmd.get("cmd")) == cmd.get("cmd")
    want = REPLY.get(cmd.get("cmd"))
    if want is not None:
        return resp.get("reply") == want
    # A command whose reply name varies: anything but a read command's answer.
    if resp.get("reply") in READ_REPLIES:
        return False
    return bool(resp.get("reply") or resp.get("status"))


def wait_for_boot(ser, timeout=8.0):
    """Opening the COM port restarts the board. A command sent before its boot event
    can lose a byte (measured 2026-12-13: "status" sent 0.4 s after the open arrived as
    "stats" and came back "Unknown command"), so wait for the event. Returns whether it came."""
    import time
    end = time.time() + timeout
    while time.time() < end:
        raw = ser.readline().decode("utf-8", "replace")
        if '"event":"boot"' in raw.replace(" ", ""):
            time.sleep(0.2)   # the lines that follow the boot event
            while ser.in_waiting:
                ser.readline()
            return True
    return False

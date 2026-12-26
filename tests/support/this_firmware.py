"""The board under test runs this checkout's firmware, or gets it first.

On 2026-12-26 a new test failed on a board that still ran the build before the change: only the update tests flash one,
and they come later in the alphabet. The other way round is worse - old firmware passing tests for new code.
HIDFI_KEEP_FIRMWARE=1 leaves the board as it is (to compare with a released version).
"""
from support import firmware

SHA_AT, SHA_LEN = 0x20 + 144, 32         # app_elf_sha256 in esp_app_desc_t, behind the image and segment headers


def build_id(image: bytes) -> str:
    assert image[0] == 0xE9 and image[0x20:0x24] == b"\x32\x54\xcd\xab", "not an ESP32 application image"
    return image[SHA_AT:SHA_AT + SHA_LEN].hex()


def ensure(holder):
    from support.ota_board import SLOT_OFFSET, esptool, install, wait_status
    try:
        want = firmware.build_variant("good")
    except RuntimeError as e:
        print(f"\n  firmware not checked: {e}")
        return
    st = holder.get().status()
    if st.get("ota_layout") != "two_slot":
        print("\n  firmware not checked: single-slot layout - flash it once over the cable")
        return
    tmp = want.parent / "running-head.bin"
    holder.release()
    esptool(holder.port, "read-flash", hex(SLOT_OFFSET[st["ota_slot"]]), "0x100", str(tmp))
    try:
        have = build_id(tmp.read_bytes())
    except AssertionError:
        have = "?"
    if have == build_id(want.read_bytes()):
        print(f"\n  the board runs this checkout's firmware ({have[:9]})")
        return
    print(f"\n  the board runs another build ({have[:9]}, {st.get('firmware')}): putting this checkout's in")
    board, *_ = install(holder, want)
    wait_status(board, lambda s: s.get("ota_state") == "valid", 150, "this checkout's firmware proving itself")

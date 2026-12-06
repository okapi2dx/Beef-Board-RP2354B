"""Offline compatibility check against the user's exact V4.9 executable.

Requires pefile and unicorn. Emulates x64 instructions; never loads the EXE
into Windows and never invokes Windows/HID APIs. The two HID entry points
are intercepted and routed to our in-memory C protocol implementation.
Qt's model lookup and actual USB enumeration are outside this test.
"""
import argparse
import ctypes
import hashlib
from pathlib import Path
import struct

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    data = args.app.read_bytes()
    expected = "b0e6a9d2f2ba1f714abf3bfca79ff1ef02b72518dd87c0b550d169ba6a1287fd"
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit("Unrecognized EXE: refusing to use fixed RVA addresses")
    import pefile
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
    from unicorn.x86_const import (UC_X86_REG_RSP, UC_X86_REG_RIP,
                                  UC_X86_REG_RAX, UC_X86_REG_RCX,
                                  UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_RDI,
                                  UC_X86_REG_R9, UC_X86_REG_RBP)
    pe = pefile.PE(data=data)
    image = pe.get_memory_mapped_image()
    base = pe.OPTIONAL_HEADER.ImageBase
    machine = Uc(UC_ARCH_X86, UC_MODE_64)
    machine.mem_map(base, (len(image)+4095) & ~4095)
    machine.mem_write(base, image)
    machine.mem_map(0x100000, 0x200000)
    stop, obj, stack = 0x100000, 0x120000, 0x2ff000
    library = ctypes.CDLL(str(args.library.resolve()))
    library.dx_session_reset.argtypes = [ctypes.c_void_p]
    library.dx_readonly_exchange.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                            ctypes.c_size_t, ctypes.c_char_p,
                                            ctypes.c_void_p]
    library.dx_readonly_exchange.restype = ctypes.c_int
    session, reply = ctypes.create_string_buffer(177), ctypes.create_string_buffer(64)
    pending, random_counter, writes, reads = None, 0, 0, 0
    rejecting, rejection_reads = False, 0
    library.dx_settings_exchange.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p]

    def return_value(uc, value):
        sp = uc.reg_read(UC_X86_REG_RSP)
        ret = struct.unpack("<Q", uc.mem_read(sp, 8))[0]
        uc.reg_write(UC_X86_REG_RAX, value)
        uc.reg_write(UC_X86_REG_RSP, sp+8)
        uc.reg_write(UC_X86_REG_RIP, ret)

    def intercept(uc, address, size, user):
        nonlocal pending, random_counter, writes, reads, rejection_reads
        rva = address-base
        if rva == 0xa8ec80:  # compiler stack allocation probe
            return_value(uc,uc.reg_read(UC_X86_REG_RAX))
        elif rva == 0xa8e610:  # stack cookie check preserves the return register
            return_value(uc, uc.reg_read(UC_X86_REG_RAX))
        elif rva in (0xaa5a20, 0xa9d9e4):  # time / random seed runtime
            return_value(uc, 123)
        elif rva == 0xa9d9b8:
            random_counter += 1
            return_value(uc, (random_counter*73+11) & 0x7fff)
        elif rva == 0x8e31b0:  # Qt diagnostic logger for rejected commands
            assert rejecting
            return_value(uc, 0)
        elif rva == 0x50c80:  # intercepted HID write
            raw = bytes(uc.mem_read(uc.reg_read(UC_X86_REG_RDX),
                                   uc.reg_read(UC_X86_REG_R8)))
            assert len(raw) == 65 and raw[0] == 0
            request = ctypes.create_string_buffer(raw[1:])
            if rejecting:
                assert library.dx_settings_exchange(session, request, 64, None, reply) == 0
                rejection_reads = 3
            else:
                assert library.dx_readonly_exchange(session, request, 64,
                           b"SS900_PHOENIXWAN_V10_20260722", reply) == 0
            pending = reply.raw
            writes += 1
            return_value(uc, 65)
        elif rva == 0x50ae0:  # intercepted HID read
            assert pending is not None
            uc.mem_write(uc.reg_read(UC_X86_REG_RDX), pending)
            if rejecting:
                rejection_reads -= 1
                assert rejection_reads >= 0
            if not rejecting or rejection_reads == 0:
                pending = None
            reads += 1
            return_value(uc, 64)
        elif address == stop:
            raise AssertionError("Original connection code returned before validation")

    machine.hook_add(UC_HOOK_CODE, intercept)
    library.dx_session_reset(session)
    for trial in range(32):
        machine.mem_write(obj, bytes(0x200))
        machine.mem_write(stack, struct.pack("<Q", stop))
        machine.reg_write(UC_X86_REG_RSP, stack)
        machine.reg_write(UC_X86_REG_RCX, obj)
        # After original command/nonce checks, before Qt model-list lookup.
        machine.emu_start(base+0x4ea60, base+0x4ee74, count=3000000)
        assert machine.reg_read(UC_X86_REG_RIP) == base+0x4ee74
        assert writes == reads == 2*(trial+1)
        assert machine.reg_read(UC_X86_REG_RDI) == 0
    print("PASS actual V4.9 x64: 32 handshakes + 32 identity responses")
    # Hash-checked 0x1280 registration-table entry 1. This is a static
    # prefix check, not execution of Qt's model-list selection.
    prefix=image[0xb13f80:].split(b"\0",1)[0]
    assert prefix==b"SS900_PHOENIXWAN_"
    assert b"SS900_PHOENIXWAN_V10_20260722".startswith(prefix)
    assert b"PHOENIXWAN+ LMT Classic" in image
    print("PASS static V4.9 Classic registration prefix matches firmware identity")
    # Also exercise the host's actual bulk-settings packet constructor.
    library.dx_decode.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.c_void_p]
    library.dx_config_words.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    session_key = bytes(machine.mem_read(obj+0x138, 16))
    machine.mem_write(obj+0x1ba, session_key)
    payload_address = 0x130000
    values = [i*257 for i in range(25)]
    machine.mem_write(payload_address, b"\x01"+struct.pack("<25H", *values))
    machine.mem_write(stack, struct.pack("<Q", stop)+bytes(0x80))
    machine.reg_write(UC_X86_REG_RSP, stack)
    machine.reg_write(UC_X86_REG_RCX, obj)
    machine.reg_write(UC_X86_REG_RDX, 0x0e)
    machine.reg_write(UC_X86_REG_R8, payload_address)
    machine.reg_write(UC_X86_REG_R9, 51)
    machine.emu_start(base+0x3ebc0, base+0x3ecd6, count=1000000)
    assert machine.reg_read(UC_X86_REG_RIP) == base+0x3ecd6
    packet = ctypes.create_string_buffer(bytes(machine.mem_read(
                                machine.reg_read(UC_X86_REG_RBP)+0x220, 64)))
    plain = ctypes.create_string_buffer(64)
    assert library.dx_decode(session, packet, 64, plain) == 0
    words = (ctypes.c_uint16*25)()
    assert library.dx_config_words(plain, words) == 0
    assert list(words) == values
    print("PASS actual V4.9 bulk-settings constructor: 25 little-endian words")
    # Run the complete original exchange, including its three-read failure
    # loop. Supply real encrypted command-5 errors, not fake successful data.
    rejecting = True
    for cmd in (0x17, 0x21, 0x19, 0x1a, 0x1c, 0x0f):
        machine.mem_write(stack, struct.pack("<Q", stop)+bytes(0x80))
        machine.mem_write(payload_address, bytes(52))
        machine.reg_write(UC_X86_REG_RSP, stack)
        machine.reg_write(UC_X86_REG_RCX, obj)
        machine.reg_write(UC_X86_REG_RDX, cmd)
        machine.reg_write(UC_X86_REG_R8, payload_address)
        machine.reg_write(UC_X86_REG_R9, 1)
        before_reads = reads
        machine.emu_start(base+0x3ebc0, stop, count=3000000)
        assert machine.reg_read(UC_X86_REG_RAX) == 0
        assert reads-before_reads == 3 and rejection_reads == 0 and pending is None, (hex(cmd), reads-before_reads, rejection_reads, pending is None, writes)
    print("PASS actual V4.9 rejection loop: six commands, three reports each, no empty reads or false success")
    print("Memory-only HID interception. USB enumeration and Qt model selection untested.")

if __name__ == "__main__":
    main()



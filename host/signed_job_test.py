"""Submit tampered and valid signed PicoRV32 jobs through the NXP VCom port."""
import hashlib
import os
import re
import sys
import time
from pathlib import Path

import serial
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils

ROOT = Path(__file__).resolve().parent
PROG_REGALU = [
    0x00C00293, 0x00300E13, 0xFF400F13, 0x01C28333,
    0x41C28EB3, 0x01D30333, 0x01C29EB3, 0x01D30333,
    0x01C2DEB3, 0x01D30333, 0x01C2EEB3, 0x01D30333,
    0x01C2CEB3, 0x01D30333, 0x01C2FEB3, 0x01D30333,
    0x01CF2EB3, 0x01D30333, 0x01CF3EB3, 0x01D30333,
    0x41CF5EB3, 0x01D30333, 0x09600393, 0x00100513,
    0x00731463, 0x00300513, 0x400004B7, 0x00A4A023,
    0x0000006F,
]
PROG_REGALU += [0x00000013] * (32 - len(PROG_REGALU))
image = b"".join(word.to_bytes(4, "little") for word in PROG_REGALU)
key = serialization.load_pem_private_key((ROOT / "developer_private_key.pem").read_bytes(), password=None)


def sign_program(program):
    digest = hashlib.sha256(program).digest()
    der = key.sign(digest, ec.ECDSA(utils.Prehashed(hashes.SHA256())))
    r, s = utils.decode_dss_signature(der)
    return digest, r.to_bytes(32, "big") + s.to_bytes(32, "big")


def send_slow(port, data):
    for byte in data:
        port.write(bytes([byte]))
        time.sleep(0.02)


def collect(port, marker, seconds=15):
    end = time.monotonic() + seconds
    received = b""
    while time.monotonic() < end:
        received += port.read(port.in_waiting or 1)
        if marker in received:
            break
    return received


def run_signed_job(port, program, expected_result):
    digest, signature = sign_program(program)
    send_slow(port, b"S" + program.hex().upper().encode() + signature.hex().upper().encode())
    received = collect(port, b"RESULT=", seconds=30)
    result_deadline = time.monotonic() + 5
    while not re.search(rb"RESULT=[0-3]", received) and time.monotonic() < result_deadline:
        received += port.read(port.in_waiting or 1)
    result_match = re.search(rb"RESULT=([0-3])", received)
    assert b"AUTH_OK" in received and result_match
    result_digit = result_match.group(1).decode()

    deadline = time.monotonic() + 15
    while time.monotonic() < deadline and not re.search(rb"EVENT_SIG_S=[0-9A-F]{64}", received):
        received += port.read(port.in_waiting or 1)
    fields = dict(re.findall(rb"(EVENT_[A-Z_]+)=([0-9A-F]+)", received))
    expected_fields = {b"EVENT_HASH", b"EVENT_RESULT", b"EVENT_PUB_X", b"EVENT_PUB_Y", b"EVENT_SIG_R", b"EVENT_SIG_S"}
    assert expected_fields <= fields.keys()
    assert bytes.fromhex(fields[b"EVENT_HASH"].decode()) == digest
    assert fields[b"EVENT_RESULT"].decode() == result_digit
    public_numbers = ec.EllipticCurvePublicNumbers(
        int(fields[b"EVENT_PUB_X"], 16), int(fields[b"EVENT_PUB_Y"], 16), ec.SECP256R1()
    )
    event_signature = utils.encode_dss_signature(
        int(fields[b"EVENT_SIG_R"], 16), int(fields[b"EVENT_SIG_S"], 16)
    )
    event_digest = hashlib.sha256(digest + result_digit.encode()).digest()
    public_numbers.public_key().verify(
        event_signature, event_digest, ec.ECDSA(utils.Prehashed(hashes.SHA256()))
    )
    assert result_digit == expected_result, f"Expected FPGA result {expected_result}, got {result_digit}"
    return result_digit


PORT = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("JOB_RUNNER_PORT")
if not PORT:
    raise SystemExit("Usage: python host/signed_job_test.py COMx")

with serial.Serial(PORT, 115200, timeout=0.1) as port:
    time.sleep(12)
    port.reset_input_buffer()
    tampered = bytearray(image)
    tampered[0] ^= 1
    _, original_signature = sign_program(image)

    send_slow(port, b"S" + tampered.hex().upper().encode() + original_signature.hex().upper().encode())
    rejected = collect(port, b"AUTH_REJECT")
    assert b"AUTH_REJECT" in rejected
    print("Tampered job: AUTH_REJECT")

    # Change only the program's expected checksum from 150 to 151, then sign it.
    # A real CPU must take its fail branch and store 1; floating/high result pins
    # would falsely report 3 and fail this control.
    assert PROG_REGALU[22] == 0x09600393
    wrong_result = bytearray(image)
    wrong_result[22 * 4:23 * 4] = (0x09700393).to_bytes(4, "little")
    run_signed_job(port, wrong_result, "1")
    print("Signed wrong-result job: AUTH_OK, RESULT=1")

    run_signed_job(port, image, "3")
    print("Signed regalu job: AUTH_OK, RESULT=3")
    print("ELS receipts: verified")
    print("PASS")

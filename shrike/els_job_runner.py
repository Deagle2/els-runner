"""Shrike USB-CDC job runner (install on the board as els_job_runner.py;
the board's main.py imports this module — see main.py in this folder).

FPGA design and SPI protocol: Vicharak's GPL-2.0 shrike_picorv32 example.
https://github.com/vicharak-in/shrike/tree/main/examples/shrike_picorv32

Protocol over the MicroPython USB CDC console (printable framing):
  Host -> 'P'                     ping
  Host -> 'L' + 256 hex digits    32 RV32I words, little-endian; load + run
  Shrike -> 'PONG\n' | 'RESULT=<0..3>\n' | 'ERR\n'

The FPGA is configured from shrike_picorv32.bin at boot, then programs are
streamed into its instruction RAM over SPI using Vicharak's tested protocol
(0xA3 halt, 0xA0 load, 128 bytes, 0xA2 run). Result is latched on FPGA
GPIO17/18 -> RP2040 GPIO15/14.
"""
import sys
import time
import binascii
import shrike
from machine import Pin, SPI

SPI_ID   = 0
SCK_PIN  = 2    # RP2040 GPIO2 -> FPGA spi_sck
MOSI_PIN = 3    # RP2040 GPIO3 -> FPGA spi_mosi
MISO_PIN = 0    # unused (FPGA never drives MISO)
CS_PIN   = 1    # RP2040 GPIO1 -> FPGA spi_ss_n
BIT0     = 15   # RP2040 GPIO15 <- FPGA GPIO17 (result bit 0)
BIT1     = 14   # RP2040 GPIO14 <- FPGA GPIO18 (result bit 1)
BITSTREAM = 'shrike_picorv32.bin'
NOP      = 0x00000013

spi = SPI(SPI_ID, baudrate=1_000_000, polarity=0, phase=0,
          sck=Pin(SCK_PIN), mosi=Pin(MOSI_PIN), miso=Pin(MISO_PIN))
cs = Pin(CS_PIN, Pin.OUT, value=1)


def spi_cmd(byte):
    cs.value(0)
    spi.write(bytes([byte & 0xFF]))
    cs.value(1)


def load_and_run(words):
    image = (list(words) + [NOP] * 32)[:32]
    spi_cmd(0xA3)                      # halt / re-arm
    spi_cmd(0xA0)                      # enter load
    for w in image:
        spi_cmd(w & 0xFF)
        spi_cmd((w >> 8) & 0xFF)
        spi_cmd((w >> 16) & 0xFF)
        spi_cmd((w >> 24) & 0xFF)
    spi_cmd(0xA2)                      # run


def read_result(settle=0.4):
    time.sleep(settle)
    b0 = Pin(BIT0, Pin.IN).value()
    b1 = Pin(BIT1, Pin.IN).value()
    return (b1 << 1) | b0


def read_exact(n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sys.stdin.read(n - len(buf))
        if chunk:
            buf.extend(chunk)
    return bytes(buf)


def reply(text):
    sys.stdout.write(text + '\n')


# Configure the FPGA once at boot.
reply('BOOT: flashing PicoRV32 bitstream')
try:
    shrike.flash(BITSTREAM)
    time.sleep(1)
    reply('BOOT: FPGA ready')
except Exception as exc:
    reply('BOOT: FPGA flash FAILED: {}'.format(exc))

while True:
    cmd = sys.stdin.read(1)
    if not cmd:
        continue
    if cmd == 'P':
        reply('PONG')
    elif cmd == 'L':
        # Raw program bytes can contain Ctrl-C/Ctrl-A and interrupt main.py.
        data = binascii.unhexlify(read_exact(256))
        words = []
        for i in range(0, 128, 4):
            words.append(data[i] | (data[i+1] << 8) | (data[i+2] << 16) | (data[i+3] << 24))
        load_and_run(words)
        reply('RESULT={}'.format(read_result()))
    else:
        reply('ERR')

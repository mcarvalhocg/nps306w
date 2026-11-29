"""Converte o .bin do RP2040 (gravado em 0x10000000) em .uf2 para arrastar no drive RPI-RP2.
Uso: python bin2uf2.py entrada.bin saida.uf2
"""
import struct
import sys

UF2_MAGIC0, UF2_MAGIC1, UF2_MAGIC_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
FLAG_FAMILY = 0x00002000
RP2040_FAMILY = 0xE48BFF56
BASE = 0x10000000
PAYLOAD = 256


def convert(data: bytes) -> bytes:
    data += b"\x00" * (-len(data) % PAYLOAD)
    n = len(data) // PAYLOAD
    out = bytearray()
    for i in range(n):
        chunk = data[i * PAYLOAD:(i + 1) * PAYLOAD]
        hdr = struct.pack("<8I", UF2_MAGIC0, UF2_MAGIC1, FLAG_FAMILY, BASE + i * PAYLOAD,
                          PAYLOAD, i, n, RP2040_FAMILY)
        block = hdr + chunk + b"\x00" * (476 - PAYLOAD) + struct.pack("<I", UF2_MAGIC_END)
        assert len(block) == 512
        out += block
    return bytes(out)


if __name__ == "__main__":
    src, dst = sys.argv[1], sys.argv[2]
    raw = open(src, "rb").read()
    open(dst, "wb").write(convert(raw))
    print(f"{dst}: {len(raw)} bytes -> {(len(raw) + PAYLOAD - 1) // PAYLOAD} blocos UF2")

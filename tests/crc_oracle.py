"""Independent Python encoder/CRC oracle for the schema-2 factory fixture."""
import json
import struct
import sys
import zlib
from pathlib import Path

data = json.loads(Path(sys.argv[1]).read_text())
words = data['words']
assert len(words) == 992
assert zlib.crc32(struct.pack('<992I', *words)) == data['crc32']
expected = [0] * 992
for channel in range(4):
    expected[channel*4:channel*4+4] = [0, 2048, 4095, 0]
expected[16] = 4095
physical = [1, 5, 9, 13, 14, 11, 7, 3, 2, 6, 15, 16, 0, 8, 12, 4, 10]
for slot in range(5):
    base = 32 + slot * 160
    expected[base:base+20] = [0 if slot == 4 else 1 if slot < 2 else 2,
        0 if slot == 4 else 3 if slot in (0, 2) else 1,
        0, 512, 3 if slot in (1, 3) else 0, 1000, 32, 60, 0, 2048, 128,
        100, 64, 2 if slot == 0 else 0, 10, 12, 100, 30, 500, 100]
    for bit, index in enumerate(physical):
        expected[base+32+4*index] = 1 << bit
    for index, bit in [(2,17), (6,18), (0,20), (4,21), (8,22), (12,23)]:
        expected[base+32+4*index] |= 1 << bit
    for index, mask in [(7,1), (3,2), (16,4)] + ([(14,1), (11,2)] if slot == 0 else []):
        expected[base+35+4*index] = mask
    expected[base+120:base+128] = [0x0C000C]*4 + [0x0C0C00, 0x00000C, 0x0C0000, 0x000C00]
    expected[base+128:base+136] = struct.unpack('<8I', b'EW Controller One'.ljust(32,b'\0'))
assert data["schema"] == 2 and data["word_count"] == 992
expected[832:840] = [0,128,64,60,90,3500,3300,50]
expected[848:854] = [1,0xE0E040BF,1,45,0,38000]
expected[920:926] = [0,0,1,45,0,38000]
assert words == expected, 'Factory settings differ from independently encoded schema'
print(f'Independent schema and zlib CRC32 oracle passed: {data["crc32"]}')

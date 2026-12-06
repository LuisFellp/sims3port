"""Writes the replacement sound of mods/examples/beep-eating (our own content, no game data):
three short beeps as signed 16-bit little-endian mono PCM, the layout of the game's sounds/*.raw
(docs/formats/soundevents.md: the game passes the file size to s3eSoundChannelPlay as the sample count)."""
import math, struct, sys

out = sys.argv[1] if len(sys.argv) > 1 else 'mods/examples/beep-eating/files/sounds/sfx_eating.raw'
rate, data = 22050, bytearray()
for k in range(3):
    for i in range(int(rate * 0.12)):
        data += struct.pack('<h', int(9000 * math.sin(2 * math.pi * 880 * i / rate)))
    data += bytes(int(rate * 0.08) * 2)
open(out, 'wb').write(data)
print(out, len(data), 'bytes')

# SPDX-License-Identifier: GPL-3.0-only
# A PlayStation disc's program: disc_exe.py DISC.bin OUT [NAME], by the disc's own directory
import struct, sys
f = open(sys.argv[1], 'rb'); name = (sys.argv[3] if len(sys.argv) > 3 else 'SLUS_005.61').encode()
def sector(l): f.seek(l * 2352 + 24); return f.read(2048)
d = sector(struct.unpack_from('<I', sector(16), 158)[0]); o = 0
while o < 2048 and d[o]:
    if d[o + 33:o + 33 + len(name)] == name:
        l, n = struct.unpack_from('<I', d, o + 2)[0], struct.unpack_from('<I', d, o + 10)[0]
        open(sys.argv[2], 'wb').write(b''.join(sector(l + i) for i in range((n + 2047) // 2048))[:n]); sys.exit()
    o += d[o]
sys.exit('the program ' + name.decode() + ' is not on this disc')

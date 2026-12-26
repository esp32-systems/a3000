# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      harddisk.py
#       Purpose :   Make an empty hard disk for the A3000, already formatted
#       Date :      26th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 source/scripts/harddisk.py disk.hdf [megabytes] [name]
#
#       It is ADFS's E format, with a new map and big directories. The map is in zones of a sector each, with a bit for each
#       512 bytes or more of the disk. It is in the middle, twice, with the root directory after it. $C00 has the boot block,
#       which says what shape the disk is.
#

import os,struct,sys

SECTOR = 512
HEADS,PER_TRACK = 16,63
ID_BITS = 15
SPARE = 32                                                                          # A zone's bits that aren't the map's
RECORD_BITS = 60 * 8                                                                # The disc record's, in the first zone
ZONE_BITS = SECTOR * 8 - SPARE
MOST_ZONES = 127                                                                    # So the root can be found from the map

def Ror13(n):
    return ((n >> 13) | (n << 19)) & 0xFFFFFFFF

def ZoneCheck(zone):
    v = [0,0,0,0]
    for i in range(SECTOR - 4,0,-4):
        for k in range(4):
            v[k] += zone[i + k] + (v[k - 1] >> 8)
            v[k - 1] &= 0xFF
    v[0] += v[3] >> 8
    for k in range(1,4): v[k] += zone[k] + (v[k - 1] >> 8)
    return (v[0] ^ v[1] ^ v[2] ^ v[3]) & 0xFF

def DirectoryCheck(d):
    end = 5
    while d[end] != 0: end += 26
    check,at = 0,0
    while at < (end & ~3): check = struct.unpack_from("<I",d,at)[0] ^ Ror13(check);at += 4
    while at < end: check = d[at] ^ Ror13(check);at += 1
    for at in range(2048 - 40,2048 - 4,4): check = struct.unpack_from("<I",d,at)[0] ^ Ror13(check)
    return (check ^ (check >> 8) ^ (check >> 16) ^ (check >> 24)) & 0xFF

class Zone(object):
    def __init__(self):
        self.data = bytearray(SECTOR)
        self.free = []
    def Set(self,at,value,bits):
        for i in range(bits):
            if (value >> i) & 1: self.data[(at + i) >> 3] |= 1 << ((at + i) & 7)
    def Used(self,at,length,number):                                                # A piece of an object
        self.Set(at,number,ID_BITS);self.Set(at + length - 1,1,1)
    def Free(self,at,length):
        self.free.append(at);self.Set(at + length - 1,1,1)
    def Finish(self):                                                               # Each free piece says how far the next one is.
        links = [8] + self.free
        self.Set(8,0x8000 | ((links[1] - 8) if self.free else 0),16)
        for a,b in zip(self.free,self.free[1:]): self.Set(a,b - a,ID_BITS)

def MakeDisk(megabytes,name):
    cylinders = max(8,megabytes * 1024 * 1024 // (HEADS * PER_TRACK * SECTOR))
    size = cylinders * HEADS * PER_TRACK * SECTOR
    shift = 9
    while True:
        bits = size >> shift
        zones = (bits + RECORD_BITS + ZONE_BITS - 1) // ZONE_BITS
        if zones <= MOST_ZONES: break
        shift += 1
    if (zones * ZONE_BITS - RECORD_BITS) - bits in range(1,ID_BITS + 1) or bits + RECORD_BITS - (zones - 1) * ZONE_BITS < 1024:
        return MakeDisk(megabytes + 1,name)                                         # (Too little left in the last one)
    root = 0x200 | (zones * 2 + 1)
    record = struct.pack("<10BHII",9,PER_TRACK,HEADS,0,ID_BITS,shift,0,0,1,zones,SPARE,root,size) + struct.pack("<H",os.getpid() & 0xFFFF)
    record = (record + name.encode("latin-1")[:10].ljust(10,b" ")).ljust(60,b"\0")

    minimum = ID_BITS + 1
    def Need(count): return max(minimum,(count + (1 << shift) - 1) >> shift)        # Bits for so many bytes
    middle = zones // 2
    mapStart = (middle * ZONE_BITS - (RECORD_BITS if middle else 0)) << shift
    blocks = []
    for n in range(zones):
        z = Zone()
        at,end = SPARE,SPARE + ZONE_BITS
        if n == 0: z.data[4:64] = record;at += RECORD_BITS
        if n == 0:                                                                  # The boot block, and what is before it
            z.Used(at,Need(0x1000),2);at += Need(0x1000)
        if n == middle:                                                             # The map, twice, and the root
            z.Used(at,Need(zones * 2 * SECTOR + 2048),2);at += Need(zones * 2 * SECTOR + 2048)
        if n == zones - 1:                                                          # There is no disk for the end.
            last = SPARE + bits + RECORD_BITS - n * ZONE_BITS
            if last < end: z.Used(last,end - last,1);end = last
        z.Free(at,end - at)
        z.Finish()
        blocks.append(z.data)
    if middle == 0: raise ValueError("It is too small")
    blocks[0][3] = 0xFF                                                             # Together these give $FF.
    for b in blocks: b[0] = ZoneCheck(b)
    discMap = b"".join(bytes(b) for b in blocks)

    boot = bytearray(SECTOR)
    boot[0:4] = struct.pack("<I",0x20000000)                                        # No bad sectors
    boot[0x1C0:0x1FC] = record
    total,carry = 0,0
    for i in range(SECTOR - 2,-1,-1):
        total += boot[i] + carry
        carry,total = total >> 8,total & 0xFF
    boot[SECTOR - 1] = total

    directory = bytearray(2048)
    directory[1:5] = b"Nick"
    directory[2048 - 38:2048 - 35] = struct.pack("<I",root)[:3]                     # Its own parent
    directory[2048 - 35] = ord("$");directory[2048 - 34] = 13
    directory[2048 - 16] = ord("$");directory[2048 - 15] = 13
    directory[2048 - 5:2048 - 1] = b"Nick"
    directory[2047] = DirectoryCheck(directory)
    return size,[(0xC00,bytes(boot)),(mapStart,discMap * 2 + bytes(directory))]

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("harddisk.py <file> [megabytes, 100] [name, HardDisc4]")
        sys.exit(1)
    megabytes = int(sys.argv[2]) if len(sys.argv) > 2 else 100
    if megabytes < 4 or megabytes > 500: sys.exit("It can be from 4 to 500 megabytes")
    if os.path.exists(sys.argv[1]): sys.exit("%s is there already" % sys.argv[1])
    size,parts = MakeDisk(megabytes,sys.argv[3] if len(sys.argv) > 3 else "HardDisc4")
    with open(sys.argv[1],"wb") as f:
        for at,data in parts: f.seek(at);f.write(data)
        f.truncate(size)
    print("%s has %d megabytes" % (sys.argv[1],size // (1024 * 1024)))

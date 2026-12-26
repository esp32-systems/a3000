# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      hardcard.py
#       Purpose :   Make the hard disk card's ROM (arc_card.h) from hardcard.s
#       Date :      26th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       It needs arm-none-eabi-as and arm-none-eabi-objcopy. arc_card.h is kept with the source, so building doesn't.
#

import os,subprocess,tempfile

here = os.path.join(os.path.dirname(os.path.abspath(__file__)),"..","components","archimedes")
with tempfile.TemporaryDirectory() as t:
    o,b = os.path.join(t,"card.o"),os.path.join(t,"card.bin")
    subprocess.check_call(["arm-none-eabi-as","-march=armv3","-o",o,os.path.join(here,"card","hardcard.s")])
    subprocess.check_call(["arm-none-eabi-objcopy","-O","binary","-j",".text",o,b])
    with open(b,"rb") as f: module = f.read()

name = b"Hard disk card\0"
at = 16 + 8 * 3                                                                     # The chunks' directory, then what is in them
rom = bytearray([0x00,0x03,0,0xFF,0xFF,0,0,0])                                      # It has chunks, and says where its interrupt is
rom += bytes([0,0,0,0,0x01,0,0,0])                                                  # No fast interrupt. The other is the first byte's bit 0
rom += bytes([0x81]) + len(module).to_bytes(3,"little") + at.to_bytes(4,"little")   # A module
rom += bytes([0xF5]) + len(name).to_bytes(3,"little") + (at + len(module)).to_bytes(4,"little") # Its name
rom += bytes(8)
rom += module + name
with open(os.path.join(here,"src","arc_card.h"),"w") as f:
    f.write("//\n//      The hard disk card's ROM. scripts/hardcard.py makes this from card/hardcard.s, so change that and not this.\n//\n\n")
    f.write("static const uint8_t cardROM[%d] = {\n" % len(rom))
    for i in range(0,len(rom),16): f.write("    " + ",".join("0x%02X" % n for n in rom[i:i + 16]) + ",\n")
    f.write("};\n")
print("%d bytes" % len(rom))

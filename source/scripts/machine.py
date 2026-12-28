#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      machine.py
#       Purpose :   What belongs to the A3000 in control.py.
#       Date :      27th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       control.py is the same in every emulator. The settings, and what they do, are at its start.
#
# *******************************************************************************************
# *******************************************************************************************

from control import *

NAME = "the A3000"
GREETING = "ARCCONTROL"
ROMS = "acorn-archimedes"
HAS = "turbo sound network profile regs load type joy mouse"
FRAME_RATE = 50.08   # Frames a second, usually
REGISTERS = [ "R{0}".format(n) for n in range(15) ] + [ "PC","PSR" ]
REGISTER_ROW = 6
FLAGS = None
ADDRESS_DIGITS = 7
JOYSTICK = { "left":1,"right":2,"up":4,"down":8,"fire":16,"second":32 }
PLAYERS = {}
DRIVES = { "0":"0","1":"1","4":"4" }
LOAD_AT = None
TYPING = (4,8)

@Command("reset [memory] [model]","turn it off and on, perhaps with that much (1024, 2048 or 4096 K), or as another : a3000, a3010, a3020 or a4000",words = (0,2))
def ResetCommand(link,storage,words,args):
    usage,models = "reset [1024 | 2048 | 4096] [a3000 | a3010 | a3020 | a4000]",("a3000","a3010","a3020","a4000")
    Need(words,0,2,usage)
    memory,model = 0,None
    for w in words:
        if w in ("1024","2048","4096"): memory = int(w)
        elif w.lower() in models: model = models.index(w.lower())
        else: raise ControlError(usage)
    link.Command("RESET","{0:X}".format(memory),*([] if model is None else [ str(model) ]))

@Command("resetkey","press the reset button")
def ResetkeyCommand(link,storage,words,args):
    link.Command("RESETKEY")

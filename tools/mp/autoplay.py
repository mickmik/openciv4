# For tools/mp-local-test.sh: run on both sides as OC4_MP_CHECK_SCRIPT (re-read at every check,
# every 30 frames). At the first check from turn slice OC4_MP_AUTOPLAY_SLICE on (default 301),
# every human seat goes to the AI for OC4_MP_AUTOPLAY_TURNS turns (default 15): the same orders on
# both sides at the same frame, so the games must stay the same.
#
# (Go by the game's turn slice, not by OC4_MP_FRAME: os.environ is Python's copy of the
# environment from its start, and the engine sets OC4_MP_FRAME later.)
import os
from CvPythonExtensions import *

gc = CyGlobalContext()
g = gc.getGame()
if g.getTurnSlice() >= int(os.environ.get("OC4_MP_AUTOPLAY_SLICE", "301")):
	count = getattr(gc, "getMAX_CIV_PLAYERS", None) or getattr(gc, "getMAX_PC_PLAYERS")
	turns = int(os.environ.get("OC4_MP_AUTOPLAY_TURNS", "15"))
	log = os.environ.get("OC4_MP_AUTOPLAY_LOG")
	for p in range(count()):
		pl = gc.getPlayer(p)
		if pl.isAlive() and pl.isHuman() and g.getAIAutoPlay(p) == 0:
			try:
				g.setAIAutoPlay(p, turns)       # mods that autoplay each player (C2C, AND2)
			except TypeError:
				g.setAIAutoPlay(turns)          # the original game: the active player only
			if log:
				open(log, "a").write("autoplay for player %d from slice %d\n" % (p, g.getTurnSlice()))

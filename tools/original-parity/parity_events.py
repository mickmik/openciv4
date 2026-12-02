# The original game's per-turn sync checksums, taken as oc4core --turns prints them, for
# tools/original-parity.sh. Installed as CustomAssets/Python/EntryPoints/CvEventInterface.py
# (in My Games\Beyond the Sword), it replaces the game's own entry point and passes every
# event on to the game's CvEventManager. Python 2.4, as the game's.
#
# OC4_PARITY_OUT=<file> (a Windows path) turns it on: at the first game update after a load
# it starts the AI autoplay for OC4_PARITY_TURNS turns, as oc4core does before its first
# update; then each time the turn has changed it writes "<turn> <checksum>", and at the last
# turn "end 0", and ends the game. With OC4_PARITY_SAVE=1 (a game the original made itself) it
# first quick-saves, the start openciv4 then loads.
import os
import CvEventManager
from CvPythonExtensions import *

def _settings():
	"""OC4_PARITY_OUT and OC4_PARITY_TURNS from the environment, else from C:\\oc4parity.cfg
	("out=<file>" and "turns=<n>" lines): a game Steam starts does not get the caller's environment."""
	values = {}
	try:
		for line in open("C:\\oc4parity.cfg").readlines():
			if "=" in line:
				key, value = line.split("=", 1)
				values[key.strip()] = value.strip()
	except IOError:
		pass
	out = os.environ.get("OC4_PARITY_OUT", values.get("out", ""))
	turns = int(os.environ.get("OC4_PARITY_TURNS", values.get("turns", "100")))
	save = os.environ.get("OC4_PARITY_SAVE", values.get("save", "0")) == "1"
	return out, turns, save

_out, _turns, _save = _settings()


class ParityEventManager(CvEventManager.CvEventManager):
	def __init__(self):
		CvEventManager.CvEventManager.__init__(self)
		self.file = None
		self.lastTurn = -1
		self.endTurn = -1

	def handleEvent(self, argsList):
		# (gameUpdate comes at the start of CvGame::update: the turn that ended in the update
		# before is seen here, before anything of this one runs)
		if _out and argsList[0] == 'gameUpdate':
			self.step()
		return CvEventManager.CvEventManager.handleEvent(self, argsList)

	def step(self):
		game = CyGame()
		turn = game.getGameTurn()
		if self.file is None:
			self.file = open(_out, "w")
			self.lastTurn = turn
			self.endTurn = turn + _turns
			if _save:
				# the start for openciv4 (Saves\\single\\quick), before the autoplay changes anything
				game.doControl(ControlTypes.CONTROL_QUICK_SAVE)
				self.file.write("save %d %08X\n" % (turn, game.calculateSyncChecksum() & 0xFFFFFFFFL))
				self.file.flush()
			game.setAIAutoPlay(_turns)
			return
		if turn == self.lastTurn:
			return
		self.lastTurn = turn
		self.file.write("%d %08X\n" % (turn, game.calculateSyncChecksum() & 0xFFFFFFFFL))
		self.file.flush()
		if turn >= self.endTurn or game.getGameState() == GameStateTypes.GAMESTATE_OVER:
			self.file.write("end 0\n")
			self.file.close()
			os._exit(0)


normalEventManager = ParityEventManager()

def getEventManager():
	return normalEventManager

def onEvent(argsList):
	'Called when a game event happens - return 1 if the event was consumed'
	return getEventManager().handleEvent(argsList)

def applyEvent(argsList):
	return getEventManager().applyEvent(argsList)

def beginEvent(context, argsList=-1):
	return getEventManager().beginEvent(context, argsList)

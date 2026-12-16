## openciv4: the options screen's controls and the player's profile.
##
## The game's options screen (CvOptionsScreen.py) is a CyGTabCtrl: a window of tabs whose
## forms are boxes of controls (vertical and horizontal boxes, panels, labels, check boxes,
## pull downs, sliders, buttons, edit boxes), each control calling back into the script's
## callback module (CvOptionsScreenCallbackInterface) when it is used. Here the boxes are laid
## out (each box's children one under / beside another, the space shared) onto a screen of
## oc4screens' widgets, a tab at a time.
##
## CyUserProfile is the player's profile those callbacks read and set: the volumes (the sounds
## play as loud), the graphic and player options, the clock; kept in the profile file the host
## names (Documents\My Games\openciv4\profile.ini).

import CvPythonExtensions as _cpe
import oc4host
import oc4screens

OPTIONS = 31002 # its python file id (none of the game's screens has it)
W, H = 800, 600

# ---------------------------------------------------------------- the profile

_VOLUME_STOPS = 20
_VOLUMES = ('Master', 'Music', 'SoundEffects', 'Speech', 'Ambience', 'Interface')
_UI_SCALES = (0, 100, 125, 150, 200) # the resolution's choices: the interface's scale, 0 the window's own


def _scales():
	"""The scales the resolution offers at this window's size: one per size (a small window
	cannot scale up as far, so several come out the same), the player's own kept among them."""
	out, seen = [0], {}
	for scale in _UI_SCALES[1:]:
		size = tuple(oc4host.ui_size_at(scale))
		if size not in seen:
			seen[size] = scale
			out.append(scale)
		elif scale == _profile['uiScale']:
			out[out.index(seen[size])] = seen[size] = scale
	return out

_profile = {
	'name': 'openciv4',
	'volume': dict((v, _VOLUME_STOPS) for v in _VOLUMES),
	'nosound': dict((v, False) for v in _VOLUMES),
	'graphic': {},
	'player': {},
	'clock': False, 'hours24': False,
	'graphicsLevel': 0, 'renderQuality': 0, 'globeView': 0, 'movieQuality': 0, 'mainMenu': 0, 'antiAliasing': 2, 'uiScale': 0,
	'shadows': 2, 'shadowDetail': 1, 'corners': 2, 'waterColour': 2, 'foam': 2, 'waves': 2, 'borders': 1,
	'speakers': '', 'musicPath': '', 'voice': False,
	'wasdPan': False, 'autoEndTurn': False, 'edgeScroll': True, 'keepAttacker': False, 'wideTech': True, 'stackBattles': True,
	'language': -1, # the game's (the options' pull down), -1 the computer's
}

# The game's languages, in its order (CivilizationIV.ini's Language: English 0, French 1, ...).
_LANGUAGES = ('en', 'fr', 'de', 'it', 'es')

# The effects, each chosen on its own on the graphics tab, where the original has its one render
# quality: the profile's keys in the host's order (set_effect), their levels as they start, and
# what the tab shows for each (English, French): its label and its levels' names.
_EFFECTS = ('shadows', 'shadowDetail', 'corners', 'waterColour', 'foam', 'waves', 'borders')
_EFFECT_DEFAULTS = (2, 1, 2, 2, 2, 2, 1)
# (what the one render quality gave: high, medium, low)
_EFFECTS_BY_QUALITY = ((2, 1, 2, 2, 2, 2, 1), (2, 0, 0, 2, 2, 2, 1), (0, 0, 0, 0, 0, 0, 1))
_EFFECT_TEXTS = (
	((u'Shadows', u'None', u'Light', u'Normal', u'Strong'), (u'Ombres port\xe9es', u'Aucune', u'L\xe9g\xe8res', u'Normales', u'Fortes')),
	((u'Shadow detail', u'Normal', u'High'), (u'Finesse des ombres', u'Normale', u'Haute')),
	((u'Corner shade', u'None', u'Light', u'Normal', u'Strong'), (u'Ombre des recoins', u'Aucune', u'L\xe9g\xe8re', u'Normale', u'Forte')),
	((u'Water colour', u'Original', u'Light', u'Normal', u'Strong'), (u"Couleur de l'eau", u"D'origine", u'L\xe9g\xe8re', u'Normale', u'Forte')),
	((u'Foam', u'None', u'Light', u'Normal', u'Strong'), (u'\xc9cume', u'Aucune', u'L\xe9g\xe8re', u'Normale', u'Forte')),
	((u'Waves and reflections', u'None', u'Light', u'Normal', u'Strong'), (u'Vagues et reflets', u'Aucuns', u'L\xe9gers', u'Normaux', u'Forts')),
	# (two colours: a band of the owner's second colour inside the line, as Civilization VI draws them)
	((u'Borders', u'Original', u'Two colours'), (u'Fronti\xe8res', u"D'origine", u'Deux couleurs')),
)


def _path():
	try:
		return oc4host.profile_path()
	except Exception:
		return ''


def _load():
	path = _path()
	if not path:
		return
	try:
		f = open(path, 'r')
	except IOError:
		return
	seen = set()
	try:
		for line in f:
			if '=' not in line:
				continue
			key, value = line.strip().split('=', 1)
			parts = key.split('.')
			try:
				if parts[0] in ('volume',) and parts[1] in _VOLUMES:
					_profile['volume'][parts[1]] = max(0, min(_VOLUME_STOPS, int(value)))
				elif parts[0] == 'nosound' and parts[1] in _VOLUMES:
					_profile['nosound'][parts[1]] = value == '1'
				elif parts[0] in ('graphic', 'player'):
					_profile[parts[0]][int(parts[1])] = value == '1'
				elif parts[0] in ('clock', 'hours24', 'voice', 'wasdPan', 'autoEndTurn', 'edgeScroll', 'keepAttacker', 'wideTech', 'stackBattles'):
					_profile[parts[0]] = value == '1'
				elif parts[0] in ('graphicsLevel', 'renderQuality', 'globeView', 'movieQuality', 'mainMenu', 'antiAliasing', 'uiScale', 'language') + _EFFECTS:
					_profile[parts[0]] = int(value)
					seen.add(parts[0])
				elif parts[0] in ('name', 'speakers', 'musicPath'):
					_profile[parts[0]] = value
			except (ValueError, IndexError):
				pass
	finally:
		f.close()
	# (a profile from before the effects were chosen each on its own: what its render quality gave)
	if 'renderQuality' in seen and not seen.intersection(_EFFECTS):
		for key, level in zip(_EFFECTS, _EFFECTS_BY_QUALITY[max(0, min(2, _profile['renderQuality']))]):
			_profile[key] = level


def _save():
	path = _path()
	if not path:
		return
	lines = []
	for key in ('name', 'speakers', 'musicPath'):
		lines.append('%s=%s' % (key, _profile[key]))
	for key in ('clock', 'hours24', 'voice', 'wasdPan', 'autoEndTurn', 'edgeScroll', 'keepAttacker', 'wideTech', 'stackBattles'):
		lines.append('%s=%d' % (key, 1 if _profile[key] else 0))
	for key in ('graphicsLevel', 'renderQuality', 'globeView', 'movieQuality', 'mainMenu', 'antiAliasing', 'uiScale', 'language') + _EFFECTS:
		lines.append('%s=%d' % (key, _profile[key]))
	for v in _VOLUMES:
		lines.append('volume.%s=%d' % (v, _profile['volume'][v]))
		lines.append('nosound.%s=%d' % (v, 1 if _profile['nosound'][v] else 0))
	for kind in ('graphic', 'player'):
		for i, on in sorted(_profile[kind].items()):
			lines.append('%s.%d=%d' % (kind, i, 1 if on else 0))
	try:
		f = open(path, 'w')
		f.write('\n'.join(lines) + '\n')
		f.close()
	except IOError:
		pass


def _language():
	"""The profile's language; without one, the computer's (as the original takes the one
	installed), English when it has none of the game's."""
	if _profile['language'] >= 0:
		return _profile['language']
	import os
	for name in ('LC_ALL', 'LC_MESSAGES', 'LANG'):
		value = os.environ.get(name, '')
		if value:
			code = value[:2].lower()
			return code in _LANGUAGES and _LANGUAGES.index(code) or 0
	return 0


def _applyLanguage():
	"""The language the texts are read in: at the start only, before they are read (a change
	shows from the next start, the original's way)."""
	try:
		oc4host.set_language(_language())
	except Exception:
		pass


def _applyGraphics():
	"""The graphic options the profile has, to the host (the game core and the window ask it)."""
	try:
		oc4host.reset_graphic_options()
		for i, on in _profile['graphic'].items():
			oc4host.set_graphic_option(int(i), bool(on))
		oc4host.set_ui_scale(_profile['uiScale'])
		oc4host.set_antialiasing(_profile['antiAliasing'])
		for i, key in enumerate(_EFFECTS):
			oc4host.set_effect(i, _profile[key])
		oc4host.set_wasd_pan(_profile['wasdPan'])
		oc4host.set_auto_end_turn(_profile['autoEndTurn'])
		oc4host.set_edge_scroll(_profile['edgeScroll'])
		oc4host.set_keep_attacker(_profile['keepAttacker'])
		oc4host.set_stack_battles(_profile['stackBattles'])
	except Exception:
		pass
	oc4screens.setWideTech(_profile['wideTech'])


def playerOptions():
	"""The player's options the profile has, (option, on), for the game that starts: the original
	keeps them from one game to the next."""
	return sorted(_profile['player'].items())


def playerOptionChosen(i, on):
	"""The player chose one in the game: kept."""
	_profile['player'][int(i)] = bool(on)
	_save()


# W A S D panning (openciv4's own option, no game's): its check box on the options' Game tab,
# above the language; while it is on, Ctrl+Shift+W in the window turns it off (the host calls setWasdPan).
WASD_PAN_CHECKBOX = 'Oc4WasdPanCheckBox'


def setWasdPan(on):
	"""Ctrl+Shift+W: the player's choice, kept."""
	_profile['wasdPan'] = bool(on)
	_save()
	ctrl = _state['ctrl']
	if ctrl is not None:
		ctrl.setValue(WASD_PAN_CHECKBOX, bool(on))


def handleWasdPanClicked(args):
	on = bool(args[0])
	_profile['wasdPan'] = on
	_save()
	try:
		oc4host.choose_wasd_pan(on)
	except Exception:
		pass
	return 1


def _wasdPanOn():
	try:
		return bool(oc4host.wasd_pan())
	except Exception:
		return _profile['wasdPan']


# Ending idle turns (openciv4's own option too): its check box under W A S D's; Ctrl+Shift+E in
# the window changes it as well (the host calls setAutoEndTurn).
AUTO_END_TURN_CHECKBOX = 'Oc4AutoEndTurnCheckBox'


def setAutoEndTurn(on):
	"""Ctrl+Shift+E: the player's choice, kept."""
	_profile['autoEndTurn'] = bool(on)
	_save()
	ctrl = _state['ctrl']
	if ctrl is not None:
		ctrl.setValue(AUTO_END_TURN_CHECKBOX, bool(on))


def handleAutoEndTurnClicked(args):
	on = bool(args[0])
	_profile['autoEndTurn'] = on
	_save()
	try:
		oc4host.choose_auto_end_turn(on)
	except Exception:
		pass
	return 1


def _autoEndTurnOn():
	try:
		return bool(oc4host.auto_end_turn())
	except Exception:
		return _profile['autoEndTurn']


# Edge scrolling (openciv4's own option, on by default as in the original): its check box under
# the others on the Game tab.
EDGE_SCROLL_CHECKBOX = 'Oc4EdgeScrollCheckBox'


def handleEdgeScrollClicked(args):
	on = bool(args[0])
	_profile['edgeScroll'] = on
	_save()
	try:
		oc4host.choose_edge_scroll(on)
	except Exception:
		pass
	return 1


def _edgeScrollOn():
	try:
		return bool(oc4host.edge_scroll())
	except Exception:
		return _profile['edgeScroll']


# The technology advisor as wide as the window (openciv4's own option, on by default here; the
# original's is 1024 x 768 in the middle): its check box under keeping the attacker.
WIDE_TECH_CHECKBOX = 'Oc4WideTechCheckBox'


def handleWideTechClicked(args):
	_profile['wideTech'] = bool(args[0])
	_save()
	oc4screens.setWideTech(_profile['wideTech'])
	return 1


# After an attack, the camera and the selection stay on the unit that attacked (openciv4's own
# option, off by default: the original selects the next unit and looks at it as soon as the
# battle ends): its check box under edge scrolling.
KEEP_ATTACKER_CHECKBOX = 'Oc4KeepAttackerCheckBox'


def handleKeepAttackerClicked(args):
	on = bool(args[0])
	_profile['keepAttacker'] = on
	_save()
	try:
		oc4host.set_keep_attacker(on)
	except Exception:
		pass
	return 1


def _keepAttackerOn():
	try:
		return bool(oc4host.keep_attacker())
	except Exception:
		return _profile['keepAttacker']


# A stack attack's battles shown (openciv4's own option, on by default: with Stack Attack the
# original fights a group's battles at once and shows none of them): its check box under the
# camera's.
STACK_BATTLES_CHECKBOX = 'Oc4StackBattlesCheckBox'


def handleStackBattlesClicked(args):
	on = bool(args[0])
	_profile['stackBattles'] = on
	_save()
	try:
		oc4host.set_stack_battles(on)
	except Exception:
		pass
	return 1


def _stackBattlesOn():
	try:
		return bool(oc4host.stack_battles())
	except Exception:
		return _profile['stackBattles']


# The effects' pull downs on the graphics tab: kept in the profile and taken at once.
_EFFECT_DROPDOWN = 'Oc4Effect%dDropdownBox'


def _effectTexts(i):
	return _EFFECT_TEXTS[i][1 if _language() == 1 else 0]


def handleEffectDropdownInput(args):
	level, name = int(args[0]), str(args[1])
	for i, key in enumerate(_EFFECTS):
		if name == _EFFECT_DROPDOWN % i:
			_profile[key] = max(0, min(len(_EFFECT_TEXTS[i][0]) - 2, level))
			_save()
			try:
				oc4host.set_effect(i, _profile[key])
			except Exception:
				pass


def _graphicDefault(i):
	try:
		return bool(_cpe.CyGlobalContext().getGraphicOptionInfo(int(i)).getDefault())
	except Exception:
		return False


def _applyVolumes():
	"""The sounds as loud as the profile says (a kind without sound, or the master: none)."""
	gains = []
	for v in _VOLUMES:
		g = float(_profile['volume'][v]) / _VOLUME_STOPS
		if _profile['nosound'][v]:
			g = 0.0
		gains.append(g)
	try:
		oc4host.set_volumes(gains)
	except Exception:
		pass


class _UserProfile(object):
	"""CyUserProfile: the player's options (one profile, the host's file)."""

	def __getattr__(self, name):
		if name.startswith('__'):
			raise AttributeError(name)
		return lambda *args, **kwargs: 0

	# the profile itself
	def getProfileName(self): return _profile['name']
	def setProfileName(self, s): _profile['name'] = str(s)
	def getNumProfileFiles(self): return 1
	def getProfileFileName(self, i): return 'PROFILES\\%s.prf' % _profile['name']
	def loadProfileFileNames(self): pass
	def readFromFile(self, s): _load(); _applyVolumes(); _applyGraphics(); return True
	def writeToFile(self, s): _save(); return True
	def deleteProfileFile(self, s): return False
	def resetOptions(self, eTab):
		if eTab == _cpe.TabGroupTypes.TABGROUP_GRAPHICS:
			_profile['graphic'].clear()
			for i, key in enumerate(_EFFECTS):
				_profile[key] = _EFFECT_DEFAULTS[i]
				if _state['ctrl'] is not None:
					_state['ctrl'].setValue(_EFFECT_DROPDOWN % i, _profile[key])
			_save()
			_applyGraphics()
		elif eTab == _cpe.TabGroupTypes.TABGROUP_AUDIO:
			for v in _VOLUMES:
				_profile['volume'][v], _profile['nosound'][v] = _VOLUME_STOPS, False
			_applyVolumes()
		elif eTab == _cpe.TabGroupTypes.TABGROUP_GAME:
			_profile['player'].clear()
		elif eTab == _cpe.TabGroupTypes.TABGROUP_CLOCK:
			_profile['clock'] = _profile['hours24'] = False

	# graphics
	def getGraphicOption(self, i): return _profile['graphic'].get(int(i), _graphicDefault(i))
	def setGraphicOption(self, i, b): _profile['graphic'][int(i)] = bool(b); _save(); _applyGraphics()
	def getGraphicsLevel(self): return _profile['graphicsLevel']
	def setGraphicsLevel(self, i): _profile['graphicsLevel'] = int(i)
	def getRenderQualityLevel(self): return _profile['renderQuality']
	# (kept for the scripts, without an effect: the effects are chosen each on its own)
	def setRenderQualityLevel(self, i): _profile['renderQuality'] = int(i)
	def getGlobeViewRenderLevel(self): return _profile['globeView']
	def setGlobeViewRenderLevel(self, i): _profile['globeView'] = int(i)
	def getMovieQualityLevel(self): return _profile['movieQuality']
	def setMovieQualityLevel(self, i): _profile['movieQuality'] = int(i)
	def getMainMenu(self): return _profile['mainMenu']
	def setMainMenu(self, i): _profile['mainMenu'] = int(i)
	# (the options' choices: 0 none, then 2, 4 and 8 samples a pixel, as many as the GPU takes;
	# taken at once)
	def getAntiAliasing(self): return max(0, min(_profile['antiAliasing'], self.getAntiAliasingMaxMultiSamples()))
	def setAntiAliasing(self, i):
		if int(i) != _profile['antiAliasing']:
			_profile['antiAliasing'] = int(i)
			_save()
			try:
				oc4host.set_antialiasing(int(i))
			except Exception:
				pass
	def getAntiAliasingMaxMultiSamples(self):
		try:
			return oc4host.max_antialiasing()
		except Exception:
			return 0
	# (the map keeps the window's pixels: the resolution's choices are the interface's, which
	# takes effect at once)
	def getResolution(self):
		scale = _profile['uiScale']
		scales = _scales()
		return scales.index(scale) if scale in scales else 0
	def setResolution(self, i):
		scales = _scales()
		scale = scales[int(i)] if 0 <= int(i) < len(scales) else 0
		if scale != _profile['uiScale']:
			_profile['uiScale'] = scale
			_save()
			oc4host.set_ui_scale(scale)
	def getResolutionMaxModes(self): return len(_scales())
	def getResolutionString(self, i):
		scales = _scales()
		scale = scales[int(i)] if 0 <= int(i) < len(scales) else 0
		w, h = oc4host.ui_size_at(scale)
		if not (w and h):
			# (before the window has said its size: the interface's own, as the screens lay out)
			w, h = oc4screens._resolution[0], oc4screens._resolution[1]
		# The one in use as the original writes a resolution: the scripts ask for it to know the
		# screen's size (Caveman2Cosmos splits it on " x "). The others with their scale.
		if int(i) == self.getResolution():
			return '%d x %d' % (w, h)
		return '%dx%d (%s)' % (w, h, '%d%%' % scale if scale else 'Auto')

	# the player's options (the game's own when one is on: the active player's)
	def getPlayerOption(self, i):
		try:
			game = _cpe.CyGame()
			player = _cpe.CyGlobalContext().getPlayer(game.getActivePlayer())
			if player is not None and not getattr(player, 'isNone', lambda: False)():
				return player.isOption(int(i))
		except Exception:
			pass
		if int(i) in _profile['player']:
			return _profile['player'][int(i)]
		try:
			return bool(_cpe.CyGlobalContext().getPlayerOptionsInfoByIndex(int(i)).getDefault())
		except Exception:
			return False
	def setPlayerOption(self, i, b): _profile['player'][int(i)] = bool(b)

	# sounds
	def getVolumeStops(self): return _VOLUME_STOPS
	def recalculateAudioSettings(self): _applyVolumes()
	def getMusicPath(self): return _profile['musicPath']
	def setMusicPath(self, s): _profile['musicPath'] = str(s)
	def musicPathDialogBox(self): pass
	def getSpeakerConfig(self): return _profile['speakers']
	def setSpeakerConfig(self, s): _profile['speakers'] = str(s)
	def getSpeakerConfigFromList(self, i): return ''
	def useVoice(self): return _profile['voice']
	def setUseVoice(self, b): _profile['voice'] = bool(b)
	def getNumCaptureDevices(self): return 0
	def getNumPlaybackDevices(self): return 0
	def getCaptureDeviceIndex(self): return 0
	def getPlaybackDeviceIndex(self): return 0
	def getCaptureDeviceDesc(self, i): return ''
	def getPlaybackDeviceDesc(self, i): return ''
	def getCaptureVolume(self): return 0
	def getPlaybackVolume(self): return 0
	def getMaxCaptureVolume(self): return 0
	def getMaxPlaybackVolume(self): return 0

	# the clock
	def isClockOn(self): return _profile['clock']
	def setClockOn(self, b): _profile['clock'] = bool(b)
	def is24Hours(self): return _profile['hours24']
	def set24Hours(self, b): _profile['hours24'] = bool(b)
	def wasClockJustTurnedOn(self): return False
	def setClockJustTurnedOn(self, b): pass

	# the map's toggles by the minimap, as they start
	def getGrid(self): return False
	def getMap(self): return False
	def getYields(self): return False
	def getScores(self): return True


def _volumeAccessors():
	for v in _VOLUMES:
		def get(self, v=v): return _profile['volume'][v]
		def set(self, i, v=v):
			_profile['volume'][v] = max(0, min(_VOLUME_STOPS, int(i)))
			_applyVolumes()
		def isNo(self, v=v): return _profile['nosound'][v]
		def setNo(self, b, v=v):
			_profile['nosound'][v] = bool(b)
			_applyVolumes()
		setattr(_UserProfile, 'get%sVolume' % v, get)
		setattr(_UserProfile, 'set%sVolume' % v, set)
		setattr(_UserProfile, 'is%sNoSound' % v, isNo)
		setattr(_UserProfile, 'set%sNoSound' % v, setNo)


_volumeAccessors()


# ---------------------------------------------------------------- the tab control

class _Node(object):
	__slots__ = ('id', 'kind', 'name', 'children', 'text', 'value', 'items', 'callback', 'flags', 'style', 'minimum', 'maximum', 'tip')

	def __init__(self, id, kind, name):
		self.id, self.kind, self.name = id, kind, name
		self.children, self.text, self.value, self.items, self.callback = [], u'', 0, (), None
		self.flags, self.style, self.minimum, self.maximum, self.tip = set(), '', 0, 0, u''


_state = {'ctrl': None, 'dirty': False}


def _text(s):
	try:
		return oc4screens._text(s)
	except Exception:
		return u'%s' % (s,)


class CyGTabCtrl(object):
	"""A window of tabs, its forms boxes of controls; at most one up (the options screen's)."""

	def __init__(self, szName='', bStatic=False, bCloseButton=False):
		self._title = _text(szName)
		self._nodes = {}   # id: node
		self._byName = {}  # name: the last node so named (some names are used again in other forms)
		self._tabs = []    # (form node, label)
		self._tab = 0
		self._next = 1
		self._shown = True
		self._size = (W, H)
		_state['ctrl'] = self
		_schedule()

	def __getattr__(self, name):
		if name.startswith('__'):
			raise AttributeError(name)
		return lambda *args, **kwargs: None

	# the window
	def setModal(self, i): pass
	def setSize(self, w, h):
		# (the window's size: the game's options 800 x 600, BUG's 950 x 715 for its 14 tabs)
		self._size = (max(400, int(w)), max(300, int(h)))
		_schedule()
	def setControlsExpanding(self, b): pass
	def setColumnLength(self, i): pass
	def destroy(self):
		self._shown = False
		if _state['ctrl'] is self:
			_state['ctrl'] = None
		oc4screens.reset(OPTIONS)
		oc4screens.hide(OPTIONS)

	def _node(self, kind, parent, name):
		n = _Node(self._next, kind, str(name))
		self._next += 1
		self._nodes[n.id] = n
		self._byName[n.name] = n
		p = self._byName.get(str(parent))
		if p is not None:
			p.children.append(n)
		_schedule()
		return n

	def _callback(self, n, module, function, arg):
		n.callback = (str(module), str(function), arg)

	def attachTabItem(self, szName, szLabel):
		n = _Node(self._next, 'form', str(szName))
		self._next += 1
		self._nodes[n.id] = n
		self._byName[n.name] = n
		self._tabs.append((n, _text(szLabel)))
		_schedule()

	def attachVBox(self, parent, name): self._node('vbox', parent, name)
	def attachHBox(self, parent, name):
		# (openciv4's own option, on the Game tab above the language)
		if str(parent) == 'GamePanelCenter' and str(name) == 'LangHBox':
			# (in the game's two columns, as long as each other: the left one, then the right one)
			self.attachCheckBox('GameVBox1', WASD_PAN_CHECKBOX, u'Pan the map with W A S D', 'oc4options', 'handleWasdPanClicked',
				WASD_PAN_CHECKBOX, _wasdPanOn())
			self.setToolTip(WASD_PAN_CHECKBOX, u'Holding W, A, S or D on its own moves the map, as the arrows do. Their own hotkeys '
				u'(S Sentry, A Automate, W next unit, D destroy) then need the unit\'s buttons; with Shift, Ctrl or Alt they are the '
				u'game\'s as ever, and in menus and screens they are letters. Ctrl+Shift+W turns it off.')
			self.attachCheckBox('GameVBox2', AUTO_END_TURN_CHECKBOX, u'End idle turns automatically (Ctrl+Shift+E)', 'oc4options', 'handleAutoEndTurnClicked',
				AUTO_END_TURN_CHECKBOX, _autoEndTurnOn())
			self.setToolTip(AUTO_END_TURN_CHECKBOX, u'When no unit needs orders and nothing is open, the turn ends after 2 seconds '
				u'even if you did nothing in it. Press a key or click while it waits to stay on that turn. Popups, the city '
				u'screen and other screens pause it. Pair with Automate Production and automated workers to let the game run.')
			self.attachCheckBox('GameVBox2', EDGE_SCROLL_CHECKBOX, u'Scroll the map at the screen edge', 'oc4options', 'handleEdgeScrollClicked',
				EDGE_SCROLL_CHECKBOX, _edgeScrollOn())
			self.setToolTip(EDGE_SCROLL_CHECKBOX, u'Moving the mouse to the edge of the screen or window moves the map that way. '
				u'Turn it off to pan only with the arrow keys (or W A S D) and the mouse.')
			self.attachCheckBox('GameVBox2', KEEP_ATTACKER_CHECKBOX, u'Keep the camera on a unit after it attacks', 'oc4options', 'handleKeepAttackerClicked',
				KEEP_ATTACKER_CHECKBOX, _keepAttackerOn())
			self.setToolTip(KEEP_ATTACKER_CHECKBOX, u'After your unit attacks, the camera stays on it and it stays selected until you '
				u'click or press a key, so you see how the battle ended. Off, as in the original game, the next unit that needs '
				u'orders is selected and the camera goes to it as soon as the battle is over.')
			self.attachCheckBox('GameVBox2', STACK_BATTLES_CHECKBOX, u'Show the battles of a stack attack', 'oc4options', 'handleStackBattlesClicked',
				STACK_BATTLES_CHECKBOX, _stackBattlesOn())
			self.setToolTip(STACK_BATTLES_CHECKBOX, u'With Stack Attack, a group fights all its battles at once, and so does a group '
				u'of planes its strikes. On, you then see them one after another, a little faster than a single battle, though '
				u'they are already decided; a click on the map, Esc or the space bar passes them. Off, as in the original game, '
				u'none of them is shown.')
			self.attachCheckBox('GameVBox2', WIDE_TECH_CHECKBOX, u'Technology advisor as wide as the window', 'oc4options', 'handleWideTechClicked',
				WIDE_TECH_CHECKBOX, _profile['wideTech'])
			self.setToolTip(WIDE_TECH_CHECKBOX, u'The technology tree fills the width of the window, so more of it shows at once, '
				u'and is a little higher, so that it needs no scroll bar at its side. Off, it is the original\'s 1024 x 768.')
		self._node('hbox', parent, name)
	def attachPanel(self, parent, name): self._node('panel', parent, name)
	def attachScrollPanel(self, parent, name): self._node('vbox', parent, name)
	def attachSpacer(self, parent): self._node('spacer', parent, '')
	def attachHSeparator(self, parent, name): self._node('hsep', parent, name)
	def attachVSeparator(self, parent, name): self._node('vsep', parent, name)

	def attachLabel(self, parent, name, text):
		# (where the original has its one render quality: the effects, each on its own)
		if str(name) == 'GraphicsQualityLabel':
			for i in range(len(_EFFECTS)):
				n = self._node('label', parent, 'Oc4Effect%dLabel' % i)
				n.text = _effectTexts(i)[0]
				n.flags.add('CF_LABEL_DEFAULTSIZE')
			return
		self._node('label', parent, name).text = _text(text)

	def attachImage(self, parent, name, path):
		self._node('image', parent, name).text = str(path)

	def attachCheckBox(self, parent, name, text, module, function, arg, bValue):
		n = self._node('checkbox', parent, name)
		n.text, n.value = _text(text), bool(bValue)
		self._callback(n, module, function, arg)

	def attachRadioButton(self, parent, name, text, module, function, arg, bValue):
		n = self._node('radio', parent, name)
		n.text, n.value = _text(text), bool(bValue)
		self._callback(n, module, function, arg)

	def attachButton(self, parent, name, text, module, function, arg):
		n = self._node('button', parent, name)
		n.text = _text(text)
		self._callback(n, module, function, arg)

	def attachEdit(self, parent, name, text, module, function, arg):
		n = self._node('edit', parent, name)
		n.text = _text(text)
		self._callback(n, module, function, arg)

	def attachDropDown(self, parent, name, desc, items, module, function, arg, iValue):
		if str(name) == 'RenderQualityDropdownBox':
			for i, key in enumerate(_EFFECTS):
				n = self._node('dropdown', parent, _EFFECT_DROPDOWN % i)
				n.items, n.value = tuple(_effectTexts(i)[1:]), _profile[key]
				self._callback(n, 'oc4options', 'handleEffectDropdownInput', n.name)
			return
		n = self._node('dropdown', parent, name)
		n.items, n.value = tuple(_text(i) for i in items), int(iValue)
		self._callback(n, module, function, arg)

	def _slider(self, kind, parent, name, module, function, arg, iMin, iMax, iValue):
		n = self._node(kind, parent, name)
		n.minimum, n.maximum, n.value = int(iMin), int(iMax), int(iValue)
		self._callback(n, module, function, arg)

	def attachHSlider(self, parent, name, module, function, arg, iMin, iMax, iValue):
		self._slider('hslider', parent, name, module, function, arg, iMin, iMax, iValue)

	def attachVSlider(self, parent, name, module, function, arg, iMin, iMax, iValue):
		self._slider('vslider', parent, name, module, function, arg, iMin, iMax, iValue)

	# what the script sets and reads
	def setLayoutFlag(self, name, flag):
		n = self._byName.get(str(name))
		if n is not None:
			n.flags.add(str(flag))

	def setControlFlag(self, name, flag): self.setLayoutFlag(name, flag)

	def setStyle(self, name, style):
		n = self._byName.get(str(name))
		if n is not None:
			n.style = str(style)

	def setToolTip(self, name, text):
		n = self._byName.get(str(name))
		if n is not None:
			n.tip = _text(text)

	def setValue(self, name, value):
		n = self._byName.get(str(name))
		if n is not None:
			n.value = value
			_schedule()

	def getValue(self, name):
		n = self._byName.get(str(name))
		return n.value if n is not None else 0

	def setText(self, name, text):
		n = self._byName.get(str(name))
		if n is not None:
			n.text = _text(text)
			_schedule()

	def getText(self, name):
		n = self._byName.get(str(name))
		if n is None:
			return u''
		if n.kind == 'edit':
			# (as typed in)
			w = _screen()._s.get('OptW%d' % n.id)
			if w is not None:
				n.text = w.text
		return n.text

	def changeDropdownContents(self, name, items):
		n = self._byName.get(str(name))
		if n is not None:
			n.items = tuple(_text(i) for i in items)
			_schedule()

	def setFocus(self, *args): pass
	def setEnabled(self, *args): pass


def _schedule():
	_state['dirty'] = True
	oc4screens._changed()


def _screen():
	return oc4screens.CyGInterfaceScreen('OpenCiv4Options', OPTIONS)


# ---------------------------------------------------------------- laying it out

# (as the original lays its controls out: a check box's row 31 apart from the next)
_ROW = {'label': 24, 'checkbox': 28, 'radio': 28, 'dropdown': 28, 'button': 30, 'edit': 28, 'hslider': 18, 'hsep': 10,
	'spacer': 8, 'image': 4, 'vsep': 0}
_GAP = 3
_PAD = 8


def _rows(n, w):
	"""Columns side by side (an horizontal box of vertical ones: the graphics tab's labels and
	their pull downs) share their rows, each as high as its highest: a label stays level with
	the pull down it names, as in the original. None for any other box."""
	if n.kind != 'hbox' or len(n.children) < 2 or any(c.kind != 'vbox' for c in n.children):
		return None
	widths = _shares(n, w)
	rows = []
	for c, cw in zip(n.children, widths):
		for i, r in enumerate(c.children):
			h = _height(r, cw)
			if i < len(rows):
				rows[i] = max(rows[i], h)
			else:
				rows.append(h)
	return rows


def _height(n, w):
	k = n.kind
	if k in _ROW:
		return _ROW[k]
	if k == 'vslider':
		return 4 * (n.maximum - n.minimum + 1) + 4
	if k == 'hbox':
		rows = _rows(n, w)
		if rows is not None:
			return sum(rows) + _GAP * max(0, len(rows) - 1)
		widths = _shares(n, w)
		return max([_height(c, cw) for c, cw in zip(n.children, widths)] or [0])
	pad = _PAD if k == 'panel' else 0
	inner = w - 2 * pad
	h = sum(_height(c, inner) for c in n.children) + _GAP * max(0, len(n.children) - 1)
	return h + 2 * pad


def _natural(n):
	"""A label's own width (CF_LABEL_DEFAULTSIZE, as BUG asks for its pull downs' titles)."""
	try:
		return oc4screens._textWidth(u'<font=2>' + n.text + u'</font>', _cpe.FontTypes.GAME_FONT) + 8
	except Exception:
		return 8 * len(n.text) + 8


def _shares(n, w):
	"""The widths of an horizontal box's children: separators and spacers narrow, labels of their
	default size (CF_LABEL_DEFAULTSIZE) as wide as their text (up to half the box), the rest alike."""
	fixed = dict((c.id, 12) for c in n.children if c.kind in ('vsep', 'spacer'))
	if len(n.children) > 1:
		for c in n.children:
			# (a label beside a pull down laid out at its left, the Game tab's language: as wide as
			# its word, the pull down right beside it, as the original's)
			beside = any(o.kind == 'dropdown' and 'LAYOUT_LEFT' in o.flags for o in n.children)
			if c.kind == 'label' and ('CF_LABEL_DEFAULTSIZE' in c.flags or beside):
				fixed[c.id] = min(_natural(c), w / 2)
			# (a column of such labels, beside what they name: as wide as the widest)
			elif c.kind == 'vbox' and c.children and all(r.kind == 'label' and 'CF_LABEL_DEFAULTSIZE' in r.flags for r in c.children):
				fixed[c.id] = min(max(_natural(r) for r in c.children), w * 0.6)
	others = [c for c in n.children if c.id not in fixed]
	rest = max(0, w - sum(fixed.values()) - _GAP * max(0, len(n.children) - 1))
	each = rest / max(1, len(others))
	return [fixed.get(c.id, each) for c in n.children]


def _buttonWidth(n):
	"""A button as wide as its word, as the original's."""
	try:
		return max(80, oc4screens._textWidth(u'<font=3>' + n.text + u'</font>', _cpe.FontTypes.GAME_FONT) + 40)
	except Exception:
		return max(80, 9 * len(n.text) + 40)


def _place(screen, n, x, y, w, h):
	k = n.kind
	name = 'OptW%d' % n.id
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	font = _cpe.FontTypes.GAME_FONT
	if k == 'hbox':
		rows = _rows(n, w)
		cx = x
		widths = _shares(n, w)
		# (a row of buttons centred, LAYOUT_HCENTER: each as wide as its word, the row in the middle)
		if 'LAYOUT_HCENTER' in n.flags and n.children and all(c.kind in ('button', 'spacer') for c in n.children):
			widths = [_buttonWidth(c) if c.kind == 'button' else 12 for c in n.children]
			cx = x + max(0, (w - sum(widths) - _GAP * 4 * (len(widths) - 1)) / 2)
			for c, cw in zip(n.children, widths):
				_place(screen, c, cx, y, cw, _height(c, cw))
				cx += cw + _GAP * 4
			return
		for c, cw in zip(n.children, widths):
			if rows is None:
				_place(screen, c, cx, y, cw, _height(c, cw))
			else:
				cy = y
				for r, rh in zip(c.children, rows):
					# (a label in the middle of its row's height: level with its pull down's text)
					dy = (rh - _ROW['label']) // 2 if r.kind == 'label' else 0
					_place(screen, r, cx, cy + dy, cw, rh - dy)
					cy += rh + _GAP
			cx += cw + _GAP
		return
	if k in ('vbox', 'form', 'panel'):
		pad = _PAD if k == 'panel' else 0
		if k == 'panel':
			screen.addPanel(name, u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_IN)
			if n.style:
				screen.setStyle(name, n.style)
		heights = [_height(c, w - 2 * pad) for c in n.children]
		# (the height to spare goes to what expands, LAYOUT_SIZE_VEXPANDING: the Game tab's options,
		# so that the language and its buttons sit at the foot, as the original's)
		spare = (h - 2 * pad) - (sum(heights) + _GAP * max(0, len(heights) - 1))
		# (a tab's form fills the window under the tabs: what it holds, the boxes in it, with it)
		grow = [i for i, c in enumerate(n.children) if 'LAYOUT_SIZE_VEXPANDING' in c.flags or (k == 'form' and c.kind in ('vbox', 'panel'))]
		if spare > 0 and grow:
			for i in grow:
				heights[i] += spare / len(grow)
		cy = y + pad
		for c, ch in zip(n.children, heights):
			_place(screen, c, x + pad, cy, w - 2 * pad, ch)
			cy += ch + _GAP
		return
	if k == 'label':
		screen.setLabel(name, 'Background', u'<font=2>' + n.text + u'</font>', 1 << 0, x, y + 4, 0, font, general, -1, -1)
	elif k in ('checkbox', 'radio'):
		# (the theme's standard check box, a cross when on; its words in the normal font, size 3)
		screen.addCheckBoxGFC(name, '', '', x, y + 2, 22, 22, general, -1, -1, '')
		screen.setStyle(name, 'GFC_Control_StandardCheckBox_Style')
		w_ = screen._s.get(name)
		if w_ is not None:
			w_.state = bool(n.value)
		screen.setText(name + 'L', 'Background', u'<font=3>' + n.text + u'</font>', 1 << 0, x + 28, y + 3, 0, font, general, -1, -1)
		if n.tip:
			w_ = screen._s.get(name)
			if w_ is not None:
				w_.help = n.tip
	elif k == 'button':
		screen.setButtonGFC(name, n.text, '', x, y, min(w, _buttonWidth(n)), 28, general, -1, -1, _cpe.ButtonStyles.BUTTON_STYLE_STANDARD)
	elif k == 'edit':
		screen.addEditBoxGFC(name, x, y, min(w, 260), 24, general, -1, -1, font)
		screen.setEditBoxString(name, n.text)
	elif k == 'dropdown':
		dw = min(w, 260)
		if 'LAYOUT_RIGHT' in n.flags:
			x += w - dw
		screen.addDropDownBoxGFC(name, x, y, dw, general, -1, -1, font)
		for i, item in enumerate(n.items):
			screen.addPullDownString(name, item, i, i, i == int(n.value))
	elif k in ('hslider', 'vslider'):
		# (its stops, each a little button: the slider set to the one clicked)
		stops = n.maximum - n.minimum + 1
		for s in range(stops):
			value = n.minimum + s
			if k == 'hslider':
				size = max(3, min(10, (w - 4) / max(1, stops) - 1))
				bx, by, bw, bh = x + s * (size + 1), y + 2, size, 14
				on = value <= int(n.value)
			else:
				bx, by, bw, bh = x + 8, y + 2 + s * 4, 40, 3
				on = value >= int(n.value)
			bname = 'OptSlider%d' % (n.id * 1000 + s)
			screen.addCheckBoxGFC(bname, '', '', bx, by, bw, bh, general, -1, -1, '')
			b = screen._s.get(bname)
			if b is not None:
				b.state = on
	elif k == 'hsep':
		screen.addPanel(name, u'', u'', True, False, x, y + 4, w, 2, _cpe.PanelStyles.PANEL_STYLE_MAIN)


def resized():
	"""Another size: the window laid out again for it, as it would not be otherwise."""
	if _state['ctrl'] is not None:
		_schedule()


def relayout():
	"""(before the screens are drawn: the tab control laid out again if it changed)"""
	if not _state['dirty']:
		return
	_state['dirty'] = False
	ctrl = _state['ctrl']
	oc4screens.reset(OPTIONS)
	if ctrl is None or not ctrl._shown or not ctrl._tabs:
		oc4screens.hide(OPTIONS)
		return
	screen = _screen()
	RW, RH = screen.getXResolution(), screen.getYResolution()
	screen.setDimensions(0, 0, RW, RH)
	screen.showScreen(_cpe.PopupStates.POPUPSTATE_IMMEDIATE, False)
	screen.setCloseOnEscape(True)
	# (the size the script asked for, setSize, kept on the display)
	w, h = min(ctrl._size[0], RW), min(ctrl._size[1], RH)
	x0, y0 = (RW - w) / 2, max(0, (RH - h) / 2)
	# the theme's standard window: its inside and its frame under its title bar, the title at the left
	for name, top, height, style in (('OptBack', _TITLE_H, h - _TITLE_H, _WINDOW_INNER), ('OptFrame', _TITLE_H, h - _TITLE_H, _WINDOW_FRAME),
			('OptTitleBar', 0, _TITLE_H, _WINDOW_TITLE)):
		screen.addPanel(name, u'', u'', True, False, x0, y0 + top, w, height, _cpe.PanelStyles.PANEL_STYLE_MAIN)
		screen.setStyle(name, style)
	screen.setLabel('OptTitle', 'Background', u'<font=3b>' + _DARK + ctrl._title + u'</color></font>', 1 << 0, x0 + 12, y0 + 3, -0.3,
		_cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	# the tabs, each as wide as its word, the tab baseline under them (in as many rows as they need:
	# BUG's 14 do not fit one)
	y = _tabRows(screen, ctrl, x0 + 15, y0 + _TITLE_H + 8, w - 30)
	form = ctrl._tabs[min(ctrl._tab, len(ctrl._tabs) - 1)][0]
	_place(screen, form, x0 + 16, y + 8, w - 32, h - (y + 8 - y0) - 16)


# The window, as the theme's standard one (the original's options screen is the tab control's
# own window): its inside, its frame, its title bar; the tabs' skins and their baseline.
_WINDOW_INNER = '@GFC_Control_DefaultWindow_Style|GFC_CtrlTheme_Bitmap_Control_Window_Skin_Inner_Default'
_WINDOW_FRAME = '@SF_CtrlTheme_Civ4_Control_Window_Standard_InFrameBorder_Normal_Style|GFC_CtrlTheme_Bitmap_Control_Border_Skin_Full_Default'
_WINDOW_TITLE = '@|SF_CtrlTheme_Civ4_Control_Window_Skin_Standard_TitleBar_Full_Default'
_TAB_STYLE = '@GFC_CtrlTheme_Bitmap_Control_Tab_SkinStyle_Top_Begin_BaseLevel_Single|GFC_CtrlTheme_Bitmap_Control_Tab_Skin_'
_TITLE_H = 26
_TAB_HEIGHT = 28
_DARK = u'<color=40,28,16>'  # (the title's and the tabs' words: the theme's dark brown)


def _tabWidth(label):
	try:
		return oc4screens._textWidth(u'<font=3>' + label + u'</font>', _cpe.FontTypes.GAME_FONT) + 24
	except Exception:
		return 9 * len(label) + 24


def _tabRows(screen, ctrl, x, y, width):
	"""Lays the tabs out, each as wide as its word, in rows; returns where the row under the last
	one would start (under the baseline)."""
	rows, row, used = [], [], 0
	for i, (form, label) in enumerate(ctrl._tabs):
		tw = _tabWidth(label)
		if row and used + tw > width:
			rows.append(row)
			row, used = [], 0
		row.append((i, label, tw))
		used += tw + 1
	if row:
		rows.append(row)
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	for r in rows:
		cx = x
		for i, label, tw in r:
			back = 'OptTabBack%d' % i
			screen.addPanel(back, u'', u'', True, False, cx, y, tw, _TAB_HEIGHT, _cpe.PanelStyles.PANEL_STYLE_MAIN)
			screen.setStyle(back, _TAB_STYLE + ('Full_Select' if i == ctrl._tab else 'Full_Default'))
			screen.setLabel('OptTabText%d' % i, 'Background', u'<font=3>' + _DARK + label + u'</color></font>', 1 << 2, cx + tw / 2, y + 6, -0.3,
				_cpe.FontTypes.GAME_FONT, general, -1, -1)
			# (the click: over the whole tab, unseen)
			screen.setImageButton('OptTab%d' % i, '', cx, y, tw, _TAB_HEIGHT, general, -1, -1)
			cx += tw + 1
		y += _TAB_HEIGHT
	screen.addPanel('OptBaseline', u'', u'', True, False, x - 7, y - 1, width + 14, 6, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setStyle('OptBaseline', _TAB_STYLE + 'Baseline_Default')
	return y + 4


def handleInput(args):
	notify, data, ident, function = args[0], args[1], args[3], args[5]
	ctrl = _state['ctrl']
	if ctrl is None:
		return 0
	if function == 'OptTab' and notify == 0:
		ctrl._tab = ident
		_schedule()
		return 1
	if function == 'OptSlider' and notify == 0:
		n = ctrl._nodes.get(ident / 1000)
		if n is not None:
			n.value = n.minimum + ident % 1000
			_call(n, (int(n.value), n.callback[2] if n.callback else n.name))
			_schedule()
		return 1
	if function != 'OptW':
		return 0
	n = ctrl._nodes.get(ident)
	if n is None:
		return 0
	if n.kind in ('checkbox', 'radio') and notify == 0:
		w = _screen()._s.get('OptW%d' % n.id)
		n.value = bool(w.state) if w is not None else not n.value
		if n.kind == 'radio':
			n.value = True
		_call(n, (n.value, n.callback[2] if n.callback else n.name))
		_schedule()
	elif n.kind == 'button' and notify == 0:
		_call(n, n.callback[2] if n.callback else n.name)
		_schedule()
	elif n.kind == 'dropdown' and notify == 11:
		n.value = int(data)
		_call(n, (int(data), n.callback[2] if n.callback else n.name))
		_schedule()
	return 1


def _call(n, args):
	if not n.callback:
		return
	module, function = n.callback[0], n.callback[1]
	try:
		m = __import__(module)
		getattr(m, function)(args)
	except Exception:
		import traceback
		traceback.print_exc()
	if function == 'handleLanguagesDropdownBoxInput':
		# (kept for the next start; the main menu starts again in it)
		_profile['language'] = int(args[0])
		_save()
		try:
			import oc4menu
			oc4menu.languageChosen()
		except Exception:
			pass


# ---------------------------------------------------------------- in place

# (the engine's alarm clock, as the options screen sets it: off)
_alarm = {'on': False, 'hour': 0, 'min': 0}
_cpe.isAlarmOn = lambda: _alarm['on']
_cpe.getAlarmHour = lambda: _alarm['hour']
_cpe.getAlarmMin = lambda: _alarm['min']
_cpe.getAlarmHourLeft = lambda: _alarm['hour']
_cpe.getAlarmMinLeft = lambda: _alarm['min']
def _toggleAlarm(bOn, iHour=0, iMin=0):
	_alarm['on'], _alarm['hour'], _alarm['min'] = bool(bOn), int(iHour), int(iMin)
_cpe.toggleAlarm = _toggleAlarm
_cpe.CyGTabCtrl = CyGTabCtrl
_cpe.CyUserProfile = _UserProfile
oc4screens.beforeDisplay.append(relayout)
_load()
_applyVolumes()
_applyGraphics()
_applyLanguage()

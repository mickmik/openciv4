## openciv4: a temporary main menu.
##
## The original's main menu is the engine's own (Civ4BeyondSword.exe draws it; the scripts have
## no part in it), so this one stands in for it until it is made: a new game (the leader, the
## map script, the world, the difficulty and the speed from the XML), a saved game, or the way
## out. It is a screen like the game's (oc4screens' widgets), drawn before any game exists;
## the host reads what was chosen with takeChoice().

import os
import struct
import time
import CvPythonExtensions as _cpe
import oc4screens

MENU = 31000 # its python file id (none of the game's screens has it)

_state = {
	'page': 'main',
	'title': u'',
	'maps': [],    # map script module names
	'folders': [], # (folder, label): where saves are looked for
	'saves': [],   # (path, name, label, modified) of the load page, newest first
	'mods': [],    # the other mods, played here or in the Mods folder: (folder as saves name it, 'Mods\Name\'
	               # ('': the game without one), why it cannot be played here or '')
	'modRow': 0,   # the one chosen on its page
	'choice': None,
	'up': False,   # the menu is up (show to close)
	'message': u'', # why the last choice could not be played (shown on the page it came from)
	'picked': {},  # the new game page's choices, kept across pages: dropdown name -> index
	'custom': None, # the custom game page's choices (see _customDefaults)
	'lists': {},   # the civilizations' and leaders' lists, made once a menu (key -> list)
	'lobby': None, # the waiting room before a new game (setLobby), none outside it
	'lobbyMine': None, # this player's choice there (leader, civilization, team, handicap, ready), kept across redraws
	'lobbyPick': None, # the same, for the program to take (takeLobbyPick)
	'lobbySaid': None, # a line said there, for the program to take (takeLobbySaid)
	'lobbyTyped': u'', # the line being typed there, kept across redraws (and whether it has the keys)
	'lobbyTyping': False,
	'lobbyLaunch': False, # the host's Launch clicked, for the program (takeLobbyLaunch)
}

_DROPDOWNS = ('MenuLeader', 'MenuMap', 'MenuSize', 'MenuClimate', 'MenuSea', 'MenuEra', 'MenuSpeed', 'MenuHandicap')


def _gc():
	return _cpe.CyGlobalContext()


def _maxCivPlayers(gc):
	# The players a game may have besides the barbarians: getMAX_CIV_PLAYERS, or
	# getMAX_PC_PLAYERS in a mod that renamed it (Caveman2Cosmos)
	get = getattr(gc, 'getMAX_CIV_PLAYERS', None) or getattr(gc, 'getMAX_PC_PLAYERS')
	return get()


def _t(key, fallback):
	text = _cpe.CyTranslator().getText(key, ())
	return text if text and text != key else fallback


def _own(english, french):
	"""openciv4's own words, which the game's texts do not have: in French when the game is."""
	try:
		import oc4options
		return french if oc4options._language() == 1 else english
	except Exception:
		return english


def _u(s):
	if isinstance(s, unicode):
		return s
	try:
		return s.decode('utf-8')
	except UnicodeDecodeError:
		return s.decode('mbcs')


def _screen():
	return oc4screens.CyGInterfaceScreen('OpenCiv4MainMenu', MENU)


def show(title, maps, folders, message='', page='', mods=(), game=''):
	"""The menu up, on its first page: maps are the map scripts' module names, folders
	(folder, label) pairs where saved games are; with a message (a choice that could not be
	played) on the page given ('new', 'custom', 'load' or 'multi'; else the load page), saying it.
	The page 'wait' is a multiplayer game's waiting room (setWaiting). game is the mod played, as
	saved games name it ("Mods\\Name\\"; nothing: the game without a mod): the saved games listed
	are its own."""
	_state['title'] = _u(title)
	_state['game'] = game
	if maps or page != 'wait': # (the waiting room keeps the menu's: the host changes the game there)
		_state['maps'] = sorted([_u(m) for m in maps], key=lambda m: m.lower())
	_state['folders'] = [(_u(f), _u(l)) for f, l in folders]
	_state['mods'] = [(_u(f), _u(w)) for f, w in mods]
	_state['modRow'] = 0
	_state['choice'] = None
	_state['lists'] = {}
	_state['message'] = _u(message)
	_state['page'] = page if page in ('new', 'custom', 'load', 'multi', 'wait') else 'load' if message else 'main'
	_state['up'] = True
	_draw()


def relayout():
	_draw()


def languageChosen():
	"""The options' language changed while the menu is up: the program starts again in it (the
	texts are read once, at the start)."""
	if _state['up']:
		_state['choice'] = ('restart',)


def close():
	_state['up'] = False
	oc4screens.reset(MENU)
	oc4screens._screens.pop(MENU, None)
	oc4screens._changed()


def takeChoice():
	"""None while the player chooses; then ('new', {settings}), ('load', utf-8 path, humans to host for or 0),
	('join', address), ('mod', its folder) or ('exit',).
	A new game's settings may also hold 'players' (a count), 'options' ({'GAMEOPTION_...': on}),
	'victories' (['VICTORY_...'], those on), 'mapOptions' ({option: value}), 'slots'
	({slot: {'status': 'human'|'ai'|'closed', 'civ', 'leader', 'team'}}) and 'advancedStartPoints';
	left out, the usual."""
	c = _state['choice']
	_state['choice'] = None
	return c


def escape():
	if _state.get('roomEdit') and _state['page'] == 'custom':
		_roomEditCancel()
		return True
	if _state['page'] == 'wait':
		# (the waiting room's way out is its Cancel)
		_state['choice'] = ('exit',)
		return True
	if _state['page'] != 'main':
		_keepPicks()
		_keepCustom()
		_state['message'] = u''
		_state['page'] = 'main'
		_draw()
	return True


# ---------------------------------------------------------------- pages

def _draw():
	screen = _screen()
	# (the room's line being typed stays as it is, and keeps the keys)
	if screen._s.get('MenuLobbyChat') is not None:
		_state['lobbyTyped'] = _u(screen.getEditBoxString('MenuLobbyChat'))
		_state['lobbyTyping'] = bool(oc4screens.editFocused())
	oc4screens.reset(MENU)
	W, H = screen.getXResolution(), screen.getYResolution()
	screen.setDimensions(0, 0, W, H)
	screen.showScreen(_cpe.PopupStates.POPUPSTATE_IMMEDIATE, False)
	screen.setCloseOnEscape(False)
	art = _background()
	if art:
		# (the loading screen's picture, 4:3, over the whole window)
		scale = max(W / 1024.0, H / 768.0)
		w, h = int(1024 * scale), int(768 * scale)
		screen.addDDSGFC('MenuBackground', art, (W - w) / 2, (H - h) / 2, w, h, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addPanel('MenuTitleBar', u'', u'', True, False, 0, 0, W, 56, _cpe.PanelStyles.PANEL_STYLE_TOPBAR)
	screen.setLabel('MenuTitle', 'Background', u'<font=4b>' + _state['title'] + u'</font>', 1 << 2, W / 2, 14, 0,
		_cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.setLabel('MenuVersion', 'Background', u'<font=1>openciv4 - temporary menu</font>', 1 << 1, W - 12, H - 24, 0,
		_cpe.FontTypes.SMALL_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	{'main': _mainPage, 'new': _newPage, 'custom': _customPage, 'load': _loadPage, 'multi': _multiPage, 'mods': _modsPage,
		'wait': _waitPage}[_state['page']](screen, W, H)


def _background():
	afm = _cpe.CyArtFileMgr()
	for tag in ('MAINMENU_LOAD_BTS', 'MAINMENU_LOAD'):
		try:
			info = afm.getInterfaceArtInfo(tag)
			if info and info.getPath():
				return info.getPath()
		except Exception:
			pass
	return ''


def _button(screen, name, text, x, y, w, h=40):
	screen.setButtonGFC(name, u'<font=3>' + text + u'</font>', '', x, y, w, h, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1,
		_cpe.ButtonStyles.BUTTON_STYLE_STANDARD)


def _mainPage(screen, W, H):
	w, h = 360, 458
	x, y = (W - w) / 2, (H - 406) / 2 # (its top below the title, where it was with a button less)
	_state['host'] = 0
	screen.addPanel('MenuMainPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('MenuMainHeader', 'Background', u'<font=3b>' + _t('TXT_KEY_MAIN_MENU_SINGLE_PLAYER', u'Single Player') + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	_button(screen, 'MenuNew', _t('TXT_KEY_MAIN_MENU_PLAY_NOW', u'Play Now!'), x + 30, y + 60, w - 60)
	_button(screen, 'MenuCustom', _t('TXT_KEY_MAIN_MENU_CUSTOM_GAME', u'Custom Game'), x + 30, y + 112, w - 60)
	_button(screen, 'MenuLoad', _t('TXT_KEY_MAIN_MENU_LOAD_GAME', u'Load Game'), x + 30, y + 164, w - 60)
	_button(screen, 'MenuMulti', _t('TXT_KEY_MAIN_MENU_MULTIPLAYER', u'Multiplayer'), x + 30, y + 216, w - 60)
	_button(screen, 'MenuMods', _t('TXT_KEY_MAIN_MENU_LOAD_MOD', u'Load a Mod'), x + 30, y + 268, w - 60)
	_button(screen, 'MenuOptions', _t('TXT_KEY_MAIN_MENU_OPTIONS', u'Options'), x + 30, y + 320, w - 60)
	_button(screen, 'MenuExit', _t('TXT_KEY_MAIN_MENU_EXIT_GAME', u'Exit Game'), x + 30, y + 388, w - 60)


def _modName(folder):
	name = _u(folder).strip('\\/')
	return name.split('\\')[-1] if name else u'Beyond the Sword (no mod)'


def _modsPage(screen, W, H):
	"""The other mods, as the original's menu lists them (the folders of Beyond the Sword's Mods)
	and those played here: the program starts again in the one chosen. One it cannot play greyed,
	saying why."""
	w, h = 640, 460
	x, y = (W - w) / 2, (H - h) / 2
	screen.addPanel('MenuModsPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('MenuModsHeader', 'Background', u'<font=3b>' + _t('TXT_KEY_MAIN_MENU_LOAD_MOD', u'Load a Mod') + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addTableControlGFC('MenuModList', 1, x + 24, y + 56, w - 48, h - 170, False, True, 24, 24, _cpe.TableStyles.TABLE_STYLE_STANDARD)
	screen.setTableColumnHeader('MenuModList', 0, u'', w - 48)
	for folder, whyNot in _state['mods']:
		row = screen.appendTableRow('MenuModList')
		name = whyNot and u'<color=150,150,150>' + _modName(folder) + u' (not on Linux yet)</color>' or _modName(folder)
		screen.setTableText('MenuModList', 0, row, name, '', _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, 1 << 0)
	if _state['mods']:
		screen.selectRow('MenuModList', min(_state['modRow'], len(_state['mods']) - 1), True)
	else:
		screen.setLabel('MenuModsNone', 'Background', u'<font=2>No mod in the Mods folder of Beyond the Sword.</font>',
			1 << 2, W / 2, y + 120, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	if _state['message']:
		screen.setLabel('MenuModsMessage', 'Background', u'<color=255,96,96>' + _state['message'] + u'</color>', 1 << 2, W / 2, y + h - 104, 0,
			_cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	_button(screen, 'MenuModGo', _t('TXT_KEY_MAIN_MENU_LOAD_MOD', u'Load a Mod'), x + w - 230, y + h - 64, 200)
	_button(screen, 'MenuBack', _t('TXT_KEY_MAIN_MENU_GO_BACK', u'Go Back'), x + 30, y + h - 64, 200)


def _multiFile():
	try:
		import oc4host
		path = oc4host.profile_path()
	except Exception:
		return ''
	return os.path.join(os.path.dirname(path), 'multiplayer.json') if path else ''


def _lastAddress():
	"""The address last joined (multiplayer.json beside openciv4's profile), u'' before any."""
	try:
		import json
		f = open(_multiFile(), 'rb')
		try:
			return _u(json.loads(f.read()).get('address', u''))
		finally:
			f.close()
	except Exception:
		return u''


def _keepAddress(address):
	try:
		import json
		f = open(_multiFile(), 'wb')
		try:
			f.write(json.dumps({'address': address}))
		finally:
			f.close()
	except Exception:
		pass


def _takePassword(screen):
	"""The password typed on the multiplayer page: the game's from now on (hosted or joined)."""
	_state['password'] = _u(screen.getEditBoxString('MenuPassword')).strip()
	try:
		import oc4host
		oc4host.mp_password(_state['password'].encode('utf-8'))
	except Exception:
		pass


def _multiPage(screen, W, H):
	"""Multiplayer: host a new game or a saved one for a number of humans (the others join it,
	port 2056; the host is told the address to give them), or join one at an address: the one
	last joined, until another is typed or pasted."""
	w, h = 560, 470
	x, y = (W - w) / 2, (H - h) / 2
	screen.addPanel('MenuMultiPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('MenuMultiHeader', 'Background', u'<font=3b>' + _t('TXT_KEY_MAIN_MENU_MULTIPLAYER', u'Multiplayer') + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.setLabel('MenuHumansLabel', 'Background', u'<font=2>' + _own(u'Human players', u'Joueurs humains') + u'</font>', 1 << 0, x + 30, y + 68, 0,
		_cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addDropDownBoxGFC('MenuHumans', x + w - 190, y + 64, 160, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
	for n in range(2, 9):
		screen.addPullDownString('MenuHumans', u'%d' % n, n - 2, n, n == _state.get('humans', 2))
	_button(screen, 'MenuHostNew', _own(u'Host a new game', u'H\xe9berger une nouvelle partie'), x + 30, y + 110, w - 60)
	_button(screen, 'MenuHostLoad', _own(u'Host a saved game', u'H\xe9berger une partie sauvegard\xe9e'), x + 30, y + 162, w - 60)
	screen.setLabel('MenuAddressLabel', 'Background', u'<font=2>' + _own(u'Join the game at', u"Rejoindre la partie \xe0 l'adresse") + u'</font>', 1 << 0,
		x + 30, y + 232, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addEditBoxGFC('MenuAddress', x + w - 290, y + 226, 260, 30, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
	if 'address' not in _state:
		_state['address'] = _lastAddress()
	screen.setEditBoxString('MenuAddress', _state['address'])
	screen.setLabel('MenuAddressHint', 'Background', u'<font=1>' + _own(u'Click in the box: Ctrl+V pastes the address the host gave you.',
		u"Clique dans la case : Ctrl+V colle l'adresse re\xe7ue de celui qui h\xe9berge.") + u'</font>', 1 << 0,
		x + 30, y + 270, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	# The game's password, as the original's: the host's protects its game, a player types it to join.
	screen.setLabel('MenuPasswordLabel', 'Background', u'<font=2>' + _t('TXT_KEY_MAIN_MENU_PASSWORD', u'Password').strip() + u'</font>', 1 << 0,
		x + 30, y + 306, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addEditBoxGFC('MenuPassword', x + w - 290, y + 300, 260, 30, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
	screen.setEditBoxMaxCharCount('MenuPassword', 40, 40)
	if 'password' not in _state:
		try:
			import oc4host
			_state['password'] = _u(oc4host.mp_password_now())
		except Exception:
			_state['password'] = u''
	screen.setEditBoxString('MenuPassword', _state['password'])
	screen.setLabel('MenuPasswordHint', 'Background', u'<font=1>' + _own(u'If you like: the host chooses it, the others type it to join.',
		u"Facultatif : l'h\xf4te le choisit, les autres le tapent pour entrer.") + u'</font>', 1 << 0,
		x + 30, y + 340, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	# (why the game could not be joined, a line or two)
	for i, line in enumerate(_state['message'].split(u'\n')[:2] if _state['message'] else []):
		screen.setLabel('MenuMultiMessage%d' % i, 'Background', u'<font=2><color=255,96,96>' + line + u'</color></font>', 1 << 2, W / 2,
			y + 366 + 20 * i, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	_button(screen, 'MenuJoin', _own(u'Join', u'Rejoindre'), x + w - 230, y + h - 64, 200)
	_button(screen, 'MenuBack', _t('TXT_KEY_MAIN_MENU_GO_BACK', u'Go Back'), x + 30, y + h - 64, 200)


# A multiplayer game's waiting room, while the players gather: the host's, with the address to
# give the others and how many are here, or a joining player's, while it reaches the host and
# until the host has everyone. The host (the program) says what it shows: setWaiting.

def setWaiting(role, headline, lines, address, here, players):
	if _u(role) == u'join' and address:
		# (the address joined: the multiplayer page's again, should the join fail)
		if _state.get('address') != _u(address):
			_state['address'] = _u(address)
			_keepAddress(_state['address'])
		address = u''
	room = {'role': _u(role), 'headline': _u(headline), 'lines': [_u(l) for l in lines], 'address': _u(address), 'here': int(here),
		'players': int(players)}
	was = _state.get('room') or {}
	room['copied'] = was.get('copied', False) and was.get('address') == room['address']
	if room != was:
		_state['room'] = room
		if _state['up'] and _state['page'] == 'wait':
			_draw()


# Its room before a new game, as the original's staging room: the game in a line, who is there
# and what each chose (leader, team, difficulty, ready), the room's chat, this player's own
# choices, and the host's Launch once everyone is there and ready (the program reads them:
# takeLobbyPick, takeLobbySaid, takeLobbyLaunch).

def setLobby(seats, mine, launchable, summary=u'', chat=(), players=0, edits=0):
	rows = [(int(s), bool(h), _u(l), _u(c), int(t), _u(hc), bool(r)) for s, h, l, c, t, hc, r in seats]
	lines = []
	for line in chat:
		seat, sep, text = _u(line).partition(u'\x1f')
		try:
			lines.append((int(seat), text))
		except ValueError:
			pass
	lobby = {'seats': rows, 'mine': int(mine), 'launchable': bool(launchable), 'summary': _u(summary), 'chat': lines,
		'players': max(int(players), len(rows)), 'edits': int(edits)}
	if not lobby['seats']:
		lobby = None
	was = _state.get('lobby')
	if lobby and was and lobby['edits'] > was.get('edits', 0) and lobby['mine'] != 0 and _state.get('lobbyMine'):
		# (the host changed the game: this player chooses again whether it is ready, as in the original)
		_state['lobby'] = lobby
		_lobbyChose(ready=False)
		_state['lobby'] = was
	if lobby != _state.get('lobby'):
		_state['lobby'] = lobby
		if not lobby:
			_state['lobbyMine'] = None
		if _state['up'] and _state['page'] == 'wait':
			_draw()


def takeLobbyPick():
	pick = _state.get('lobbyPick')
	_state['lobbyPick'] = None
	return pick


def takeLobbySaid():
	said = _state.get('lobbySaid')
	_state['lobbySaid'] = None
	return said


def setTakeover(seats):
	"""A game under way, Take over AI: the AI's seats this player may take, (seat, leader and civilization)."""
	seats = [(int(seat), _u(text)) for seat, text in seats]
	if seats != _state.get('takeover', []):
		_state['takeover'] = seats
		if _state['up'] and _state['page'] == 'wait':
			_draw()


def takeTakeover():
	seat = _state.get('takeoverChosen')
	_state['takeoverChosen'] = None
	return seat


def takeLobbySettings():
	settings = _state.get('lobbySettings')
	_state['lobbySettings'] = None
	return settings


def lobbySettingsRefused(why):
	"""The game the host changed in the room cannot start so: its page again, saying why."""
	_state['roomEdit'] = True
	_state['message'] = _u(why)
	_state['page'] = 'custom'
	if _state['up']:
		_draw()


def _roomEditCancel():
	"""Back to the room without the changes."""
	import copy
	if _state.get('roomCustom') is not None:
		_state['custom'] = copy.deepcopy(_state['roomCustom'])
	_state['roomEdit'] = False
	_state['message'] = u''
	_state['page'] = 'wait'
	_draw()


def takeLobbyKick():
	kick = _state.get('lobbyKick')
	_state['lobbyKick'] = None
	return kick


def takeLobbyLaunch():
	launch = _state.get('lobbyLaunch', False)
	_state['lobbyLaunch'] = False
	return launch


def _leaderText(leader, civ):
	"""A choice in the room, as the new game page lists it: 'Leader (Civilization)', or Random."""
	gc = _gc()
	l, c = gc.getInfoTypeForString(_u(leader).encode('utf-8')), gc.getInfoTypeForString(_u(civ).encode('utf-8'))
	if l < 0 or c < 0:
		return _t('TXT_KEY_MAIN_MENU_RANDOM', u'Random')
	return u'%s (%s)' % (gc.getLeaderHeadInfo(l).getDescription(), gc.getCivilizationInfo(c).getShortDescription(0))


def _teamText(team):
	return _own(u'Team %d', u'\xc9quipe %d') % (team + 1)


def _standardHandicap():
	gc = _gc()
	i = gc.getDefineINT('STANDARD_HANDICAP')
	return gc.getHandicapInfo(i).getType() if 0 <= i < gc.getNumHandicapInfos() else u''


def _handicapText(handicap):
	gc = _gc()
	i = gc.getInfoTypeForString(_u(handicap or _standardHandicap()).encode('utf-8'))
	return gc.getHandicapInfo(i).getDescription() if i >= 0 else u''


def _lobbyMine(lobby):
	"""This player's choice: as it last chose, else as the room has it."""
	if _state.get('lobbyMine'):
		return _state['lobbyMine']
	for seat, here, leader, civ, team, handicap, ready in lobby['seats']:
		if seat == lobby['mine']:
			return {'leader': leader, 'civ': civ, 'team': team, 'handicap': handicap or _standardHandicap(), 'ready': ready or seat == 0}
	return {'leader': u'', 'civ': u'', 'team': -1, 'handicap': _standardHandicap(), 'ready': False}


def _lobbyChose(**changed):
	"""This player chose something in the room: kept, and for the program to send."""
	mine = dict(_lobbyMine(_state['lobby']))
	mine.update(changed)
	_state['lobbyMine'] = mine
	_state['lobbyPick'] = (str(mine['leader']), str(mine['civ']), int(mine['team']), str(mine['handicap']), bool(mine['ready']))


def _lobbyColumns(x, w):
	"""Where the room's columns begin, and how wide they are: player, leader, team, difficulty, ready."""
	widths = [190, int(w * 0.36), 130, 160, 0]
	widths[4] = w - 40 - sum(widths[:4]) - 4 * 10
	cols = [x + 20]
	for wd in widths[:-1]:
		cols.append(cols[-1] + wd + 10)
	return cols, widths


def _lobbyRows(screen, lobby, x, at, w):
	"""The room's seats from `at`: this player's with its lists, the others' as chosen."""
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	gc = _gc()
	cols, widths = _lobbyColumns(x, w)
	grey = lambda text: u'<color=150,150,150>%s</color>' % text
	if lobby['summary']:
		_label(screen, 'MenuLobbySummary', u'<color=255,230,140>' + lobby['summary'] + u'</color>', x + w / 2, at, 2, 1 << 2)
		at += 32
	for k, title in enumerate((_own(u'Player', u'Joueur'), _own(u'Leader', u'Dirigeant'), _own(u'Team', u'\xc9quipe'),
			_own(u'Difficulty', u'Difficult\xe9'), _t('TXT_KEY_MAIN_MENU_READY', u'Ready'))):
		_label(screen, 'MenuLobbyHead%d' % k, grey(title), cols[k] + 4, at, 2)
	at += 28
	leaders = _leaders()
	teams = range(lobby['players'])
	handicaps = range(gc.getNumHandicapInfos())
	for k, (seat, here, leader, civ, team, handicap, ready) in enumerate(lobby['seats']):
		screen.addPanel('MenuLobbyRow%d' % k, u'', u'', True, False, x + 12, at - 2, w - 24, 36, _cpe.PanelStyles.PANEL_STYLE_IN)
		who = _own(u'Player %d', u'Joueur %d') % (seat + 1)
		if seat == 0:
			who += _own(u' (host)', u' (h\xf4te)')
		if seat == lobby['mine']:
			who = u'<color=255,230,140>' + who + _own(u': you', u' : toi') + u'</color>'
		_label(screen, 'MenuLobbySeat%d' % k, who, cols[0] + 4, at + 6, 2)
		if lobby['mine'] == 0 and seat != 0 and here:
			# (the host sends a player away, as in the original's staging room)
			screen.setButtonGFC('MenuLobbyKick%d' % seat, u'<font=2>' + _t('TXT_KEY_PITBOSS_KICK', u'Kick') + u'</font>', '', cols[0] + 96,
				at + 3, widths[0] - 100, 28, general, -1, -1, _cpe.ButtonStyles.BUTTON_STYLE_STANDARD)
		if seat == lobby['mine']:
			mine = _lobbyMine(lobby)
			screen.addDropDownBoxGFC('MenuWaitLeader', cols[1], at + 2, widths[1], general, -1, -1, _cpe.FontTypes.GAME_FONT)
			screen.addPullDownString('MenuWaitLeader', _t('TXT_KEY_MAIN_MENU_RANDOM', u'Random'), 0, -1, not mine['leader'])
			for i, (n, c, l, ci) in enumerate(leaders):
				chosen = gc.getLeaderHeadInfo(l).getType() == mine['leader'] and gc.getCivilizationInfo(ci).getType() == mine['civ']
				screen.addPullDownString('MenuWaitLeader', u'%s (%s)' % (n, c), i + 1, i, chosen)
			screen.addDropDownBoxGFC('MenuWaitTeam', cols[2], at + 2, widths[2], general, -1, -1, _cpe.FontTypes.GAME_FONT)
			myTeam = mine['team'] if 0 <= mine['team'] < len(teams) else seat
			for t in teams:
				screen.addPullDownString('MenuWaitTeam', _teamText(t), t, t, t == myTeam)
			screen.addDropDownBoxGFC('MenuWaitHandicap', cols[3], at + 2, widths[3], general, -1, -1, _cpe.FontTypes.GAME_FONT)
			for i in handicaps:
				info = gc.getHandicapInfo(i)
				screen.addPullDownString('MenuWaitHandicap', info.getDescription(), i, i, info.getType() == (mine['handicap'] or _standardHandicap()))
			if seat == 0:
				_label(screen, 'MenuLobbyReady%d' % k, grey(_own(u'(the host)', u"(l'h\xf4te)")), cols[4] + 4, at + 6, 2)
			else:
				_checkBox(screen, 'MenuWaitReady', mine['ready'], cols[4] + 4, at + 6, 22)
				_label(screen, 'MenuWaitReadyLabel', _t('TXT_KEY_MAIN_MENU_READY', u'Ready'), cols[4] + 34, at + 6, 2)
		elif not here:
			_label(screen, 'MenuLobbyPick%d' % k, grey(_own(u'not here yet', u'pas encore l\xe0')), cols[1] + 4, at + 6, 2)
		else:
			_label(screen, 'MenuLobbyPick%d' % k, _leaderText(leader, civ), cols[1] + 4, at + 6, 2)
			_label(screen, 'MenuLobbyTeam%d' % k, _teamText(team if 0 <= team < len(teams) else seat), cols[2] + 4, at + 6, 2)
			_label(screen, 'MenuLobbyHandicap%d' % k, _handicapText(handicap), cols[3] + 4, at + 6, 2)
			done = ready or seat == 0
			_label(screen, 'MenuLobbyReady%d' % k, done and u'<color=120,230,120>' + _t('TXT_KEY_MAIN_MENU_READY', u'Ready') + u'</color>' or
				grey(_own(u'not ready', u'pas pr\xeat')), cols[4] + 4, at + 6, 2)
		at += 40
	return at


_LOBBY_CHAT_LINES = 6


def _lobbyChat(screen, lobby, x, at, w):
	"""The room's chat from `at`: its last lines, then the line to say and Send."""
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	_label(screen, 'MenuLobbyChatTitle', u'<color=255,230,140>' + _t('TXT_KEY_MAIN_MENU_LOBBY_NAME', u'Lobby Chat') + u'</color>', x + 20, at, 2)
	at += 26
	h = 22 * _LOBBY_CHAT_LINES + 10
	screen.addPanel('MenuLobbyChatPanel', u'', u'', True, False, x + 12, at, w - 24, h, _cpe.PanelStyles.PANEL_STYLE_IN)
	for i, (seat, text) in enumerate(lobby['chat'][-_LOBBY_CHAT_LINES:]):
		who = _own(u'Player %d', u'Joueur %d') % (seat + 1)
		_label(screen, 'MenuLobbyChatLine%d' % i, u'<color=255,230,140>%s :</color> %s' % (who, text), x + 24, at + 6 + 22 * i, 2)
	at += h + 8
	screen.addEditBoxGFC('MenuLobbyChat', x + 12, at, w - 24 - 130, 30, general, -1, -1, _cpe.FontTypes.GAME_FONT)
	screen.setEditBoxMaxCharCount('MenuLobbyChat', 200, 200)
	oc4screens.onEditEnter(MENU, 'MenuLobbyChat', _lobbySay)
	if _state.get('lobbyTyped'):
		screen.setEditBoxString('MenuLobbyChat', _state['lobbyTyped'])
	if _state.get('lobbyTyping'):
		oc4screens.focusEdit(MENU, 'MenuLobbyChat')
	_button(screen, 'MenuLobbySend', _own(u'Send', u'Envoyer'), x + w - 12 - 120, at, 120, 30)
	return at + 40


def _lobbySay():
	"""The line typed in the room: for the program to send."""
	screen = _screen()
	line = _u(screen.getEditBoxString('MenuLobbyChat')).strip()
	if line:
		_state['lobbySaid'] = line.encode('utf-8')
	screen.setEditBoxString('MenuLobbyChat', u'')
	_state['lobbyTyped'] = u''
	oc4screens.focusEdit(MENU, 'MenuLobbyChat')
	_state['lobbyTyping'] = True


def _waitPage(screen, W, H):
	room = _state.get('room') or {'role': u'host', 'headline': u'', 'lines': [], 'address': u'', 'here': 0, 'players': 0, 'copied': False}
	lobby = _state.get('lobby')
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	w = min(W - 32, 1000) if lobby else 720
	h = 250 + 24 * len(room['lines']) + (110 if room['address'] else 0)
	if lobby:
		h += (32 if lobby['summary'] else 0) + 48 + 40 * len(lobby['seats']) + 26 + 22 * _LOBBY_CHAT_LINES + 10 + 8 + 40 + 20
	takeover = room['role'] == u'join' and _state.get('takeover') or []
	if takeover:
		h += 10 + 46 * ((len(takeover) + 1) / 2)
		w = max(w, 820)
	x, y = (W - w) / 2, max(64, (H - h) / 2)
	screen.addPanel('MenuWaitPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	title = _t('TXT_KEY_STAGING_ROOM_TITLE', u'STAGING ROOM') if lobby else _t('TXT_KEY_MAIN_MENU_MULTIPLAYER', u'Multiplayer')
	screen.setLabel('MenuWaitHeader', 'Background', u'<font=3b>' + title + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, general, -1, -1)
	at = y + 64
	if room['role'] == u'host' and room['players'] > 0:
		screen.setLabel('MenuWaitCount', 'Background', u'<font=3>' + _own(u'Waiting for the other players: %d of %d are here',
			u'En attente des autres joueurs : %d sur %d sont l\xe0') % (room['here'], room['players']) + u'</font>', 1 << 2, W / 2, at, 0,
			_cpe.FontTypes.GAME_FONT, general, -1, -1)
		at += 46
	if room['headline']:
		screen.setLabel('MenuWaitHeadline', 'Background', u'<font=3>' + room['headline'] + u'</font>', 1 << 2, W / 2, at, 0,
			_cpe.FontTypes.GAME_FONT, general, -1, -1)
		at += 38
	if room['address']:
		screen.setLabel('MenuWaitAddress', 'Background', u'<font=4b><color=255,230,140>' + room['address'] + u'</color></font>', 1 << 2, W / 2, at, 0,
			_cpe.FontTypes.TITLE_FONT, general, -1, -1)
		at += 48
		_button(screen, 'MenuWaitCopy', _own(u'Copied!', u'Copi\xe9e !') if room['copied'] else _own(u'Copy the address', u"Copier l'adresse"),
			W / 2 - 150, at, 300)
		at += 62
	for i, line in enumerate(room['lines']):
		screen.setLabel('MenuWaitLine%d' % i, 'Background', u'<font=2>' + line + u'</font>', 1 << 2, W / 2, at, 0, _cpe.FontTypes.GAME_FONT, general, -1, -1)
		at += 24
	# (a game under way: the AI's civilizations this player may take, two by row)
	for i, (seat, text) in enumerate(takeover):
		bw = (w - 80) / 2
		_button(screen, 'MenuTakeover%d' % seat, text, x + 30 + (i % 2) * (bw + 20), at + 10 + 46 * (i / 2), bw)
	if takeover:
		at += 10 + 46 * ((len(takeover) + 1) / 2)
	if lobby:
		at = _lobbyRows(screen, lobby, x, at + 20, w)
		at = _lobbyChat(screen, lobby, x, at + 6, w)
	if lobby and room['role'] == u'host':
		# (Launch once everyone is there and ready; Cancel beside it)
		_button(screen, 'MenuWaitCancel', _own(u'Cancel', u'Annuler'), x + 30, y + h - 62, 200)
		# (the host changes the game here, as in the original's staging room)
		_button(screen, 'MenuWaitEdit', _own(u'Change the game', u'Modifier la partie'), x + 250, y + h - 62, 240)
		if lobby['launchable']:
			_button(screen, 'MenuWaitLaunch', _t('TXT_KEY_MAIN_MENU_LAUNCH', u'Launch!'), x + w - 230, y + h - 62, 200)
		else:
			here = len([1 for s in lobby['seats'] if s[1]]) == len(lobby['seats'])
			hint = here and _t('TXT_KEY_MAIN_MENU_NOT_READY_DESC', u'Cannot launch game until all players are ready.') or \
				_own(u'Launch once everyone is here', u'Lancer quand tout le monde est l\xe0')
			_label(screen, 'MenuWaitLaunchHint', u'<color=150,150,150>' + hint + u'</color>', x + w - 30, y + h - 92, 2, 1 << 1)
	else:
		_button(screen, 'MenuWaitCancel', _own(u'Cancel', u'Annuler'), W / 2 - 100, y + h - 62, 200)


def _leaders():
	"""(leader, civilization) of the playable civilizations, by the leader's name."""
	gc = _gc()
	out = []
	for c in range(gc.getNumCivilizationInfos()):
		civ = gc.getCivilizationInfo(c)
		if not civ.isPlayable():
			continue
		for l in range(gc.getNumLeaderHeadInfos()):
			if civ.isLeaders(l):
				out.append((gc.getLeaderHeadInfo(l).getDescription(), civ.getShortDescription(0), l, c))
	out.sort(key=lambda e: (e[0], e[1]))
	return out


def _infos(count, get, default):
	"""(description, index, is the default) of an info class."""
	return [(get(i).getDescription(), i, i == default) for i in range(count)]


def _define(name, infoType, fallback):
	"""The default of an info class: its STANDARD_ define, else the type so named."""
	gc = _gc()
	i = gc.getDefineINT(name) if name else -1
	if i <= 0 and infoType:
		j = gc.getInfoTypeForString(infoType)
		i = j if j >= 0 else i
	return i if i >= 0 else fallback


def _newPage(screen, W, H):
	gc = _gc()
	w, h = 700, 560
	x, y = (W - w) / 2, (H - h) / 2
	screen.addPanel('MenuNewPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('MenuNewHeader', 'Background', u'<font=3b>' + _t('TXT_KEY_MAIN_MENU_PLAY_NOW', u'Play Now!') + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	maps = _state['maps']
	defaultMap = [m.lower() for m in maps].index('continents') if 'continents' in [m.lower() for m in maps] else 0
	rows = [
		('MenuLeader', _t('TXT_KEY_MAIN_MENU_CHOOSE_CIVILIZATION', u'Choose your Civilization'),
			[(_t('TXT_KEY_MAIN_MENU_RANDOM', u'Random'), -1, True)] +
			[(u'%s (%s)' % (n, c), i, False) for i, (n, c, l, civ) in enumerate(_leaders())]),
		('MenuMap', _t('TXT_KEY_MAIN_MENU_SELECT_MAP', u'Map'), [(m, i, i == defaultMap) for i, m in enumerate(maps)]),
		('MenuSize', _t('TXT_KEY_MAIN_MENU_SELECT_WORLD_SIZE', u'World size'),
			_infos(gc.getNumWorldInfos(), gc.getWorldInfo, _define('', 'WORLDSIZE_STANDARD', 0))),
		('MenuClimate', _t('TXT_KEY_MAIN_MENU_SELECT_CLIMATE', u'Climate'),
			_infos(gc.getNumClimateInfos(), gc.getClimateInfo, _define('STANDARD_CLIMATE', 'CLIMATE_TEMPERATE', 0))),
		('MenuSea', _t('TXT_KEY_MAIN_MENU_SELECT_SEALEVEL', u'Sea level'),
			_infos(gc.getNumSeaLevelInfos(), gc.getSeaLevelInfo, _define('STANDARD_SEALEVEL', 'SEALEVEL_MEDIUM', 0))),
		('MenuEra', _t('TXT_KEY_PEDIA_CATEGORY_ERA', u'Era'),
			_infos(gc.getNumEraInfos(), gc.getEraInfo, _define('STANDARD_ERA', 'ERA_ANCIENT', 0))),
		('MenuSpeed', _t('TXT_KEY_MAIN_MENU_SELECT_GAME_SPEED', u'Game speed'),
			_infos(gc.getNumGameSpeedInfos(), gc.getGameSpeedInfo, _define('STANDARD_GAMESPEED', 'GAMESPEED_NORMAL', 0))),
		('MenuHandicap', _t('TXT_KEY_MAIN_MENU_SELECT_DIFFICULTY', u'Difficulty'),
			_infos(gc.getNumHandicapInfos(), gc.getHandicapInfo, _define('STANDARD_HANDICAP', 'HANDICAP_NOBLE', 0))),
	]
	picked = _state['picked']
	ry = y + 60
	for name, label, items in rows:
		screen.setLabel(name + 'Label', 'Background', u'<font=2>' + label + u'</font>', 1 << 0, x + 30, ry + 4, 0,
			_cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
		screen.addDropDownBoxGFC(name, x + w - 340, ry, 310, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
		keep = picked.get(name, -1)
		for k, (text, data, default) in enumerate(items):
			screen.addPullDownString(name, text, k, data, (k == keep) if keep >= 0 else default)
		ry += 50
	if _state['message']:
		_label(screen, 'MenuNewMessage', u'<color=255,96,96>' + _state['message'] + u'</color>', W / 2, y + h - 100, 2, 1 << 2)
	_button(screen, 'MenuLaunch', _t('TXT_KEY_MAIN_MENU_LAUNCH', u'Launch!'), x + w - 230, y + h - 64, 200)
	_button(screen, 'MenuBack', _t('TXT_KEY_MAIN_MENU_GO_BACK', u'Go Back'), x + 30, y + h - 64, 200)


def _saveHead(path):
	"""What a saved game says of itself at its start: (its mod, as it names it: "Mods\\Name\\", nothing
	for the game without a mod; whether it is a game for several players: a multiplayer, hot seat
	or mail game, not a single player one); None when that cannot be read. After its version: its
	mod's name, seven numbers, then the game core's own start of a game (its length first), whose
	second number is the game's type (GameTypes: 0 to 2 the single player ones)."""
	try:
		f = open(path, 'rb')
		try:
			head = f.read(8)
			if len(head) < 8:
				return None
			size = struct.unpack('<ii', head)[1]
			if size < 0 or size > 1024:
				return None
			name = f.read(size)
			rest = f.read(7 * 4 + 4 + 8)
			if len(name) != size or len(rest) != 7 * 4 + 4 + 8:
				return None
			kind = struct.unpack('<i', rest[-4:])[0]
		finally:
			f.close()
	except (IOError, OSError):
		return None
	return name, kind > 2


def _sameMod(a, b):
	"""Two mods' names as saved games have them: the same folder, whatever the case and the slashes."""
	plain = lambda s: s.replace('/', '\\').strip('\\').lower()
	return plain(a) == plain(b)


def _saves():
	"""The saved games of the game played (the mod's, or those of the game without a mod) and of
	the kind asked for (single player games on the page that loads one, games for several players
	on the page that hosts one), the latest first. _state['otherSaves'], _state['otherKind']: how
	many of another game, and of the other kind, are left out. One that cannot be read is listed."""
	out = []
	others = kinds = 0
	game = _state.get('game', '')
	several = bool(_state.get('host', 0))
	for folder, label in _state['folders']:
		try:
			names = os.listdir(folder)
		except OSError:
			continue
		for n in names:
			if n.lower().endswith('.civbeyondswordsave'):
				p = os.path.join(folder, n)
				head = _saveHead(p)
				if head is not None and not _sameMod(head[0], game):
					others += 1
					continue
				if head is not None and head[1] != several:
					kinds += 1
					continue
				try:
					out.append((p, n[:-len('.CivBeyondSwordSave')], label, os.path.getmtime(p)))
				except OSError:
					pass
	_state['otherKind'] = kinds
	out.sort(key=lambda s: -s[3])
	_state['otherSaves'] = others
	return out


def _loadPage(screen, W, H):
	w, h = 760, min(640, H - 120)
	x, y = (W - w) / 2, (H - h) / 2
	screen.addPanel('MenuLoadPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('MenuLoadHeader', 'Background', u'<font=3b>' + _t('TXT_KEY_MAIN_MENU_LOAD_GAME_TITLE', u'Load Game') + u'</font>',
		1 << 2, W / 2, y + 18, 0, _cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	_state['saves'] = _saves()
	# (those left out: said beside the title, so that none seems lost)
	left = []
	if _state.get('otherSaves'):
		if _state.get('game'):
			left.append(_own(u'%d of another game', u"%d d'un autre jeu") % _state['otherSaves'])
		else:
			left.append(_own(u'%d of mods', u'%d de mods') % _state['otherSaves'])
	if _state.get('otherKind'):
		if _state.get('host', 0):
			left.append(_own(u'%d single player', u'%d en solo') % _state['otherKind'])
		else:
			left.append(_own(u'%d multiplayer', u'%d \xe0 plusieurs') % _state['otherKind'])
	if left:
		note = _own(u'Not listed: ', u'Non list\xe9es : ') + u', '.join(left)
		screen.setLabel('MenuLoadOthers', 'Background', u'<font=1><color=182,172,150>' + note + u'</color></font>', 1 << 1, x + w - 24, y + 24, 0,
			_cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addTableControlGFC('MenuSaves', 3, x + 24, y + 56, w - 48, h - 140, True, True, 24, 24, _cpe.TableStyles.TABLE_STYLE_STANDARD)
	screen.setTableColumnHeader('MenuSaves', 0, _t('TXT_KEY_MAIN_MENU_LOADSAVE_FILE_NAME', u'Filename'), w - 48 - 160 - 190)
	screen.setTableColumnHeader('MenuSaves', 1, u'', 160)
	screen.setTableColumnHeader('MenuSaves', 2, _t('TXT_KEY_MAIN_MENU_LOADSAVE_MODIFIED', u'Modified'), 190)
	for path, name, label, modified in _state['saves']:
		row = screen.appendTableRow('MenuSaves')
		screen.setTableText('MenuSaves', 0, row, name, '', _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, 1 << 0)
		screen.setTableText('MenuSaves', 1, row, label, '', _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, 1 << 0)
		screen.setTableText('MenuSaves', 2, row, time.strftime('%Y-%m-%d %H:%M', time.localtime(modified)), '',
			_cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, 1 << 0)
	if _state['saves']:
		screen.selectRow('MenuSaves', 0, True)
	if _state['message']:
		screen.setLabel('MenuMessage', 'Background', u'<color=255,96,96>' + _state['message'] + u'</color>', 1 << 2, W / 2, y + h - 100, 0,
			_cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	_button(screen, 'MenuLoadGo', _t('TXT_KEY_MAIN_MENU_LOAD_GAME', u'Load Game'), x + w - 230, y + h - 64, 200)
	_button(screen, 'MenuBack', _t('TXT_KEY_MAIN_MENU_GO_BACK', u'Go Back'), x + 30, y + h - 64, 200)


# ---------------------------------------------------------------- the custom game page
#
# The original's Single Player -> Custom Game: the player slots (Human, AI or Closed, each
# with its civilization, leader and team), the world, the map script's own options, the
# victory conditions and the game options. Its choices stay in _state['custom'] (by type
# name, so another mod's are kept as far as they apply) and in customgame.json beside
# openciv4's profile, so the next game starts from them.

def _customFile():
	try:
		import oc4host
		path = oc4host.profile_path()
	except Exception:
		return ''
	return os.path.join(os.path.dirname(path), 'customgame.json') if path else ''


def _readCustomFile():
	path = _customFile()
	if not path:
		return None
	try:
		import json
		f = open(path, 'rb')
		try:
			data = json.loads(f.read())
		finally:
			f.close()
		return data if isinstance(data, dict) else None
	except Exception:
		return None


def _writeCustomFile(c):
	path = _customFile()
	if not path:
		return
	try:
		import json
		data = dict(c)
		# (not how many play: each game starts from the world size's own count)
		data.pop('touched', None)
		data['slots'] = [dict([(k, v) for k, v in slot.items() if k != 'status']) for slot in c['slots']]
		data['mapOptions'] = dict([(m, dict([(str(k), v) for k, v in o.items()])) for m, o in c['mapOptions'].items()])
		f = open(path, 'wb')
		try:
			f.write(json.dumps(data, sort_keys=True, indent=1))
		finally:
			f.close()
	except Exception:
		pass


def _type(count, get, name, fallback):
	"""The index of the info of that type name, else fallback."""
	for i in range(count):
		if get(i).getType() == name:
			return i
	return fallback


def _mapModule(name):
	try:
		return __import__(str(name))
	except Exception:
		return None


def _mapCall(module, fn, args, default):
	f = getattr(module, fn, None) if module is not None else None
	if f is None:
		return default
	try:
		return f(args) if args is not None else f()
	except Exception:
		return default


def _mapOptions(name):
	"""The map script's options, its hidden ones too (only Play Now hides them): (option, its
	name, [(value, text)], default, random)."""
	module = _mapModule(name)
	count = _mapCall(module, 'getNumCustomMapOptions', None, 0) or 0
	out = []
	for i in range(count):
		values = _mapCall(module, 'getNumCustomMapOptionValues', (i,), 0) or 0
		out.append((i, _u(_mapCall(module, 'getCustomMapOptionName', (i,), u'%d' % (i + 1))),
			[(v, _u(_mapCall(module, 'getCustomMapOptionDescAt', (i, v), u'%d' % (v + 1)))) for v in range(values)],
			_mapCall(module, 'getCustomMapOptionDefault', (i,), 0) or 0,
			bool(_mapCall(module, 'isRandomCustomMapOption', (i,), False))))
	return out, bool(_mapCall(module, 'isClimateMap', None, True)), bool(_mapCall(module, 'isSeaLevelMap', None, True))


def _gameOptions():
	gc = _gc()
	out = []
	for i in range(gc.getNumGameOptionInfos()):
		info = gc.getGameOptionInfo(i)
		visible = getattr(info, 'getVisible', None)
		if visible is None or visible():
			out.append(i)
	return out


def _worldRows():
	"""The world's pull downs: (key, label, count, get, default type)."""
	gc = _gc()
	return [
		('size', _t('TXT_KEY_MAIN_MENU_SELECT_WORLD_SIZE', u'World size'), gc.getNumWorldInfos(), gc.getWorldInfo, 'WORLDSIZE_STANDARD'),
		('climate', _t('TXT_KEY_MAIN_MENU_SELECT_CLIMATE', u'Climate'), gc.getNumClimateInfos(), gc.getClimateInfo, 'CLIMATE_TEMPERATE'),
		('sea', _t('TXT_KEY_MAIN_MENU_SELECT_SEALEVEL', u'Sea level'), gc.getNumSeaLevelInfos(), gc.getSeaLevelInfo, 'SEALEVEL_MEDIUM'),
		('era', _t('TXT_KEY_PEDIA_CATEGORY_ERA', u'Era'), gc.getNumEraInfos(), gc.getEraInfo, 'ERA_ANCIENT'),
		('speed', _t('TXT_KEY_MAIN_MENU_SELECT_GAME_SPEED', u'Game speed'), gc.getNumGameSpeedInfos(), gc.getGameSpeedInfo, 'GAMESPEED_NORMAL'),
		('handicap', _t('TXT_KEY_MAIN_MENU_SELECT_DIFFICULTY', u'Difficulty'), gc.getNumHandicapInfos(), gc.getHandicapInfo, 'HANDICAP_NOBLE'),
	]


def _defaultPlayers(sizeType):
	gc = _gc()
	i = _type(gc.getNumWorldInfos(), gc.getWorldInfo, sizeType, -1)
	return gc.getWorldInfo(i).getDefaultPlayers() if i >= 0 else 7


def _openSlots(c, n):
	"""The first n slots open (the human's and n - 1 AIs), the others closed."""
	for p, slot in enumerate(c['slots']):
		if p > 0:
			slot['status'] = 'ai' if p < n else 'closed'


def _customDefaults():
	gc = _gc()
	maps = _state['maps']
	names = [m.lower() for m in maps]
	c = {
		'map': maps[names.index('continents')] if 'continents' in names else (maps[0] if maps else u''),
		'mapOptions': {},
		'victories': [gc.getVictoryInfo(i).getType() for i in range(gc.getNumVictoryInfos())],
		'options': [gc.getGameOptionInfo(i).getType() for i in range(gc.getNumGameOptionInfos()) if gc.getGameOptionInfo(i).getDefault()],
		'slots': [{'status': p == 0 and 'human' or 'ai', 'civ': '', 'leader': '', 'team': p} for p in range(_maxCivPlayers(gc))],
		'touched': False,
		'startPoints': 600,
		# (a hosted game's: the original staging room's, simultaneous turns on)
		'mpOptions': _mpDefaults(),
		'turnTimer': _standardTurnTimer(),
	}
	for key, label, count, get, default in _worldRows():
		c[key] = default
	_openSlots(c, _defaultPlayers(c['size']))
	saved = _readCustomFile()
	if saved:
		# (what the last game was set up with, as far as this game's XML has it)
		if saved.get('map', u'').lower() in names:
			c['map'] = maps[names.index(saved['map'].lower())]
		for key, label, count, get, default in _worldRows():
			if _type(count, get, saved.get(key), -1) >= 0:
				c[key] = saved[key]
		for key, count, get in (('victories', gc.getNumVictoryInfos(), gc.getVictoryInfo),
				('options', gc.getNumGameOptionInfos(), gc.getGameOptionInfo)):
			if isinstance(saved.get(key), list):
				c[key] = [v for v in saved[key] if _type(count, get, v, -1) >= 0]
		if isinstance(saved.get('mapOptions'), dict):
			for m, o in saved['mapOptions'].items():
				try:
					c['mapOptions'][m] = dict([(int(k), int(v)) for k, v in o.items()])
				except (ValueError, AttributeError, TypeError):
					pass
		slots = saved.get('slots')
		if isinstance(slots, list) and len(slots) == len(c['slots']):
			for p, s in enumerate(slots):
				if not isinstance(s, dict):
					continue
				slot = c['slots'][p]
				if _type(gc.getNumCivilizationInfos(), gc.getCivilizationInfo, s.get('civ'), -1) >= 0:
					slot['civ'] = s['civ']
				if _type(gc.getNumLeaderHeadInfos(), gc.getLeaderHeadInfo, s.get('leader'), -1) >= 0:
					slot['leader'] = s['leader']
				if isinstance(s.get('team'), int) and 0 <= s['team'] < len(c['slots']):
					slot['team'] = s['team']
		if isinstance(saved.get('startPoints'), int) and saved['startPoints'] >= 0:
			c['startPoints'] = saved['startPoints']
		if isinstance(saved.get('mpOptions'), list):
			c['mpOptions'] = [v for v in saved['mpOptions'] if v in [t for t, i in _mpOptions()]]
		if _numTurnTimers() and _type(_numTurnTimers(), gc.getTurnTimerInfo, saved.get('turnTimer'), -1) >= 0:
			c['turnTimer'] = saved['turnTimer']
	return c


def _mpOptions():
	"""(type, index) of the multiplayer options (the staging room's check boxes)."""
	gc = _gc()
	return [(gc.getMPOptionInfo(i).getType(), i) for i in range(gc.getNumMPOptionInfos())]


def _mpDefaults():
	gc = _gc()
	return [t for t, i in _mpOptions() if gc.getMPOptionInfo(i).getDefault() or t == 'MPOPTION_SIMULTANEOUS_TURNS']


def _numTurnTimers():
	# (none in a mod whose Python has no turn timers: Caveman2Cosmos took them out of it)
	get = getattr(_gc(), 'getNumTurnTimerInfos', None)
	return get() if get else 0


def _standardTurnTimer():
	gc = _gc()
	i = gc.getDefineINT('STANDARD_TURNTIMER')
	return gc.getTurnTimerInfo(i).getType() if 0 <= i < _numTurnTimers() else u''


def _hostSeat(p):
	"""Whether that slot of the custom page is a human's to come, in a hosted game (chosen in the room)."""
	return 0 < p < _state.get('host', 0)


def _custom():
	if _state.get('custom') is None:
		_state['custom'] = _customDefaults()
	return _state['custom']


def _listed(key, make):
	"""The list made once (the game's XML does not change while the menu is up): a mod with
	100+ civilizations would otherwise go through them all for every row at every redraw."""
	lists = _state['lists']
	if key not in lists:
		lists[key] = make()
	return lists[key]


def _civs(human):
	"""(name, type) of the civilizations a slot can play, by name."""
	return _listed(('civs', human), lambda: _makeCivs(human))


def _makeCivs(human):
	gc = _gc()
	out = []
	for i in range(gc.getNumCivilizationInfos()):
		civ = gc.getCivilizationInfo(i)
		if (civ.isPlayable() if human else civ.isAIPlayable()) and i != gc.getDefineINT('BARBARIAN_CIVILIZATION'):
			out.append((civ.getShortDescription(0), civ.getType()))
	out.sort()
	return out


def _civLeaders(civType, anyCiv):
	"""(name, type) of the leaders a civilization can have (all with Lead from any civ), by name."""
	return _listed(('civLeaders', civType, anyCiv), lambda: _makeCivLeaders(civType, anyCiv))


def _makeCivLeaders(civType, anyCiv):
	gc = _gc()
	civ = _type(gc.getNumCivilizationInfos(), gc.getCivilizationInfo, civType, -1)
	barbarian = gc.getDefineINT('BARBARIAN_LEADER')
	out = []
	for l in range(gc.getNumLeaderHeadInfos()):
		if l == barbarian:
			continue
		if anyCiv or (civ >= 0 and gc.getCivilizationInfo(civ).isLeaders(l)):
			out.append((gc.getLeaderHeadInfo(l).getDescription(), gc.getLeaderHeadInfo(l).getType()))
	out.sort()
	return out


def _leadersOf(civTypes):
	"""(name, type) of the leaders of those civilizations, by name."""
	return _listed(('leadersOf', tuple(civTypes)), lambda: _makeLeadersOf(civTypes))


def _makeLeadersOf(civTypes):
	gc = _gc()
	civs = [_type(gc.getNumCivilizationInfos(), gc.getCivilizationInfo, t, -1) for t in civTypes]
	out = []
	for l in range(gc.getNumLeaderHeadInfos()):
		if [c for c in civs if c >= 0 and gc.getCivilizationInfo(c).isLeaders(l)]:
			out.append((gc.getLeaderHeadInfo(l).getDescription(), gc.getLeaderHeadInfo(l).getType()))
	out.sort()
	return out


def _civOfLeader(leaderType, civTypes):
	"""The first of those civilizations the leader leads, or ''."""
	gc = _gc()
	l = _type(gc.getNumLeaderHeadInfos(), gc.getLeaderHeadInfo, leaderType, -1)
	for t in civTypes:
		c = _type(gc.getNumCivilizationInfos(), gc.getCivilizationInfo, t, -1)
		if l >= 0 and c >= 0 and gc.getCivilizationInfo(c).isLeaders(l):
			return t
	return ''


def _leadAnyCiv(c):
	return 'GAMEOPTION_LEAD_ANY_CIV' in c['options']


def _pullDown(screen, name, x, y, w, items, selected):
	"""items: (text, data); the one whose data is selected shown (else the first)."""
	screen.addDropDownBoxGFC(name, x, y, w, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
	for k, (text, data) in enumerate(items):
		screen.addPullDownString(name, text, k, k, data == selected)
	return items


def _label(screen, name, text, x, y, font=2, flags=1 << 0, help=None):
	text = u'<font=%s>%s</font>' % (font, text)
	if help:
		screen.setHelpLabel(name, 'Background', text, flags, x, y, 0, _cpe.FontTypes.GAME_FONT, help)
	else:
		screen.setLabel(name, 'Background', text, flags, x, y, 0, _cpe.FontTypes.GAME_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)


def _checkBox(screen, name, on, x, y, size):
	screen.addCheckBoxGFC(name, '', '', x, y, size, size, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.ButtonStyles.BUTTON_STYLE_STANDARD)
	screen.setStyle(name, 'GFC_Control_StandardCheckBox_Style')
	screen.setState(name, on)


def _customPage(screen, W, H):
	"""As the original's: the players' rows across the top (status, team, civilization, leader,
	difficulty; a closed slot's greyed), below them Settings, Options and Victories."""
	gc = _gc()
	c = _custom()
	_state['customItems'] = items = {}
	x, y = 20, 64
	w, h = W - 40, H - 84
	screen.addPanel('CGPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	header = _state.get('host', 0) and _t('TXT_KEY_STAGING_ROOM_TITLE', u'STAGING ROOM') or _t('TXT_KEY_MAIN_MENU_CUSTOM_GAME', u'Custom Game')
	_label(screen, 'CGHeader', header.upper(), W / 2, y + 14, '3b', 1 << 2)
	random = _t('TXT_KEY_MAIN_MENU_RANDOM', u'Random')
	grey = lambda text: u'<color=160,160,160>%s</color>' % text

	# Players: the open slots and the next closed one (opening it shows the one after).
	slots = c['slots']
	for p in range(1, min(len(slots), _state.get('host', 0))):
		if slots[p]['status'] == 'closed':
			slots[p]['status'] = 'ai'
	lastOpen = max([p for p, s in enumerate(slots) if s['status'] != 'closed'] + [0])
	shown = min(len(slots), lastOpen + 2)
	px, pw = x + 20, w - 40
	ptop = y + 50
	# (the rows give way to the options below: their check boxes need perColumn rows)
	options = _gameOptions()
	box = 20
	perColumn = (len(options) + 1) / 2
	below = 80 + perColumn * (box + 1) + 16
	# (more rows than fit at the smallest height: as many as fit, paged with the arrows)
	fit = max(2, (y + h - 72 - 12 - ptop - below) / 26)
	first = 0
	if shown > fit:
		first = max(0, min(_state.get('customFirstRow', 0), shown - fit))
		_button(screen, 'MenuRowsUp', u'^', x + w - 96, y + 10, 36, 32)
		_button(screen, 'MenuRowsDown', u'v', x + w - 56, y + 10, 36, 32)
		screen.enable('MenuRowsUp', first > 0)
		screen.enable('MenuRowsDown', first + fit < shown)
	_state['customFirstRow'] = first
	rows = range(first, min(shown, first + fit))
	rowH = max(26, min(36, (y + h - 72 - 12 - ptop - below) / len(rows)))
	parts = [0.21, 0.14, 0.36, 0.145, 0.145] # status, team, leader, civilization, difficulty
	gap = 8
	inner = pw - 16 - gap * (len(parts) - 1)
	widths = [int(inner * f) for f in parts]
	cols = [px + 8]
	for wd in widths[:-1]:
		cols.append(cols[-1] + wd + gap)
	anyCiv = _leadAnyCiv(c)
	human, ai = _civs(True), _civs(False)
	aiHandicap = gc.getHandicapInfo(gc.getDefineINT('AI_HANDICAP')).getDescription()
	for p in rows:
		slot = slots[p]
		ry = ptop + (p - first) * rowH
		screen.addPanel('CGRow%d' % p, u'', u'', True, False, px, ry, pw, rowH - 4, _cpe.PanelStyles.PANEL_STYLE_IN)
		dy = ry + (rowH - 4 - 24) / 2
		if p == 0:
			_label(screen, 'CGHuman', _t('TXT_KEY_MAIN_MENU_HUMAN', u'Human'), cols[0] + 6, dy + 3)
		elif _hostSeat(p):
			# (another human: its team, leader and difficulty chosen in the room)
			_label(screen, 'CGHuman%d' % p, _t('TXT_KEY_MAIN_MENU_HUMAN', u'Human'), cols[0] + 6, dy + 3)
			_label(screen, 'CGInRoom%d' % p, grey(_own(u'Chosen by this player in the staging room', u'Choisi par ce joueur dans la salle de pr\xe9paration')),
				cols[1] + 6, dy + 3)
			continue
		else:
			_pullDown(screen, 'CGStatus%d' % p, cols[0], dy, widths[0],
				[(_t('TXT_KEY_MAIN_MENU_AI', u'AI'), 'ai'), (_t('TXT_KEY_MAIN_MENU_CLOSED', u'Closed'), 'closed')], slot['status'])
			items['CGStatus%d' % p] = ('ai', 'closed')
		if slot['status'] == 'closed':
			for k, text in ((1, _teamText(p)), (2, random), (3, random), (4, aiHandicap)):
				_label(screen, 'CGClosed%d_%d' % (k, p), grey(text), cols[k] + 6, dy + 3)
			continue
		teams = [(_teamText(t), t) for t in range(len(slots))]
		_pullDown(screen, 'CGTeam%d' % p, cols[1], dy, widths[1], teams, slot['team'])
		items['CGTeam%d' % p] = [d for t, d in teams]
		# (every leader the slot can have: choosing one chooses its civilization, unless any
		# leader may lead any civilization)
		leaders = [(random, '')] + (anyCiv and _civLeaders('', True) or _leadersOf([t for n, t in (p == 0 and human or ai)]))
		_pullDown(screen, 'CGLeader%d' % p, cols[2], dy, widths[2], leaders, slot['leader'])
		items['CGLeader%d' % p] = [d for t, d in leaders]
		civs = [(random, '')] + (p == 0 and human or ai)
		_pullDown(screen, 'CGCiv%d' % p, cols[3], dy, widths[3], civs, slot['civ'])
		items['CGCiv%d' % p] = [d for t, d in civs]
		if p == 0:
			handicaps = [(gc.getHandicapInfo(i).getDescription(), gc.getHandicapInfo(i).getType()) for i in range(gc.getNumHandicapInfos())]
			_pullDown(screen, 'CGhandicap', cols[4], dy, widths[4], handicaps, c['handicap'])
			items['CGhandicap'] = [d for t, d in handicaps]
		else:
			_label(screen, 'CGDifficulty%d' % p, grey(aiHandicap), cols[4] + 6, dy + 3)

	# Settings, Options, Victories.
	btop = ptop + len(rows) * rowH + 12
	bbottom = max(y + h - 72, btop + 120)
	bw = w - 40 - 2 * gap
	bwidths = [int(bw * 0.36), int(bw * 0.36)]
	bwidths.append(bw - bwidths[0] - bwidths[1])
	# (a narrow window: Options as wide as two columns of its labels need, from Victories first)
	longest = max([len(gc.getGameOptionInfo(o).getDescription()) for o in options] + [10])
	need = 2 * (40 + int(longest * 7.5)) + 16
	if bwidths[1] < need:
		take = min(need - bwidths[1], max(0, bwidths[2] - 180))
		bwidths[1] += take
		bwidths[2] -= take
		take = min(need - bwidths[1], max(0, bwidths[0] - 240))
		bwidths[1] += take
		bwidths[0] -= take
	bx = [x + 20, x + 20 + bwidths[0] + gap, x + 20 + bwidths[0] + bwidths[1] + 2 * gap]
	for k, (name, title) in enumerate((('CGSettingsPanel', _t('TXT_KEY_MAIN_MENU_SETTINGS', u'Settings')),
			('CGOptionsPanel', _t('TXT_KEY_MAIN_MENU_OPTIONS', u'Options')), ('CGVictoriesPanel', _t('TXT_KEY_MAIN_MENU_VICTORIES', u'Victories')))):
		screen.addPanel(name, u'', u'', True, False, bx[k], btop, bwidths[k], bbottom - btop, _cpe.PanelStyles.PANEL_STYLE_IN)
		_label(screen, name + 'Title', title.upper(), bx[k] + 10, btop + 8, '2b')
	ctop = btop + 40

	# Settings: labels right-aligned before their pull downs, the map script's options after.
	labelX = bx[0] + max(int(bwidths[0] * 0.3), 96)
	ddX, ddW = labelX + 10, bx[0] + bwidths[0] - labelX - 22
	mapOptions, climate, sea = _mapOptions(c['map'])
	rows = [('map', u'Map:', [(m, m) for m in _state['maps']], c['map'])]
	short = {'size': u'Size:', 'climate': u'Climate:', 'sea': u'Sealevel:', 'era': u'Era:', 'speed': u'Speed:'}
	for key, label, count, get, default in _worldRows():
		if key == 'handicap' or (key == 'climate' and not climate) or (key == 'sea' and not sea):
			continue
		rows.append((key, short.get(key, label), [(get(i).getDescription(), get(i).getType()) for i in range(count)], c[key]))
	chosen = c['mapOptions'].setdefault(c['map'], {})
	for i, name, values, default, canRandom in mapOptions:
		choices = [(t, v) for v, t in values] + (canRandom and [(random, -1)] or [])
		rows.append(('MapOpt%d' % i, name, choices, chosen.get(i, default)))
	sh = max(26, min(36, (bbottom - ctop - 8) / max(1, len(rows))))
	for k, (key, label, choices, selected) in enumerate(rows):
		ry = ctop + k * sh
		name = key == 'map' and 'CGMap' or 'CG' + key
		_label(screen, name + 'Label', label, labelX, ry + 3, 2, 1 << 1)
		_pullDown(screen, name, ddX, ry, ddW, choices, selected)
		items[name] = [d for t, d in choices]

	# Options: Advanced Start's points, then the check boxes (two columns if one is too long).
	ox = bx[1] + 16
	advancedStart = 'GAMEOPTION_ADVANCED_START' in c['options']
	pointsLabel = u'Advanced Start Base Points:'
	_label(screen, 'CGStartPointsLabel', advancedStart and pointsLabel or grey(pointsLabel), bx[1] + bwidths[1] - 100, ctop + 3, 2, 1 << 1)
	screen.addEditBoxGFC('CGStartPoints', bx[1] + bwidths[1] - 90, ctop, 70, 26, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
	screen.setEditBoxString('CGStartPoints', u'%d' % c.get('startPoints', 600))
	screen.setEditBoxMaxCharCount('CGStartPoints', 6, 6)
	screen.setEditBoxCharacters('CGStartPoints', u'0123456789')
	screen.enable('CGStartPoints', advancedStart)
	otop = ctop + 40
	avail = bbottom - otop - 8
	columns = (len(options) * (box + 6) > avail) and 2 or 1
	perColumn = (len(options) + columns - 1) / columns
	oh = max(box + 1, min(box + 16, avail / max(1, perColumn)))
	for k, o in enumerate(options):
		info = gc.getGameOptionInfo(o)
		cx = ox + (k / perColumn) * ((bwidths[1] - 24) / columns)
		cy = otop + (k % perColumn) * oh
		_checkBox(screen, 'CGOption%d' % o, info.getType() in c['options'], cx, cy, box)
		_label(screen, 'CGOptionLabel%d' % o, info.getDescription(), cx + box + 8, cy + 1, help=info.getHelp())

	# Victories: those a single player game can have (the target score's needs one set). A hosted
	# game's multiplayer options below them, and its turn timer.
	hosted = _state.get('host', 0) > 0
	mp = hosted and _mpOptions() or []
	vbottom = hosted and ctop + (bbottom - ctop) / 2 - 10 or bbottom
	vh = max(box + 1, min(box + 16, (vbottom - ctop - 8) / max(1, len(_victories()))))
	for k, v in enumerate(_victories()):
		info = gc.getVictoryInfo(v)
		cy = ctop + k * vh
		_checkBox(screen, 'CGVictory%d' % v, info.getType() in c['victories'], bx[2] + 16, cy, box)
		_label(screen, 'CGVictoryLabel%d' % v, info.getDescription(), bx[2] + 16 + box + 8, cy + 1)
	if hosted:
		mtop = ctop + len(_victories()) * vh + 12
		_label(screen, 'CGMPTitle', _t('TXT_KEY_MAIN_MENU_MULTIPLAYER', u'Multiplayer').upper(), bx[2] + 10, mtop, '2b')
		mtop += 30
		mh = max(box + 1, min(box + 12, (bbottom - mtop - 44) / max(1, len(mp))))
		for k, (t, o) in enumerate(mp):
			info = gc.getMPOptionInfo(o)
			cy = mtop + k * mh
			_checkBox(screen, 'CGMPOption%d' % o, t in c['mpOptions'], bx[2] + 16, cy, box)
			_label(screen, 'CGMPOptionLabel%d' % o, info.getDescription(), bx[2] + 16 + box + 8, cy + 1, help=info.getHelp())
		# (how long the turn timer gives, when it is on)
		timers = [(gc.getTurnTimerInfo(i).getDescription(), gc.getTurnTimerInfo(i).getType()) for i in range(_numTurnTimers())]
		ty = mtop + len(mp) * mh + 6
		if timers:
			_pullDown(screen, 'CGturnTimer', bx[2] + 16 + box + 8, ty, max(120, bwidths[2] - 32 - box - 8), timers, c.get('turnTimer') or _standardTurnTimer())
			items['CGturnTimer'] = [d for tx, d in timers]
			screen.enable('CGturnTimer', 'MPOPTION_TURN_TIMER' in c['mpOptions'])

	if _state['message']:
		_label(screen, 'CGMessage', u'<color=255,96,96>' + _state['message'] + u'</color>', W / 2, y + h - 52, 2, 1 << 2)
	if _state.get('roomEdit'):
		# (changing the game from the room: back to it, with the changes or without)
		_button(screen, 'MenuCustomLaunch', _own(u'Back to the room', u'Retour \xe0 la salle'), x + w - 260, y + h - 60, 230)
		_button(screen, 'MenuBack', _own(u'Cancel', u'Annuler'), x + 30, y + h - 60, 200)
	else:
		_button(screen, 'MenuCustomLaunch', _t('TXT_KEY_MAIN_MENU_LAUNCH', u'Launch!'), x + w - 230, y + h - 60, 200)
		_button(screen, 'MenuBack', _t('TXT_KEY_MAIN_MENU_GO_BACK', u'Go Back'), x + 30, y + h - 60, 200)


def _victories():
	gc = _gc()
	return [v for v in range(gc.getNumVictoryInfos()) if not gc.getVictoryInfo(v).isTargetScore()]


def _keepCustom():
	"""The custom page's widgets into _state['custom']."""
	if _state['page'] != 'custom' or _state.get('custom') is None:
		return
	screen = _screen()
	c = _state['custom']
	items = _state.get('customItems', {})

	def picked(name):
		values = items.get(name)
		k = screen.getSelectedPullDownID(name)
		return values[k] if values is not None and 0 <= k < len(values) else None

	for p, slot in enumerate(c['slots']):
		for key, name in (('status', 'CGStatus%d'), ('civ', 'CGCiv%d'), ('leader', 'CGLeader%d'), ('team', 'CGTeam%d')):
			v = picked(name % p)
			if v is not None:
				slot[key] = v
	v = picked('CGMap')
	if v is not None:
		c['map'] = v
	for key, label, count, get, default in _worldRows():
		v = picked('CG' + key)
		if v is not None:
			c[key] = v
	chosen = c['mapOptions'].setdefault(c['map'], {})
	for name in items:
		if name.startswith('CGMapOpt'):
			v = picked(name)
			if v is not None:
				chosen[int(name[len('CGMapOpt'):])] = v
	gc = _gc()
	shownVictories = set(_victories())
	c['victories'] = [gc.getVictoryInfo(v).getType() for v in range(gc.getNumVictoryInfos())
		if (screen.getCheckBoxState('CGVictory%d' % v) if v in shownVictories else gc.getVictoryInfo(v).getType() in c['victories'])]
	try:
		points = _u(screen.getEditBoxString('CGStartPoints')).strip()
		c['startPoints'] = min(999999, max(0, int(points or u'0')))
	except (ValueError, TypeError, AttributeError):
		pass
	if _state.get('host', 0) > 0:
		c['mpOptions'] = [t for t, o in _mpOptions() if screen.getCheckBoxState('CGMPOption%d' % o)]
		v = picked('CGturnTimer')
		if v is not None:
			c['turnTimer'] = v
	shown = set(_gameOptions())
	c['options'] = [gc.getGameOptionInfo(o).getType() for o in range(gc.getNumGameOptionInfos())
		if (screen.getCheckBoxState('CGOption%d' % o) if o in shown else gc.getGameOptionInfo(o).getType() in c['options'])]


def _customChanged(function, id):
	"""A pull down or check box of the custom page changed: what follows from it, then the page again."""
	c = _custom()
	size = c['size']
	anyBefore = _leadAnyCiv(c)
	if function in ('CGVictoryLabel', 'CGOptionLabel', 'CGMPOptionLabel'):
		# (a click on the text turns its box)
		name = {'CGVictoryLabel': 'CGVictory%d', 'CGOptionLabel': 'CGOption%d', 'CGMPOptionLabel': 'CGMPOption%d'}[function] % id
		screen = _screen()
		screen.setState(name, not screen.getCheckBoxState(name))
	_keepCustom()
	if function == 'CGStatus':
		c['touched'] = True
	if c['size'] != size and not c['touched']:
		_openSlots(c, _defaultPlayers(c['size']))
	anyCiv = _leadAnyCiv(c)
	if function == 'CGLeader' and not anyCiv:
		# (a leader chosen: the leader's civilization)
		slot = c['slots'][id]
		if slot['leader']:
			slot['civ'] = _civOfLeader(slot['leader'], [t for n, t in _civs(id == 0)])
	elif function == 'CGCiv':
		# (a civilization chosen: its leader at random)
		c['slots'][id]['leader'] = ''
	if anyCiv and not anyBefore:
		# (Unrestricted Leaders turned on: every leader at random, the civilizations kept)
		for slot in c['slots']:
			slot['leader'] = ''
	# (a leader the civilization cannot have, now: at random)
	anyCiv = _leadAnyCiv(c)
	for slot in c['slots']:
		if slot['leader'] and slot['leader'] not in [t for n, t in _civLeaders(slot['civ'], anyCiv)]:
			slot['leader'] = ''
	_state['message'] = u''
	_draw()


def _customProblem(c, open):
	"""Why the game cannot start so, or u''."""
	gc = _gc()
	if len(open) < 2:
		return u'A game needs at least one AI player.'
	if len(set([s['team'] for p, s in open])) < 2:
		return u'Not every player can be on the same team.'
	if 'GAMEOPTION_ALWAYS_WAR' in c['options'] and 'GAMEOPTION_ALWAYS_PEACE' in c['options']:
		return u'Always War and Always Peace cannot both be on.'
	# (as the engine counts: every random civilization, the human's too, from the AI-playable
	# ones no slot has chosen)
	fixed = set([s['civ'] for p, s in open if s['civ']])
	random = len([1 for p, s in open if not s['civ']])
	if random > len([1 for n, t in _civs(False) if t not in fixed]):
		return u'There are not enough civilizations for that many random ones.'
	return u''


def _customLaunch():
	_keepCustom()
	c = _custom()
	open = [(p, s) for p, s in enumerate(c['slots']) if s['status'] != 'closed']
	problem = _customProblem(c, open)
	if problem:
		_state['message'] = problem
		_draw()
		return
	settings = {'map': c['map'].encode('utf-8')}
	mapOptions, climate, sea = _mapOptions(c['map'])
	for key, label, count, get, default in _worldRows():
		if (key == 'climate' and not climate) or (key == 'sea' and not sea):
			continue
		settings[key] = str(c[key])
	import random
	chosen = c['mapOptions'].get(c['map'], {})
	settings['mapOptions'] = {}
	for i, name, values, default, canRandom in mapOptions:
		v = chosen.get(i, default)
		if v < 0 or v >= len(values):
			v = random.randrange(len(values)) if values else default
		settings['mapOptions'][i] = v
	gc = _gc()
	settings['options'] = dict([(str(gc.getGameOptionInfo(o).getType()), gc.getGameOptionInfo(o).getType() in c['options'])
		for o in range(gc.getNumGameOptionInfos())])
	settings['victories'] = [str(v) for v in c['victories']]
	if 'GAMEOPTION_ADVANCED_START' in c['options']:
		settings['advancedStartPoints'] = c.get('startPoints', 600)
	# (the open slots one after another, as the map scripts count their players; the teams
	# numbered in the order they first come)
	teams = {}
	slots = {}
	for k, (p, s) in enumerate(open):
		slot = {'status': p == 0 and 'human' or 'ai', 'team': teams.setdefault(s['team'], len(teams))}
		if s['civ']:
			slot['civ'] = str(s['civ'])
		if s['leader']:
			slot['leader'] = str(s['leader'])
		slots[k] = slot
	settings['slots'] = slots
	settings['players'] = len(open)
	settings['seed'] = int(time.time() * 1000) & 0x7fffffff
	settings['host'] = _state.get('host', 0)
	if settings['host']:
		settings['mpOptions'] = [str(t) for t in c['mpOptions']]
		if 'MPOPTION_TURN_TIMER' in c['mpOptions'] and c.get('turnTimer'):
			settings['turnTimer'] = str(c['turnTimer'])
	_writeCustomFile(c)
	if _state.get('roomEdit'):
		# (from the room: the program tells the players; the room again)
		_state['lobbySettings'] = settings
		_state['roomEdit'] = False
		_state['message'] = u''
		_state['page'] = 'wait'
		_draw()
		return
	_state['choice'] = ('new', settings)


# ---------------------------------------------------------------- input

def _keepPicks():
	if _state['page'] != 'new':
		return
	screen = _screen()
	for name in _DROPDOWNS:
		_state['picked'][name] = screen.getSelectedPullDownID(name)


def _data(name):
	screen = _screen()
	return screen.getPullDownData(name, screen.getSelectedPullDownID(name))


def _launch():
	gc = _gc()
	_keepPicks()
	settings = {}
	leader = _data('MenuLeader')
	if leader >= 0:
		n, c, l, civ = _leaders()[leader]
		settings['civ'] = gc.getCivilizationInfo(civ).getType()
		settings['leader'] = gc.getLeaderHeadInfo(l).getType()
	m = _data('MenuMap')
	if 0 <= m < len(_state['maps']):
		settings['map'] = _state['maps'][m].encode('utf-8')
	for name, key, get in (('MenuSize', 'size', gc.getWorldInfo), ('MenuClimate', 'climate', gc.getClimateInfo),
			('MenuSea', 'sea', gc.getSeaLevelInfo), ('MenuEra', 'era', gc.getEraInfo), ('MenuSpeed', 'speed', gc.getGameSpeedInfo),
			('MenuHandicap', 'handicap', gc.getHandicapInfo)):
		i = _data(name)
		if i >= 0:
			settings[key] = get(i).getType()
	settings['seed'] = int(time.time() * 1000) & 0x7fffffff
	settings['host'] = _state.get('host', 0)
	_state['choice'] = ('new', settings)


def handleInput(args):
	"""A click (the host's arguments of CvScreensInterface.handleInput)."""
	notify, data, function = args[0], args[1], args[5]
	if _state['page'] == 'wait' and _state.get('lobby') and function in ('MenuWaitLeader', 'MenuWaitTeam', 'MenuWaitHandicap') and notify == 11:
		# (this player's choice in the room: kept here, and for the program to send)
		screen = _screen()
		i = screen.getPullDownData(function, screen.getSelectedPullDownID(function))
		gc = _gc()
		if function == 'MenuWaitLeader':
			leaders = _leaders()
			pick = ('', '')
			if 0 <= i < len(leaders):
				n, c, l, ci = leaders[i]
				pick = (gc.getLeaderHeadInfo(l).getType(), gc.getCivilizationInfo(ci).getType())
			_lobbyChose(leader=pick[0], civ=pick[1])
		elif function == 'MenuWaitTeam':
			_lobbyChose(team=i)
		elif 0 <= i < gc.getNumHandicapInfos():
			_lobbyChose(handicap=gc.getHandicapInfo(i).getType())
		return 1
	if _state['page'] == 'wait' and _state.get('lobby') and function in ('MenuWaitReady', 'MenuWaitReadyLabel') and notify == 0:
		screen = _screen()
		if function == 'MenuWaitReadyLabel':
			screen.setState('MenuWaitReady', not screen.getCheckBoxState('MenuWaitReady'))
		_lobbyChose(ready=bool(screen.getCheckBoxState('MenuWaitReady')))
		return 1
	if _state['page'] == 'wait' and function == 'MenuLobbySend' and notify == 0:
		_lobbySay()
		return 1
	if _state['page'] == 'wait' and function == 'MenuTakeover' and notify == 0:
		_state['takeoverChosen'] = int(args[3])
		_state['takeover'] = []
		_draw()
		return 1
	if _state['page'] == 'wait' and function == 'MenuLobbyKick' and notify == 0:
		_state['lobbyKick'] = int(args[3])
		return 1
	if _state['page'] == 'custom' and function.startswith('CG'):
		# (a pull down chosen, NOTIFY_LISTBOX_ITEM_SELECTED; a check box or its text clicked)
		if notify == 11 or (notify == 0 and function in ('CGVictory', 'CGOption', 'CGVictoryLabel', 'CGOptionLabel', 'CGMPOption', 'CGMPOptionLabel')):
			_customChanged(function, args[3])
			return 1
		return 0
	if notify != 0: # (NOTIFY_CLICKED; a pull down's or a table's choice needs nothing now)
		return 0
	screen = _screen()
	if function == 'MenuNew':
		_state['page'] = 'new'
	elif function == 'MenuCustom':
		_state['message'] = u''
		_state['page'] = 'custom'
	elif function in ('MenuRowsUp', 'MenuRowsDown'):
		_keepCustom()
		_state['customFirstRow'] = _state.get('customFirstRow', 0) + (function == 'MenuRowsUp' and -1 or 1)
	elif function == 'MenuCustomLaunch':
		_customLaunch()
		return 1
	elif function == 'MenuLoad':
		_state['page'] = 'load'
	elif function == 'MenuExit':
		_state['choice'] = ('exit',)
		return 1
	elif function == 'MenuOptions':
		# (the game's own options screen, as in a game)
		import CvScreensInterface
		CvScreensInterface.showOptionsScreen()
		return 1
	elif function == 'MenuMulti':
		_state['page'] = 'multi'
	elif function == 'MenuMods':
		_state['message'] = u''
		_state['page'] = 'mods'
	elif function == 'MenuModGo':
		for i, (folder, whyNot) in enumerate(_state['mods']):
			if screen.isRowSelected('MenuModList', i):
				if not whyNot:
					_state['choice'] = ('mod', folder.encode('utf-8'))
					return 1
				_state['modRow'] = i
				_state['message'] = _modName(folder) + u': ' + whyNot
		if not _state['message']:
			return 1
	elif function in ('MenuHostNew', 'MenuHostLoad'):
		_takePassword(screen)
		_state['humans'] = screen.getPullDownData('MenuHumans', screen.getSelectedPullDownID('MenuHumans'))
		_state['host'] = max(2, _state['humans'])
		# (a new game: the staging room's page, as the original's; the others choose in the room)
		_state['message'] = u''
		_state['page'] = 'custom' if function == 'MenuHostNew' else 'load'
	elif function == 'MenuWaitCopy':
		room = _state.get('room') or {}
		try:
			import oc4host
			oc4host.copy_text(room.get('address', u'').encode('utf-8'))
			room['copied'] = True
		except Exception:
			pass
	elif function == 'MenuWaitCancel':
		_state['choice'] = ('exit',)
	elif function == 'MenuWaitLaunch':
		_state['lobbyLaunch'] = True
		return 1
	elif function == 'MenuJoin':
		_takePassword(screen)
		_state['address'] = _u(screen.getEditBoxString('MenuAddress')).strip()
		if _state['address']:
			_keepAddress(_state['address'])
			_state['choice'] = ('join', _state['address'].encode('utf-8'))
		return 1
	elif function == 'MenuBack' and _state.get('roomEdit') and _state['page'] == 'custom':
		_roomEditCancel()
		return 1
	elif function == 'MenuWaitEdit':
		import copy
		_state['roomCustom'] = copy.deepcopy(_custom())
		_state['roomEdit'] = True
		_state['message'] = u''
		_state['page'] = 'custom'
	elif function == 'MenuBack':
		_state['message'] = u''
		_keepPicks()
		_keepCustom()
		_state['page'] = 'main'
	elif function == 'MenuLaunch':
		_launch()
		return 1
	elif function == 'MenuLoadGo':
		for i, s in enumerate(_state['saves']):
			if screen.isRowSelected('MenuSaves', i):
				_state['choice'] = ('load', _u(s[0]).encode('utf-8'), _state.get('host', 0))
				return 1
		return 1
	else:
		return 0
	_draw()
	return 1

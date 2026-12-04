## openciv4: the turn log (Ctrl+Tab, the button by the minimap).
##
## The original engine draws it itself: the active player's messages of the last turns (the
## game core keeps them, CvPlayer::getGameMessages, and drops the old ones), each with its
## date, the newest last. Here it is a screen on oc4screens' widgets; a click on a message
## that has a plot looks there. In a multiplayer game it is the chat too, as the original's: Tab
## opens it to write to the team, Shift+Tab to all; Enter (or Send) says the line.

import CvPythonExtensions as _cpe
import oc4host
import oc4screens

TURN_LOG = 31001 # its python file id (none of the game's screens has it)

_state = {'shown': False, 'messages': [], 'target': -2}

_CHAT_ALL, _CHAT_TEAM = -2, -3 # (ChatTargetTypes)


def _screen():
	return oc4screens.CyGInterfaceScreen('OpenCiv4TurnLog', TURN_LOG)


def isShown():
	return _state['shown']


def toggle():
	if _state['shown']:
		hide()
	else:
		show(None)


def hide():
	if _state['shown']:
		_state['shown'] = False
		oc4screens.reset(TURN_LOG)
		oc4screens.hide(TURN_LOG)


def show(target=None):
	"""(target: to whom the player writes from it, the game's chat controls; None: as it was)"""
	if target in (_CHAT_ALL, _CHAT_TEAM):
		_state['target'] = target
	_state['shown'] = True
	refresh()
	if target in (_CHAT_ALL, _CHAT_TEAM) and oc4host.is_multiplayer():
		oc4screens.focusEdit(TURN_LOG, 'TurnLogChatEdit')


def refresh():
	"""(again, when the game core says the log changed)"""
	if not _state['shown']:
		return
	screen = _screen()
	# (a line being typed stays as it is, and keeps the keys)
	typed = screen.getEditBoxString('TurnLogChatEdit') if screen._s.get('TurnLogChatEdit') is not None else u''
	typing = oc4screens.editFocused()
	oc4screens.reset(TURN_LOG)
	W, H = screen.getXResolution(), screen.getYResolution()
	screen.setDimensions(0, 0, W, H)
	screen.showScreen(_cpe.PopupStates.POPUPSTATE_IMMEDIATE, False)
	screen.setCloseOnEscape(True)
	x, y, w = 8, 64, min(640, W / 2)
	h = max(200, H - y - 250)
	chat = bool(oc4host.is_multiplayer())
	screen.addPanel('TurnLogPanel', u'', u'', True, False, x, y, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	title = _cpe.CyTranslator().getText('TXT_KEY_CHAT_LOG' if chat else 'TXT_KEY_EVENT_LOG', ())
	screen.setLabel('TurnLogTitle', 'Background', u'<font=3b>' + title + u'</font>', 1 << 2, x + w / 2, y + 10, 0,
		_cpe.FontTypes.TITLE_FONT, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.setText('TurnLogClose', 'Background', u'<font=2>X</font>', 1 << 1, x + w - 14, y + 8, 0, _cpe.FontTypes.TITLE_FONT,
		_cpe.WidgetTypes.WIDGET_GENERAL, -1, -1)
	screen.addListBoxGFC('TurnLogList', u'', x + 12, y + 40, w - 24, h - 52 - (38 if chat else 0), _cpe.TableStyles.TABLE_STYLE_STANDARD)
	if chat:
		# the line to say, to whom (a click changes it), and Send
		french = _cpe.CyGame().getCurrentLanguage() == 1
		to = (french and u'\xc0 tous' or u'To all') if _state['target'] == _CHAT_ALL else (french and u"\xc0 l'\xe9quipe" or u'To the team')
		screen.setButtonGFC('TurnLogChatTo', u'<font=2>' + to + u'</font>', '', x + 12, y + h - 46, 110, 28, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1,
			_cpe.ButtonStyles.BUTTON_STYLE_STANDARD)
		screen.addEditBoxGFC('TurnLogChatEdit', x + 128, y + h - 46, w - 128 - 112, 28, _cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.FontTypes.GAME_FONT)
		oc4screens.onEditEnter(TURN_LOG, 'TurnLogChatEdit', _say)
		screen.setButtonGFC('TurnLogChatSend', u'<font=2>' + (french and u'Envoyer' or u'Send') + u'</font>', '', x + w - 106, y + h - 46, 94, 28,
			_cpe.WidgetTypes.WIDGET_GENERAL, -1, -1, _cpe.ButtonStyles.BUTTON_STYLE_STANDARD)
		if typed:
			screen.setEditBoxString('TurnLogChatEdit', typed)
		if typing:
			oc4screens.focusEdit(TURN_LOG, 'TurnLogChatEdit')
	game = _cpe.CyGame()
	texts = _cpe.CyGameTextMgr()
	messages = oc4host.turnlog_messages()
	_state['messages'] = messages
	for i, (turn, text, px, py, kind) in enumerate(messages):
		date = texts.getDateStr(turn, False, game.getCalendar(), game.getStartYear(), game.getGameSpeedType())
		screen.appendListBoxString('TurnLogList', u'<color=180,180,180,255>%s:</color> %s' % (date, text), _cpe.WidgetTypes.WIDGET_GENERAL, i, -1,
			1 << 0)
	# (the newest, at the bottom, in view)
	w = screen._s.get('TurnLogList')
	if w is not None:
		w.offset = 1 << 30


def _say():
	"""The line typed: said to whom the log writes to."""
	screen = _screen()
	line = screen.getEditBoxString('TurnLogChatEdit')
	if line:
		oc4host.chat_send(line, _state['target'])
		screen.setEditBoxString('TurnLogChatEdit', u'')
		oc4screens.focusEdit(TURN_LOG, 'TurnLogChatEdit')


def handleInput(args):
	notify, data, function = args[0], args[1], args[5]
	if function == 'TurnLogClose' and notify == 0:
		hide()
		return 1
	if function == 'TurnLogChatSend' and notify == 0:
		_say()
		return 1
	if function == 'TurnLogChatTo' and notify == 0:
		_state['target'] = _CHAT_TEAM if _state['target'] == _CHAT_ALL else _CHAT_ALL
		refresh()
		return 1
	if function == 'TurnLogList' and notify == 11:
		messages = _state['messages']
		if 0 <= data < len(messages) and messages[data][2] >= 0:
			oc4host.turnlog_look(messages[data][2], messages[data][3])
		return 1
	return 0

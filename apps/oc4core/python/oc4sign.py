## openciv4: a sign's caption, as the original asks for it (Alt+S, then a plot).
##
## The original's sign is a caption on a plot for the player and its teammates to see. Here
## a small dialog over the game asks for it, the sign there already in it: OK (or Enter) puts
## it up for the team, an empty caption takes it away; Cancel (or Esc) leaves it as it was.
## The host (the program) shows it: ask.

import CvPythonExtensions as _cpe
import oc4host
import oc4screens

SIGN = 31004 # its python file id (none of the game's screens has it)

_state = {'x': -1, 'y': -1}


def _screen():
	return oc4screens.CyGInterfaceScreen('OpenCiv4Sign', SIGN)


def _t(key, fallback):
	try:
		text = _cpe.CyTranslator().getText(key, ())
		return text if text and text != key else fallback
	except Exception:
		return fallback


def _own(english, french):
	try:
		import oc4options
		return french if oc4options._language() == 1 else english
	except Exception:
		return english


def ask(x, y, caption):
	"""The caption for a sign on that plot (caption: the player's sign there, if any)."""
	_state['x'], _state['y'] = int(x), int(y)
	screen = _screen()
	oc4screens.reset(SIGN)
	W, H = screen.getXResolution(), screen.getYResolution()
	screen.setDimensions(0, 0, W, H)
	screen.showScreen(_cpe.PopupStates.POPUPSTATE_IMMEDIATE, False)
	screen.setCloseOnEscape(True)
	general = _cpe.WidgetTypes.WIDGET_GENERAL
	w, h = 460, 170
	px, py = (W - w) / 2, (H - h) / 2 - 80
	screen.addPanel('SignPanel', u'', u'', True, False, px, py, w, h, _cpe.PanelStyles.PANEL_STYLE_MAIN)
	screen.setLabel('SignTitle', 'Background', u'<font=3b>' + _t('TXT_KEY_ACTION_SIGN', u'Sign') + u'</font>', 1 << 2, px + w / 2, py + 14, 0,
		_cpe.FontTypes.TITLE_FONT, general, -1, -1)
	screen.addEditBoxGFC('SignEdit', px + 20, py + 56, w - 40, 30, general, -1, -1, _cpe.FontTypes.GAME_FONT)
	screen.setEditBoxMaxCharCount('SignEdit', 100, 100)
	if caption:
		screen.setEditBoxString('SignEdit', caption)
	oc4screens.onEditEnter(SIGN, 'SignEdit', _ok)
	oc4screens.focusEdit(SIGN, 'SignEdit')
	for name, text, bx in (('SignCancel', _own(u'Cancel', u'Annuler'), px + 20), ('SignOk', u'OK', px + w - 160)):
		screen.setButtonGFC(name, u'<font=3>' + text + u'</font>', '', bx, py + h - 56, 140, 36, general, -1, -1,
			_cpe.ButtonStyles.BUTTON_STYLE_STANDARD)


def _close():
	oc4screens.reset(SIGN)
	oc4screens.hide(SIGN)


def _ok():
	text = _screen().getEditBoxString('SignEdit')
	oc4host.sign_send(_state['x'], _state['y'], text.strip() if text else u'')
	_close()


def handleInput(args):
	notify, function = args[0], args[5]
	if notify != 0:
		return 0
	if function == 'SignOk':
		_ok()
		return 1
	if function == 'SignCancel':
		_close()
		return 1
	return 0

# oc4paths, for builds of openciv4 off Windows (run once at the start there; nothing on Windows).
# Mods' scripts name files the Windows way, "\" between folders and any case: Caveman2Cosmos's
# SystemPaths builds modDir + "\Assets\Config\init.xml". Where a path with a backslash does not
# exist as written, the file functions take it as Windows does: "\" as "/", each folder and file
# found whatever its case (a part that is not there, as for a file being created, stays as
# written). A path that exists as written, or has no backslash, is left alone.
import os
import stat as _st
import __builtin__

# (the functions as they were: the ones below are replaced, and os.path's call os.stat)
_stat = os.stat
_listdir = os.listdir


def _exists(path):
	try:
		_stat(path)
		return True
	except (OSError, TypeError, ValueError):
		return False


def _isdir(path):
	try:
		return _st.S_ISDIR(_stat(path).st_mode)
	except (OSError, TypeError, ValueError):
		return False


def _resolve(path):
	if not isinstance(path, basestring) or '\\' not in path or _exists(path):
		return path
	parts = path.replace('\\', '/').split('/')
	if path[:1] in ('\\', '/'):
		done = '/'
		parts = parts[1:]
	else:
		done = ''
	for i, part in enumerate(parts):
		if part in ('', '.'):
			continue
		here = done or '.'
		candidate = os.path.join(done, part) if done else part
		if part != '..' and not _exists(candidate) and _isdir(here):
			lower = part.lower()
			try:
				for name in _listdir(here):
					if name.lower() == lower:
						candidate = os.path.join(done, name) if done else name
						break
			except OSError:
				pass
		done = candidate
	return done or path


def _wrap(module, name, count=1):
	original = getattr(module, name)

	def wrapped(*args, **kwargs):
		args = list(args)
		for i in range(min(count, len(args))):
			args[i] = _resolve(args[i])
		return original(*args, **kwargs)
	wrapped.__name__ = name
	wrapped.__doc__ = original.__doc__
	setattr(module, name, wrapped)


_wrap(__builtin__, 'open')
for _name in ('exists', 'lexists', 'isfile', 'isdir', 'islink', 'getmtime', 'getatime', 'getctime', 'getsize'):
	_wrap(os.path, _name)
for _name in ('stat', 'lstat', 'listdir', 'mkdir', 'makedirs', 'remove', 'unlink', 'rmdir', 'access', 'chdir', 'utime'):
	_wrap(os, _name)
_wrap(os, 'rename', 2)

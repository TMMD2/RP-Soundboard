// src/UiSettings.h
// Settings that only belong to the new interface (favorites, recents, covers, view options).
// They live in their own ini file next to rp_soundboard.ini so the old config format stays untouched.

#pragma once

#include <QString>

#include "ConfigModel.h"

inline QString rpsbUiIniPath()
{
	QString p = ConfigModel::GetConfigPath();
	if (!p.isEmpty() && p.right(1) != "/" && p.right(1) != "\\")
		p += "/";
	return p + "rp_soundboard_ui.ini";
}

/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "sync-settings.hpp"

#include <QDialog>

class QCheckBox;
class QSpinBox;

namespace msync {

/* Minimal settings: a start delay, the manual-output stop policy and verbose
 * logging. Everything else lives in the dock. */
class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	SettingsDialog(const Preferences &prefs, QWidget *parent = nullptr);

	int StartDelaySeconds() const;
	bool StopManuallyStarted() const;
	bool VerboseLogging() const;

private:
	QSpinBox *delay_ = nullptr;
	QCheckBox *stopManual_ = nullptr;
	QCheckBox *verbose_ = nullptr;
};

} // namespace msync

/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QPointer>
#include <QWidget>

#include <string>
#include <vector>

class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;

namespace msync {

class SyncController;

/*
 * Optional dock (Docks -> Multistream Sync). Pure view: every action is
 * forwarded to SyncController, which keeps working when the dock is hidden
 * or closed. Uses stock Qt widgets without style sheets so the active OBS
 * theme (light or dark) applies automatically.
 */
class SyncDock : public QWidget {
	Q_OBJECT

public:
	explicit SyncDock(SyncController *controller, QWidget *parent = nullptr);

private:
	struct Row {
		std::string name;
		QCheckBox *check = nullptr;
		QLabel *status = nullptr;
	};

	void Rebuild();
	void UpdateView();
	void OpenSettings();

	QPointer<SyncController> controller_;
	QLabel *stateLabel_ = nullptr;
	QLabel *messageLabel_ = nullptr;
	QCheckBox *syncCheck_ = nullptr;
	QCheckBox *autoStartCheck_ = nullptr;
	QCheckBox *autoStopCheck_ = nullptr;
	QWidget *outputsBox_ = nullptr;
	QGridLayout *outputsLayout_ = nullptr;
	QLabel *emptyLabel_ = nullptr;
	QPushButton *refreshButton_ = nullptr;
	QPushButton *settingsButton_ = nullptr;
	std::vector<Row> rows_;
};

} // namespace msync

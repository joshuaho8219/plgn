/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "sync-dock.hpp"

#include "settings-dialog.hpp"
#include "state-names.hpp"
#include "sync-controller.hpp"

#include <obs-module.h>

#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace msync {

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

SyncDock::SyncDock(SyncController *controller, QWidget *parent) : QWidget(parent), controller_(controller)
{
	setObjectName(QStringLiteral("multistreamSyncDock"));
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(6);

	stateLabel_ = new QLabel(this);
	QFont f = stateLabel_->font();
	f.setBold(true);
	stateLabel_->setFont(f);
	root->addWidget(stateLabel_);

	messageLabel_ = new QLabel(this);
	messageLabel_->setWordWrap(true);
	messageLabel_->setTextFormat(Qt::PlainText); // output names are never rendered as rich text
	messageLabel_->setVisible(false);
	root->addWidget(messageLabel_);

	syncCheck_ = new QCheckBox(T("Dock.SyncEnabled"), this);
	syncCheck_->setToolTip(T("Dock.SyncEnabled.Tooltip"));
	autoStartCheck_ = new QCheckBox(T("Dock.AutoStart"), this);
	autoStopCheck_ = new QCheckBox(T("Dock.AutoStop"), this);
	root->addWidget(syncCheck_);
	auto *subOptions = new QVBoxLayout();
	subOptions->setContentsMargins(18, 0, 0, 0);
	subOptions->addWidget(autoStartCheck_);
	subOptions->addWidget(autoStopCheck_);
	root->addLayout(subOptions);

	auto *line = new QFrame(this);
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	root->addWidget(line);

	auto *outputsTitle = new QLabel(T("Dock.Outputs"), this);
	root->addWidget(outputsTitle);

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	outputsBox_ = new QWidget(scroll);
	outputsLayout_ = new QGridLayout(outputsBox_);
	outputsLayout_->setContentsMargins(0, 0, 0, 0);
	outputsLayout_->setColumnStretch(0, 1);
	scroll->setWidget(outputsBox_);
	root->addWidget(scroll, 1);

	emptyLabel_ = new QLabel(T("Dock.NoOutputs"), this);
	emptyLabel_->setWordWrap(true);
	emptyLabel_->setEnabled(false);
	root->addWidget(emptyLabel_);

	auto *buttons = new QHBoxLayout();
	refreshButton_ = new QPushButton(T("Dock.Refresh"), this);
	refreshButton_->setToolTip(T("Dock.Refresh.Tooltip"));
	settingsButton_ = new QPushButton(T("Dock.Settings"), this);
	buttons->addWidget(refreshButton_);
	buttons->addStretch(1);
	buttons->addWidget(settingsButton_);
	root->addLayout(buttons);

	connect(syncCheck_, &QCheckBox::toggled, this, [this](bool on) {
		if (controller_)
			controller_->SetSyncEnabled(on);
	});
	connect(autoStartCheck_, &QCheckBox::toggled, this, [this](bool on) {
		if (controller_)
			controller_->SetAutoStart(on);
	});
	connect(autoStopCheck_, &QCheckBox::toggled, this, [this](bool on) {
		if (controller_)
			controller_->SetAutoStop(on);
	});
	connect(refreshButton_, &QPushButton::clicked, this, [this]() {
		if (controller_)
			controller_->RefreshOutputs(true);
	});
	connect(settingsButton_, &QPushButton::clicked, this, &SyncDock::OpenSettings);
	if (controller_)
		connect(controller_, &SyncController::Changed, this, &SyncDock::UpdateView);

	UpdateView();
}

void SyncDock::Rebuild()
{
	/* Deferred deletion: Rebuild() can run from inside a row checkbox's own
	 * toggled() signal (deselecting a missing output removes its row). */
	for (auto &r : rows_) {
		for (QWidget *w : {static_cast<QWidget *>(r.check), static_cast<QWidget *>(r.status)}) {
			outputsLayout_->removeWidget(w);
			w->hide();
			w->deleteLater();
		}
	}
	rows_.clear();
	if (!controller_)
		return;

	int row = 0;
	for (const auto &o : controller_->Outputs()) {
		Row r;
		r.name = o.name;
		QString label = QString::fromStdString(o.name);
		label.replace(QStringLiteral("&"), QStringLiteral("&&")); // no accidental mnemonics
		if (o.vertical)
			label += QStringLiteral(" ") + T("Dock.VerticalSuffix");
		r.check = new QCheckBox(label, outputsBox_);
		r.status = new QLabel(outputsBox_);
		r.status->setTextFormat(Qt::PlainText);
		r.status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		const std::string name = o.name;
		connect(r.check, &QCheckBox::toggled, this, [this, name](bool on) {
			if (controller_)
				controller_->SetOutputSelected(name, on);
		});
		outputsLayout_->addWidget(r.check, row, 0);
		outputsLayout_->addWidget(r.status, row, 1);
		rows_.push_back(r);
		row++;
	}
}

void SyncDock::UpdateView()
{
	if (!controller_)
		return;

	const auto &prefs = controller_->Prefs();
	const QSignalBlocker b1(syncCheck_), b2(autoStartCheck_), b3(autoStopCheck_);
	syncCheck_->setChecked(prefs.syncEnabled);
	autoStartCheck_->setChecked(prefs.autoStart);
	autoStopCheck_->setChecked(prefs.autoStop);
	autoStartCheck_->setEnabled(prefs.syncEnabled);
	autoStopCheck_->setEnabled(prefs.syncEnabled);

	stateLabel_->setText(T("Dock.State").arg(QString::fromUtf8(SessionStateText(controller_->State()))));
	const QString msg = controller_->StatusMessage();
	messageLabel_->setText(msg);
	messageLabel_->setVisible(!msg.isEmpty());

	const auto outputs = controller_->Outputs();
	bool same = outputs.size() == rows_.size();
	for (size_t i = 0; same && i < outputs.size(); i++)
		same = outputs[i].name == rows_[i].name;
	if (!same)
		Rebuild();

	for (size_t i = 0; i < outputs.size() && i < rows_.size(); i++) {
		const auto &o = outputs[i];
		Row &r = rows_[i];
		const QSignalBlocker blocker(r.check);
		r.check->setChecked(o.selected);
		r.status->setText(QString::fromUtf8(OutputStateText(o.state)));
		QString tip = QString::fromUtf8(OutputStateText(o.state));
		if (!o.detail.empty())
			tip += QStringLiteral(": ") + QString::fromStdString(o.detail);
		r.status->setToolTip(tip);
		r.check->setToolTip(tip);
	}
	emptyLabel_->setVisible(outputs.empty());
}

void SyncDock::OpenSettings()
{
	if (!controller_)
		return;
	SettingsDialog dlg(controller_->Prefs(), this);
	if (dlg.exec() == QDialog::Accepted && controller_)
		controller_->SetAdvanced(dlg.StartDelaySeconds(), dlg.StopManuallyStarted(), dlg.VerboseLogging());
}

} // namespace msync

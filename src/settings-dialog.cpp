/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "settings-dialog.hpp"

#include <obs-module.h>
#include <plugin-support.h>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

namespace msync {

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

SettingsDialog::SettingsDialog(const Preferences &prefs, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(T("Settings.Title"));
	auto *root = new QVBoxLayout(this);
	auto *form = new QFormLayout();

	delay_ = new QSpinBox(this);
	delay_->setRange(0, SyncSettings::kMaxStartDelaySeconds);
	delay_->setSuffix(T("Settings.Seconds"));
	delay_->setValue(prefs.startDelaySeconds);
	delay_->setToolTip(T("Settings.StartDelay.Tooltip"));
	form->addRow(T("Settings.StartDelay"), delay_);
	root->addLayout(form);

	stopManual_ = new QCheckBox(T("Settings.StopManual"), this);
	stopManual_->setChecked(prefs.stopManuallyStarted);
	stopManual_->setToolTip(T("Settings.StopManual.Tooltip"));
	root->addWidget(stopManual_);

	verbose_ = new QCheckBox(T("Settings.Verbose"), this);
	verbose_->setChecked(prefs.verboseLogging);
	root->addWidget(verbose_);

	auto *about = new QLabel(T("Settings.About").arg(QString::fromUtf8(PLUGIN_VERSION)), this);
	about->setWordWrap(true);
	about->setTextFormat(Qt::PlainText);
	about->setEnabled(false);
	root->addWidget(about);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	root->addWidget(buttons);
}

int SettingsDialog::StartDelaySeconds() const
{
	return delay_->value();
}

bool SettingsDialog::StopManuallyStarted() const
{
	return stopManual_->isChecked();
}

bool SettingsDialog::VerboseLogging() const
{
	return verbose_->isChecked();
}

} // namespace msync

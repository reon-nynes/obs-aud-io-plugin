#include "aud-io-track-dialog.hpp"
#include "aud-io-track-router.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace obs_aud_io {

TrackRouterDialog::TrackRouterDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(QString::fromUtf8(obs_module_text("AudIo.Tracks.DialogTitle")));
    setMinimumWidth(520);

    auto *root = new QVBoxLayout(this);
    auto *grid = new QGridLayout();

    grid->addWidget(new QLabel(QString::fromUtf8(obs_module_text("AudIo.Tracks.Enable"))), 0, 0);
    grid->addWidget(new QLabel(QString::fromUtf8(obs_module_text("AudIo.Tracks.Track"))), 0, 1);
    grid->addWidget(
        new QLabel(QString::fromUtf8(obs_module_text("AudIo.Tracks.RequestedName"))), 0, 2);
    grid->addWidget(
        new QLabel(QString::fromUtf8(obs_module_text("AudIo.Tracks.ActiveName"))), 0, 3);

    for (size_t i = 0; i < kNumObsTracks; ++i) {
        const int row = static_cast<int>(i) + 1;
        rows_[i].enabled = new QCheckBox(this);
        rows_[i].name_edit = new QLineEdit(this);
        rows_[i].active_label = new QLabel(this);
        rows_[i].active_label->setTextInteractionFlags(Qt::TextSelectableByMouse);

        grid->addWidget(rows_[i].enabled, row, 0, Qt::AlignCenter);
        grid->addWidget(new QLabel(QString("Track %1").arg(i + 1), this), row, 1);
        grid->addWidget(rows_[i].name_edit, row, 2);
        grid->addWidget(rows_[i].active_label, row, 3);
    }

    root->addLayout(grid);

    auto *buttons = new QDialogButtonBox(this);
    auto *apply_btn =
        buttons->addButton(QString::fromUtf8(obs_module_text("AudIo.Tracks.Apply")),
                           QDialogButtonBox::ApplyRole);
    auto *close_btn =
        buttons->addButton(QString::fromUtf8(obs_module_text("AudIo.Tracks.Close")),
                           QDialogButtonBox::RejectRole);

    connect(apply_btn, &QPushButton::clicked, this, &TrackRouterDialog::on_apply);
    connect(close_btn, &QPushButton::clicked, this, &QDialog::reject);

    root->addWidget(buttons);

    refresh_from_router();
}

void TrackRouterDialog::refresh_from_router() {
    const auto configs = TrackRouter::instance().get_configs();
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        rows_[i].enabled->setChecked(configs[i].enabled);
        rows_[i].name_edit->setText(QString::fromUtf8(configs[i].requested_name.c_str()));
        rows_[i].active_label->setText(
            configs[i].assigned_name.empty()
                ? QStringLiteral("-")
                : QString::fromUtf8(configs[i].assigned_name.c_str()));
    }
}

void TrackRouterDialog::on_apply() {
    std::array<TrackConfig, kNumObsTracks> configs{};
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        configs[i].enabled = rows_[i].enabled->isChecked();
        configs[i].requested_name = rows_[i].name_edit->text().toUtf8().toStdString();
    }
    TrackRouter::instance().apply_and_save(configs);
    refresh_from_router();
}

void show_track_router_dialog() {
    static QPointer<TrackRouterDialog> dialog;
    if (!dialog) {
        auto *main_win = static_cast<QWidget *>(obs_frontend_get_main_window());
        dialog = new TrackRouterDialog(main_win);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

} // namespace obs_aud_io

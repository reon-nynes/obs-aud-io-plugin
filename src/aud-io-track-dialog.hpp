#pragma once

#include <QDialog>
#include <array>

class QCheckBox;
class QLabel;
class QLineEdit;

namespace obs_aud_io {

class TrackRouterDialog : public QDialog {
    Q_OBJECT

public:
    explicit TrackRouterDialog(QWidget *parent = nullptr);

private slots:
    void on_apply();

private:
    void refresh_from_router();

    struct RowWidgets {
        QCheckBox *enabled = nullptr;
        QLineEdit *name_edit = nullptr;
        QLabel *active_label = nullptr;
    };

    std::array<RowWidgets, 6> rows_{};
};

void show_track_router_dialog();

} // namespace obs_aud_io

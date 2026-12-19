// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#pragma once
#include <QAbstractButton>
#include <QDialog>
#include <QVariantAnimation>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QScrollArea;

namespace lens {
class VersionButton final : public QAbstractButton {
    QVariantAnimation pulse;
    bool ready=false, reducedMotion=false;
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool event(QEvent *) override;
public:
    explicit VersionButton(QWidget *owner);
    QSize sizeHint() const override;
    void setReady(bool value);
    void setReducedMotion(bool value);
    void refreshMotion();
};

class UpdateDialog final : public QDialog {
    QScrollArea *scroll;
    QLabel *mark;
    void reject() override;
public:
    explicit UpdateDialog(QWidget *owner);
    void fit();
    QLabel *title,*description,*warning,*privacy;
    QProgressBar *progress;
    QWidget *preferences;
    QCheckBox *automatic,*previews;
    QComboBox *interval,*versions;
    QPushButton *dismiss,*check,*install,*releases,*enable,*manual,*choose,*refresh,*prepare;
    bool installing=false;
};

QDialog *updateResult(QWidget *owner,const QString &result);
void fitResult(QDialog *dialog);
}

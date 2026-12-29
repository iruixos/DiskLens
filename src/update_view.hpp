// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#pragma once
#include <QAbstractButton>
#include <QDialog>
#include <QJsonObject>
#include <QVariantAnimation>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QScrollArea;
class QStandardItemModel;

namespace lens {
class VersionButton final : public QAbstractButton {
    QVariantAnimation pulse;
    QString target,transfer;
    int percent=-1;
    bool ready=false, reducedMotion=false;
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool event(QEvent *) override;
public:
    explicit VersionButton(QWidget *owner);
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;
    void setStatus(bool ready,const QString &build={},int progress=-1);
    void setReducedMotion(bool value);
    void refreshMotion();
};

class UpdateDialog final : public QDialog {
    QScrollArea *scroll;
    QLabel *mark;
    QStandardItemModel *versionModel;
    void reject() override;
public:
    explicit UpdateDialog(QWidget *owner);
    struct VersionChoice { QString name; QJsonObject offer; QString publishedAt={}; };
    void setVersions(const QList<VersionChoice> &choices);
    void fit();
    QLabel *title,*description,*warning,*privacy;
    QProgressBar *progress;
    QWidget *preferences;
    QCheckBox *automatic,*previews,*hold;
    QComboBox *pause;
    void updatePause(const QJsonObject &policy);
    QComboBox *interval,*versions;
    QPushButton *dismiss,*check,*install,*releases,*enable,*manual,*choose,*refresh,*prepare;
    bool installing=false;
};

QDialog *updateResult(QWidget *owner,const QString &result);
void fitResult(QDialog *dialog);
}

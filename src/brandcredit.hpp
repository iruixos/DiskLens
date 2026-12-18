// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#pragma once

#include <QAbstractButton>
#include <QVariantAnimation>

namespace lens {

bool allowsMotion(const QWidget &widget);

class BrandCredit : public QAbstractButton {
public:
    explicit BrandCredit(QWidget *parent = nullptr);
    void setReducedMotion(bool value);
    QSize sizeHint() const override;

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void animateLid();

    QVariantAnimation lid_, inside_;
    bool hovered_ = false, reducedMotion_ = false;
};

}

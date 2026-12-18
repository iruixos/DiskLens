#pragma once
#include "preference.hpp"
#include <QWidget>

namespace lens {
QPixmap themePreview(Theme id,QSize size,qreal scale);

class BrandHeader : public QWidget {
    QPixmap banner;
    Theme variant=Theme::Count;
    void renderBanner();
    QString adminBadge;
public:
    BrandHeader();
    void fit(int height);
    void setAdminBadge(const QString &text);
    void paintEvent(QPaintEvent *) override;
};
}

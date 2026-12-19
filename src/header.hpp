#pragma once
#include "preference.hpp"
#include <QWidget>

namespace lens {
// Paint on a transparent canvas so the artwork can fade into the background.
void paintHeaderArtwork(QPainter &p,QSize size,Theme id,int reserved,bool admin);
QPixmap themePreview(Theme id,QSize size,qreal scale);

class BrandHeader : public QWidget {
    QPixmap banner;
    QColor highlight;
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

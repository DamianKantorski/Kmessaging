// Windows' own look, with what it draws wrong for our controls set right. In
// Qt Quick (qqc2-desktop-style asks this style to paint) Windows 11's selected
// row stays pale under the white text of a selected one, and a checked radio
// button or box is white on white: these three are drawn here, in the
// palette's highlight. The skins use Fusion, which needs none of it.
#pragma once

#include <QPainter>
#include <QProxyStyle>
#include <QStyleOption>

class WindowsStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *p, const QWidget *widget) const override
    {
        const bool row = element == PE_PanelItemViewItem && option->state & State_Selected;
        const bool radio = element == PE_IndicatorRadioButton && option->state & State_On;
        const bool box = element == PE_IndicatorCheckBox && option->state & State_On;
        // (widgets, like Qt's own dialogs, are drawn well)
        if (widget || !(row || radio || box)) {
            QProxyStyle::drawPrimitive(element, option, p, widget);
            return;
        }
        QColor back = option->palette.color(QPalette::Highlight);
        if (!(option->state & State_Enabled))
            back.setAlphaF(0.4f);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(back);
        if (row) {
            p->drawRoundedRect(option->rect, 4, 4);
            p->restore();
            return;
        }
        const qreal side = std::min(option->rect.width(), option->rect.height()) - 1;
        QRectF r(0, 0, side, side);
        r.moveCenter(QRectF(option->rect).center());
        const QColor mark = option->palette.color(QPalette::HighlightedText);
        if (radio) {
            p->drawEllipse(r);
            p->setBrush(mark);
            p->drawEllipse(r.center(), side * 0.22, side * 0.22);
        } else {
            p->drawRoundedRect(r, side * 0.2, side * 0.2);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(mark, side * 0.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPolyline(QPolygonF{r.topLeft() + QPointF(side * 0.26, side * 0.52), r.topLeft() + QPointF(side * 0.43, side * 0.68),
                                      r.topLeft() + QPointF(side * 0.75, side * 0.34)});
        }
        p->restore();
    }
};

#include "xinchuang/ui/TitleBar.hpp"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRect>
#include <QString>

#include "xinchuang/ui/IconFactory.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

constexpr int kButtonSize = 44;   // 命中区 44×44
constexpr int kIconSize = 16;     // 图标 16（设计稿实测）
constexpr int kRightMargin = 8;   // 关闭按钮贴近右缘 8px
constexpr int kTitleLeftPadding = 24;

}  // namespace

TitleBar::TitleBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("titleBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    setFixedHeight(Theme::tokens().titleBarHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // 标题栏上的按钮由本控件自绘并向 FramelessWindow 发信号，不参与窗口拖动。
}

void TitleBar::setTitle(const QString& text) {
    title_ = text;
    update();
}

void TitleBar::setMaximizedState(bool maximized) {
    if (maximized_ == maximized) {
        return;
    }
    maximized_ = maximized;
    update();
}

QRect TitleBar::buttonRect(int index) const {
    const int base = width() - kRightMargin - kButtonSize * (3 - index);
    return QRect(base, 0, kButtonSize, height());
}

int TitleBar::buttonAt(const QPoint& pos) const {
    for (int index = 0; index < 3; ++index) {
        if (buttonRect(index).contains(pos)) {
            return index;
        }
    }
    return -1;
}

void TitleBar::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    const ThemeTokens& tokens = Theme::tokens();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), tokens.bgTitleBar);

    // 标题：左内边距 24、字号 15、垂直居中。
    QFont titleFont = font();
    titleFont.setPixelSize(tokens.fontSizeTitle);
    titleFont.setBold(false);
    painter.setFont(titleFont);
    painter.setPen(tokens.textPrimary);
    const QRect titleRect(kTitleLeftPadding, 0, width() - kRightMargin - kButtonSize * 3 -
                                                    kTitleLeftPadding,
                          height());
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, title_);

    // 三个窗口按钮：hover 底色（关闭按钮用品牌红）。
    for (int index = 0; index < 3; ++index) {
        const QRect rect = buttonRect(index);
        if (index == hoverIndex_ || index == pressedIndex_) {
            const QColor background =
                (index == 2) ? tokens.closeHover
                             : (index == pressedIndex_ ? tokens.btnPillHover : tokens.btnPill);
            painter.fillRect(rect, background);
        }
        const QColor iconColor =
            (index == hoverIndex_ || index == pressedIndex_) ? tokens.iconHover
                                                            : tokens.iconIdle;
        Glyph glyph = Glyph::WinMinimize;
        if (index == 1) {
            glyph = maximized_ ? Glyph::WinRestore : Glyph::WinMaximize;
        } else if (index == 2) {
            glyph = Glyph::WinClose;
        }
        const QRectF iconBox(rect.center().x() - kIconSize * 0.5,
                             rect.center().y() - kIconSize * 0.5, kIconSize, kIconSize);
        IconFactory::paintGlyph(painter, glyph, iconBox, iconColor);
    }
}

void TitleBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const int index = buttonAt(event->pos());
    if (index >= 0) {
        pressedIndex_ = index;
        update();
        return;
    }
    // 空白区：交给 FramelessWindow 计算拖动偏移（自己算差值，
    // Qt 5.9.5 无 startSystemMove）。
    emit dragRequested(event->globalPos());
    QWidget::mousePressEvent(event);
}

void TitleBar::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const int index = buttonAt(event->pos());
    const int pressed = pressedIndex_;
    pressedIndex_ = -1;
    update();
    if (index >= 0 && index == pressed) {
        if (index == 0) {
            emit minimizeRequested();
        } else if (index == 1) {
            emit maximizeRequested();
        } else {
            emit closeRequested();
        }
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && buttonAt(event->pos()) < 0) {
        emit maximizeRequested();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void TitleBar::mouseMoveEvent(QMouseEvent* event) {
    const int index = buttonAt(event->pos());
    if (index != hoverIndex_) {
        hoverIndex_ = index;
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void TitleBar::leaveEvent(QEvent* event) {
    if (hoverIndex_ != -1) {
        hoverIndex_ = -1;
        update();
    }
    QWidget::leaveEvent(event);
}

}  // namespace xc::ui

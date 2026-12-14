#include "xinchuang/ui/PlaylistItemDelegate.hpp"

#include <QAbstractItemView>
#include <QFont>
#include <QFontMetrics>
#include <QModelIndex>
#include <QPainter>
#include <QRectF>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QVariant>
#include <QWidget>

#include <algorithm>

#include "xinchuang/ui/IconFactory.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

constexpr int kVerticalInset = 3;   // 上下各留 3，条目视觉高 = itemHeight
constexpr int kTextLeftPadding = 14;
constexpr int kIconSize = 18;
constexpr int kIconTextGap = 10;
// 0.7.0：条目右侧「×」删除按钮。固定占位（不随 hover 变化），
// 否则文字会在鼠标移入移出时反复重排、整行抖动。
constexpr int kRemoveButtonSize = 20;
constexpr int kRemoveButtonRightPadding = 10;
constexpr int kRemoveButtonTextGap = 6;

}  // namespace

PlaylistItemDelegate::PlaylistItemDelegate(QObject* parent)
    : QStyledItemDelegate(parent) {}

void PlaylistItemDelegate::setPlayingPath(const QString& path) {
    playingPath_ = path;
}

void PlaylistItemDelegate::setSelectedPath(const QString& path) {
    selectedPath_ = path;
}

void PlaylistItemDelegate::setRemoveHotPath(const QString& path) {
    removeHotPath_ = path;
}

QRect PlaylistItemDelegate::removeButtonRect(const QRect& optionRect) {
    // 与 paint() 里的 itemRect 用同一套内缩，保证"画在哪"和"点哪生效"完全一致。
    const QRect itemRect = optionRect.adjusted(0, kVerticalInset, 0, -kVerticalInset);
    const int x = itemRect.right() - kRemoveButtonRightPadding - kRemoveButtonSize + 1;
    const int y = itemRect.center().y() - kRemoveButtonSize / 2;
    return QRect(x, y, kRemoveButtonSize, kRemoveButtonSize);
}

QSize PlaylistItemDelegate::sizeHint(const QStyleOptionViewItem& option,
                                     const QModelIndex& index) const {
    Q_UNUSED(option);
    Q_UNUSED(index);
    const ThemeTokens& tokens = Theme::tokens();
    return QSize(120, tokens.itemHeight + tokens.itemSpacing + kVerticalInset * 2);
}

void PlaylistItemDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                 const QModelIndex& index) const {
    if (painter == nullptr || !index.isValid()) {
        return;
    }
    const ThemeTokens& tokens = Theme::tokens();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QString path = index.data(Qt::UserRole).toString();
    const bool active = !playingPath_.isEmpty() && path == playingPath_;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool keyboardSelected = !selectedPath_.isEmpty() && path == selectedPath_;
    const bool removeHot = !removeHotPath_.isEmpty() && path == removeHotPath_;

    // 条目底：上下各缩进 3，视觉高度 = itemHeight（44），圆角 8。
    const QRectF itemRect = QRectF(option.rect).adjusted(0.0, kVerticalInset, 0.0,
                                                         -kVerticalInset);
    QColor background = tokens.bgItem;
    if (active) {
        background = tokens.bgItemActive;
    } else if (hovered) {
        background = tokens.bgItemHover;
    }
    painter->setPen(Qt::NoPen);
    painter->setBrush(background);
    painter->drawRoundedRect(itemRect, tokens.itemRadius, tokens.itemRadius);

    if (keyboardSelected && !active) {
        QPen outline(QColor(0x4A, 0x4A, 0x4C));
        outline.setWidth(1);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(outline);
        painter->drawRoundedRect(itemRect.adjusted(0.5, 0.5, -0.5, -0.5), tokens.itemRadius,
                                 tokens.itemRadius);
    }

    const QColor iconColor = active ? tokens.textItemActive : tokens.iconIdle;
    const QRectF iconBox(itemRect.left() + kTextLeftPadding,
                         itemRect.center().y() - kIconSize * 0.5, kIconSize, kIconSize);
    IconFactory::paintGlyph(*painter, Glyph::FileEntry, iconBox, iconColor);

    // 文字：单行、中部省略（文件名两端信息量最大）。
    // 右侧固定让出「×」按钮的位置，按钮不显示时文字也不会跳动。
    const int textLeft = static_cast<int>(iconBox.right()) + kIconTextGap;
    const int removeLeft = removeButtonRect(option.rect).left() - kRemoveButtonTextGap;
    const int textRight = std::min(static_cast<int>(itemRect.right()) - kTextLeftPadding,
                                   removeLeft);
    QRect textRect(textLeft, static_cast<int>(itemRect.top()),
                   std::max(0, textRight - textLeft), static_cast<int>(itemRect.height()));

    QFont textFont = option.font;
    textFont.setPixelSize(tokens.fontSizeBody);
    painter->setFont(textFont);
    QFontMetrics metrics(textFont);
    const QString text = index.data(Qt::DisplayRole).toString();
    const QString elided = metrics.elidedText(text, Qt::ElideMiddle, textRect.width());
    painter->setPen(active ? tokens.textItemActive : tokens.textItem);
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

    // 「×」删除按钮：只有鼠标悬停该条目（或正压在按钮上）时才画，
    // 平时不出现，避免列表显得杂乱。
    if (hovered || removeHot) {
        const QRect removeRect = removeButtonRect(option.rect);
        if (removeHot) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(active ? tokens.btnPillHover : tokens.btnPill);
            painter->drawRoundedRect(QRectF(removeRect), tokens.itemRadius / 2.0,
                                     tokens.itemRadius / 2.0);
        }
        const QColor removeColor = removeHot ? tokens.iconHover
                                            : (active ? tokens.textItemActive
                                                      : tokens.iconIdle);
        const qreal glyphSide = static_cast<qreal>(kRemoveButtonSize) * 0.62;
        const QRectF glyphBox(removeRect.center().x() - glyphSide * 0.5,
                              removeRect.center().y() - glyphSide * 0.5, glyphSide,
                              glyphSide);
        IconFactory::paintGlyph(*painter, Glyph::Remove, glyphBox, removeColor);
    }

    painter->restore();
}

}  // namespace xc::ui

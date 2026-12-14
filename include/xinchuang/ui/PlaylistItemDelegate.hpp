#pragma once

#include <QString>
#include <QStyledItemDelegate>

namespace xc::ui {

// 播放列表条目自绘代理。
//
// 为什么不用 QSS：Qt 5.9 下 QListWidget::item 的圆角由 style 计算，图标+文字内边距
// 无法精确控制，也无法表达「当前播放项用浅色底 + 深色字」这种与 selection 解耦的状态。
//
// 状态语义：
//   * playingPath：正在播放的条目 —— 浅色底 #CFCFD1 + 深色字（不随键盘焦点改变）；
//   * selectedPath：键盘/鼠标光标所在条目 —— 轻描边，不填充（避免"高亮跟着光标走"）；
//   * removeHotPath：鼠标正压在哪个条目的「×」删除按钮上（0.7.0 新增）。
//
// 0.7.0：条目右侧固定留出「×」删除按钮的位置（文字省略区相应收窄），
// 鼠标悬停条目时按钮才显示，鼠标压到按钮上时按钮提亮。
// 命中判定由 PlaylistWidget 调用 removeButtonRect() 完成 —— 绘制与命中共用同一份几何，
// 避免「画的位置」与「点得中的位置」不一致。
class PlaylistItemDelegate : public QStyledItemDelegate {
public:
    explicit PlaylistItemDelegate(QObject* parent = nullptr);

    void setPlayingPath(const QString& path);
    QString playingPath() const { return playingPath_; }
    void setSelectedPath(const QString& path);
    void setRemoveHotPath(const QString& path);

    // 「×」按钮在条目坐标系里的矩形（option.rect 即 QListWidget::visualItemRect 的结果）。
    // 静态方法：PlaylistWidget 的命中检测不需要 delegate 实例也能算。
    static QRect removeButtonRect(const QRect& optionRect);

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

private:
    QString playingPath_;
    QString selectedPath_;
    QString removeHotPath_;
};

}  // namespace xc::ui

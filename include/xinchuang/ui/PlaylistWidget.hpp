#pragma once

#include <QListWidget>
#include <QString>
#include <QStringList>

#include <functional>

namespace xc::ui {

class PlaylistItemDelegate;

// 播放列表：支持拖拽入列、增删、激活切换，全部通过回调解耦。
// 继承 QListWidget 不变（保住 tests/qt/dnd_probe.cpp 的 findChild 定位与拖放行为），
// 只是把条目外观交给 PlaylistItemDelegate 自绘。
//
// 0.7.0：补齐「纯鼠标可达」的删除入口。此前只有键盘 Delete 键能删条目，
// 界面上找不到任何鼠标入口，用户反馈「添加了视频不能删除」：
//   ① 右键上下文菜单：「从播放列表移除」（支持多选）/「清空播放列表」；
//   ② 条目 hover 时右侧出现的「×」按钮（delegate 自绘 + 本类命中处理）；
//   ③ 侧栏头部的「删除所选」图标按钮（SidePanel 发信号，由 MainWindow 调 removeSelected）。
// 删除一律通过 itemsRemovedCallback_ 通知上层：删掉的若是正在播放的条目，
// MainWindow 会走既有停止路径清空画面与当前媒体，避免高亮与播放状态悬空。
class PlaylistWidget : public QListWidget {
public:
    explicit PlaylistWidget(QWidget* parent = nullptr);

    void addFiles(const QStringList& paths);
    // 删除当前选中的条目（键盘 Delete / 侧栏「删除所选」/ 右键菜单共用同一条路径）。
    void removeCurrent();
    // 0.7.0：语义化别名，供侧栏按钮与右键菜单调用（行为与 removeCurrent 完全一致）。
    void removeSelected();
    // 0.7.0：清空整张列表（同样会通过 itemsRemovedCallback_ 通知上层）。
    void clearAll();

    // 条目显示：真实文件名；完整路径存在 Qt::UserRole（双击激活用）。
    QString pathOfItem(int row) const;

    void setActivateCallback(std::function<void(const QString&)> callback);
    // 拖放落点回调：返回 true 表示上层已处理（入列/起播），false 表示放弃该次拖放。
    // 0.5.2 起列表自身不再直接入列，统一交给 MainWindow::handleDroppedPaths，
    // 保证"拖到列表"与"拖到画面区"走完全相同的过滤/展开/起播逻辑。
    void setFilesDroppedCallback(std::function<bool(const QStringList&)> callback);
    // 0.7.0：删除通知。参数是「被删掉的路径列表」——上层据此判断
    // 正在播放的媒体是否被删，从而决定是否停播并清空当前媒体。
    void setItemsRemovedCallback(std::function<void(const QStringList&)> callback);

    // ---- 0.6.0 新增：当前播放项的高亮与顺序切换 ----
    void setPlayingPath(const QString& path);
    QString playingPath() const;
    // 返回 true 表示选中项确实发生了变化（供 MainWindow 决定是否起播）。
    bool selectNext();
    bool selectPrev();

protected:
    void dragEnterEvent(class QDragEnterEvent* event) override;
    void dropEvent(class QDropEvent* event) override;
    void keyPressEvent(class QKeyEvent* event) override;
    // 0.7.0：右键菜单 + 条目右侧「×」按钮的命中处理。
    void contextMenuEvent(class QContextMenuEvent* event) override;
    void mousePressEvent(class QMouseEvent* event) override;
    void mouseMoveEvent(class QMouseEvent* event) override;
    void leaveEvent(class QEvent* event) override;
    // 视口事件过滤：鼠标离开视口时清掉「×」热态、并在视口上就地弹右键菜单
    // （不依赖 QAbstractItemView 是否把这两类事件转发给视图自身）。
    bool eventFilter(class QObject* watched, class QEvent* event) override;

private:
    void syncDelegate();
    QString pathAtRow(int row) const;
    // 统一删除实现：先收集路径再销毁条目，最后清掉悬空的高亮状态并通知上层。
    void removeItems(const QList<QListWidgetItem*>& items);
    // 鼠标位置是否压在某个条目的「×」按钮上；命中时返回该条目，否则返回 nullptr。
    QListWidgetItem* removeButtonItemAt(const QPoint& viewportPos) const;
    void updateRemoveHotState(const QPoint& viewportPos);

    std::function<void(const QString&)> activateCallback_;
    std::function<bool(const QStringList&)> filesDroppedCallback_;
    std::function<void(const QStringList&)> itemsRemovedCallback_;
    PlaylistItemDelegate* delegate_{nullptr};
    QString playingPath_;
    QString selectedPath_;
    QString removeHotPath_;
};

}  // namespace xc::ui

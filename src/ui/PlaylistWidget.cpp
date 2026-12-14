#include "xinchuang/ui/PlaylistWidget.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QKeyEvent>
#include <QList>
#include <QListWidgetItem>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QObject>
#include <QPoint>
#include <QScrollBar>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <Qt>

#include <utility>

#include "xinchuang/ui/PlaylistItemDelegate.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {

PlaylistWidget::PlaylistWidget(QWidget* parent) : QListWidget(parent) {
    setAcceptDrops(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragDropMode(QAbstractItemView::DropOnly);
    setAlternatingRowColors(false);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setUniformItemSizes(true);
    setSpacing(0);
    // 鼠标悬停高亮需要鼠标跟踪（delegate 依据 State_MouseOver 提亮）；
    // 0.7.0 起还要靠 MouseMove 判断鼠标是否压在「×」删除按钮上。
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setAutoScrollMargin(24);
    // 右键菜单由本类自己弹，禁掉 QListWidget 的默认菜单（默认菜单会吞掉我们的事件）。
    setContextMenuPolicy(Qt::DefaultContextMenu);
    // 鼠标事件与右键菜单都发生在 viewport 上：在这里挂过滤器，
    // 离开视口时能可靠清掉「×」热态，右键菜单也不依赖视图层的转发。
    viewport()->installEventFilter(this);

    auto* delegate = new PlaylistItemDelegate(this);
    delegate_ = delegate;
    setItemDelegate(delegate);

    connect(this, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) {
                if (activateCallback_ && item != nullptr) {
                    const QString path = item->data(Qt::UserRole).toString();
                    activateCallback_(path.isEmpty() ? item->text() : path);
                }
            });
    // 键盘切换光标时同步 delegate 的"轻描边"状态。
    connect(this, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                selectedPath_ = current != nullptr
                                    ? current->data(Qt::UserRole).toString()
                                    : QString();
                syncDelegate();
            });
}

void PlaylistWidget::syncDelegate() {
    if (delegate_ == nullptr) {
        return;
    }
    delegate_->setPlayingPath(playingPath_);
    delegate_->setSelectedPath(selectedPath_);
    delegate_->setRemoveHotPath(removeHotPath_);
    viewport()->update();
}

QString PlaylistWidget::pathAtRow(int row) const {
    if (row < 0 || row >= count()) {
        return QString();
    }
    const QListWidgetItem* item = this->item(row);
    if (item == nullptr) {
        return QString();
    }
    const QString path = item->data(Qt::UserRole).toString();
    return path.isEmpty() ? item->text() : path;
}

QString PlaylistWidget::pathOfItem(int row) const { return pathAtRow(row); }

void PlaylistWidget::addFiles(const QStringList& paths) {
    for (const QString& path : paths) {
        if (path.isEmpty()) {
            continue;
        }
        const QFileInfo info(path);
        const QString absolute =
            info.exists() ? info.absoluteFilePath() : path;
        bool exists = false;
        for (int row = 0; row < count(); ++row) {
            if (pathAtRow(row) == absolute) {
                exists = true;
                break;
            }
        }
        if (exists) {
            continue;
        }
        auto* item = new QListWidgetItem(this);
        // 显示真实文件名；设计稿里的「文件 01/02/03」只是示例占位，不入代码。
        const QString name = info.fileName().isEmpty() ? absolute : info.fileName();
        item->setText(name);
        item->setData(Qt::UserRole, QVariant(absolute));
        item->setToolTip(absolute);
    }
    syncDelegate();
}

void PlaylistWidget::removeItems(const QList<QListWidgetItem*>& items) {
    if (items.isEmpty()) {
        return;
    }
    // 先把路径收齐再销毁条目：takeItem 之后 item 指针立即失效。
    QStringList removed;
    removed.reserve(items.size());
    for (QListWidgetItem* item : items) {
        if (item == nullptr) {
            continue;
        }
        const QString path = item->data(Qt::UserRole).toString();
        removed.append(path.isEmpty() ? item->text() : path);
    }
    for (QListWidgetItem* item : items) {
        if (item == nullptr) {
            continue;
        }
        const int itemRow = row(item);
        if (itemRow < 0) {
            continue;
        }
        delete takeItem(itemRow);
    }
    // 悬空保护：被删掉的路径不能继续留在高亮状态里，否则 delegate 会拿一个
    // 已不存在的路径去比对，条目高亮与「正在播放」标记会错位。
    if (!playingPath_.isEmpty() && removed.contains(playingPath_)) {
        playingPath_.clear();
    }
    if (!selectedPath_.isEmpty() && removed.contains(selectedPath_)) {
        selectedPath_.clear();
    }
    if (!removeHotPath_.isEmpty() && removed.contains(removeHotPath_)) {
        removeHotPath_.clear();
    }
    syncDelegate();
    // 通知放在最后：此时列表内部状态已一致，上层可以放心停播/刷新按钮。
    if (itemsRemovedCallback_ != nullptr && !removed.isEmpty()) {
        itemsRemovedCallback_(removed);
    }
}

void PlaylistWidget::removeCurrent() {
    removeItems(selectedItems());
}

void PlaylistWidget::removeSelected() { removeCurrent(); }

void PlaylistWidget::clearAll() {
    if (count() == 0) {
        return;
    }
    QList<QListWidgetItem*> all;
    all.reserve(count());
    for (int rowIndex = 0; rowIndex < count(); ++rowIndex) {
        QListWidgetItem* item = this->item(rowIndex);
        if (item != nullptr) {
            all.append(item);
        }
    }
    removeItems(all);
}

void PlaylistWidget::setActivateCallback(
    std::function<void(const QString&)> callback) {
    activateCallback_ = std::move(callback);
}

void PlaylistWidget::setFilesDroppedCallback(
    std::function<bool(const QStringList&)> callback) {
    filesDroppedCallback_ = std::move(callback);
}

void PlaylistWidget::setItemsRemovedCallback(
    std::function<void(const QStringList&)> callback) {
    itemsRemovedCallback_ = std::move(callback);
}

void PlaylistWidget::setPlayingPath(const QString& path) {
    playingPath_ = path;
    selectedPath_ = path;
    // 滚动到当前播放项（不改变键盘焦点语义）。
    for (int row = 0; row < count(); ++row) {
        if (pathAtRow(row) == path) {
            QListWidgetItem* target = item(row);
            if (target != nullptr) {
                scrollToItem(target, QAbstractItemView::EnsureVisible);
            }
            break;
        }
    }
    syncDelegate();
}

QString PlaylistWidget::playingPath() const { return playingPath_; }

bool PlaylistWidget::selectNext() {
    if (count() == 0) {
        return false;
    }
    int current = currentRow();
    const int target = current < 0 ? 0 : current + 1;
    if (target >= count()) {
        return false;
    }
    setCurrentRow(target);
    selectedPath_ = pathAtRow(target);
    syncDelegate();
    return true;
}

bool PlaylistWidget::selectPrev() {
    if (count() == 0) {
        return false;
    }
    const int current = currentRow();
    if (current <= 0) {
        return false;
    }
    const int target = current - 1;
    setCurrentRow(target);
    selectedPath_ = pathAtRow(target);
    syncDelegate();
    return true;
}

void PlaylistWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        return;
    }
    QListWidget::dragEnterEvent(event);
}

void PlaylistWidget::dropEvent(QDropEvent* event) {
    QStringList paths;
    if (event->mimeData() != nullptr) {
        const QList<QUrl> urls = event->mimeData()->urls();
        for (const QUrl& url : urls) {
            if (url.isLocalFile()) {
                paths.append(url.toLocalFile());
            }
        }
    }
    if (paths.isEmpty()) {
        QListWidget::dropEvent(event);
        return;
    }
    // 有上层回调时把"原始路径"整份交出去：过滤媒体类型、展开目录、去重、
    // 入列并立即播放第一个，全部由 MainWindow 统一完成（不在此处另写一套）。
    if (filesDroppedCallback_ != nullptr) {
        if (filesDroppedCallback_(paths)) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
        return;
    }
    // 无上层回调（独立使用时）保持原有行为：只入列，不播放。
    addFiles(paths);
    event->acceptProposedAction();
}

void PlaylistWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Delete) {
        removeCurrent();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        QListWidgetItem* current = currentItem();
        if (activateCallback_ != nullptr && current != nullptr) {
            const QString path = current->data(Qt::UserRole).toString();
            activateCallback_(path.isEmpty() ? current->text() : path);
            return;
        }
    }
    QListWidget::keyPressEvent(event);
}

// ===================== 0.7.0：鼠标可达的删除入口 =====================

QListWidgetItem* PlaylistWidget::removeButtonItemAt(const QPoint& viewportPos) const {
    QListWidgetItem* hit = itemAt(viewportPos);
    if (hit == nullptr) {
        return nullptr;
    }
    // 与 delegate 自绘的「×」共用同一份几何，避免"看得见点不中"。
    const QRect buttonRect = PlaylistItemDelegate::removeButtonRect(visualItemRect(hit));
    if (!buttonRect.contains(viewportPos)) {
        return nullptr;
    }
    return hit;
}

void PlaylistWidget::updateRemoveHotState(const QPoint& viewportPos) {
    QListWidgetItem* hit = removeButtonItemAt(viewportPos);
    const QString hotPath = hit != nullptr ? hit->data(Qt::UserRole).toString() : QString();
    if (hotPath == removeHotPath_) {
        return;
    }
    removeHotPath_ = hotPath;
    if (delegate_ != nullptr) {
        delegate_->setRemoveHotPath(removeHotPath_);
    }
    // 只重绘视口即可；悬停底色由 QListWidget 自己维护。
    viewport()->update();
}

void PlaylistWidget::mousePressEvent(QMouseEvent* event) {
    if (event != nullptr && event->button() == Qt::LeftButton) {
        QListWidgetItem* hit = removeButtonItemAt(event->pos());
        if (hit != nullptr) {
            // 点「×」只删这一条，不动多选集合（与"从播放列表移除"的批量语义区分开）。
            removeItems({hit});
            event->accept();
            return;
        }
    }
    QListWidget::mousePressEvent(event);
}

void PlaylistWidget::mouseMoveEvent(QMouseEvent* event) {
    if (event != nullptr) {
        updateRemoveHotState(event->pos());
    }
    QListWidget::mouseMoveEvent(event);
}

void PlaylistWidget::leaveEvent(QEvent* event) {
    if (!removeHotPath_.isEmpty()) {
        removeHotPath_.clear();
        if (delegate_ != nullptr) {
            delegate_->setRemoveHotPath(removeHotPath_);
        }
        viewport()->update();
    }
    QListWidget::leaveEvent(event);
}

bool PlaylistWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == viewport() && event != nullptr) {
        if (event->type() == QEvent::Leave) {
            // 鼠标离开列表：不能留下一个"没人指着却亮着"的删除按钮。
            if (!removeHotPath_.isEmpty()) {
                removeHotPath_.clear();
                if (delegate_ != nullptr) {
                    delegate_->setRemoveHotPath(removeHotPath_);
                }
                viewport()->update();
            }
        } else if (event->type() == QEvent::ContextMenu) {
            // 就地处理并吃掉事件：避免与视图层可能的二次转发重复弹菜单。
            contextMenuEvent(static_cast<QContextMenuEvent*>(event));
            return true;
        }
    }
    return QListWidget::eventFilter(watched, event);
}

void PlaylistWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (count() == 0) {
        // 空列表没有可删的东西，不必弹菜单。
        QListWidget::contextMenuEvent(event);
        return;
    }
    // 右键点到的条目若不在当前选区里，就把它单独选上（标准文件管理器语义）。
    QListWidgetItem* hit = itemAt(event->pos());
    if (hit != nullptr && !hit->isSelected()) {
        clearSelection();
        hit->setSelected(true);
        setCurrentItem(hit);
    }

    QMenu menu(this);
    menu.setObjectName(QStringLiteral("playlistContextMenu"));
    QAction* removeAction = menu.addAction(QString::fromUtf8("从播放列表移除"));
    removeAction->setEnabled(!selectedItems().isEmpty());
    QAction* clearAction = menu.addAction(QString::fromUtf8("清空播放列表"));
    clearAction->setEnabled(count() > 0);
    menu.addSeparator();
    QAction* playAction = menu.addAction(QString::fromUtf8("播放所选"));
    playAction->setEnabled(currentItem() != nullptr);

    QAction* chosen = menu.exec(event->globalPos());
    if (chosen == nullptr) {
        event->accept();
        return;
    }
    if (chosen == removeAction) {
        removeCurrent();
    } else if (chosen == clearAction) {
        clearAll();
    } else if (chosen == playAction) {
        QListWidgetItem* current = currentItem();
        if (current != nullptr && activateCallback_ != nullptr) {
            const QString path = current->data(Qt::UserRole).toString();
            activateCallback_(path.isEmpty() ? current->text() : path);
        }
    }
    event->accept();
}

}  // namespace xc::ui

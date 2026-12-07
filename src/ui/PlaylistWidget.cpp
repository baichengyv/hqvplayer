#include "xinchuang/ui/PlaylistWidget.hpp"

#include <QAbstractItemView>
#include <QDragEnterEvent>
#include <QString>
#include <QDropEvent>
#include <QKeyEvent>
#include <QListWidgetItem>
#include <QMimeData>
#include <QUrl>
#include <Qt>

#include <utility>

namespace xc::ui {

PlaylistWidget::PlaylistWidget(QWidget* parent) : QListWidget(parent) {
    setAcceptDrops(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setStyleSheet(QString::fromUtf8(
        "QListWidget { background: #232a36; color: #e2e9f2; border: 1px solid #3c4a5e; "
        "border-radius: 12px; font-size: 12px; alternate-background-color: #2b3444; }"
        "QListWidget::item { padding: 6px 8px; border-radius: 8px; "
        "border-bottom: 1px solid #3c4a5e; }"
        "QListWidget::item:selected { background: #3d5f8a; color: #ffffff; }"));
    setAlternatingRowColors(true);
    connect(this, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) {
                if (activateCallback_ && item != nullptr) {
                    activateCallback_(item->text());
                }
            });
}

void PlaylistWidget::addFiles(const QStringList& paths) {
    for (const QString& path : paths) {
        if (path.isEmpty()) {
            continue;
        }
        bool exists = false;
        for (int index = 0; index < count(); ++index) {
            if (item(index) != nullptr && item(index)->text() == path) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            addItem(path);
        }
    }
}

void PlaylistWidget::removeCurrent() {
    const QList<QListWidgetItem*> selected = selectedItems();
    for (QListWidgetItem* item : selected) {
        delete takeItem(row(item));
    }
}

void PlaylistWidget::setActivateCallback(
    std::function<void(const QString&)> callback) {
    activateCallback_ = std::move(callback);
}

void PlaylistWidget::setFilesDroppedCallback(
    std::function<void(const QStringList&)> callback) {
    filesDroppedCallback_ = std::move(callback);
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
    if (!paths.isEmpty()) {
        addFiles(paths);
        if (filesDroppedCallback_) {
            filesDroppedCallback_(paths);
        }
        event->acceptProposedAction();
        return;
    }
    QListWidget::dropEvent(event);
}

void PlaylistWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Delete) {
        removeCurrent();
        return;
    }
    QListWidget::keyPressEvent(event);
}

}  // namespace xc::ui

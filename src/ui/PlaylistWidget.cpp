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
        "QListWidget { background: #202024; color: #d0d0d8; border: 0; "
        "font-size: 12px; alternate-background-color: #242429; }"
        "QListWidget::item { padding: 6px 8px; border-bottom: 1px solid #2b2b31; }"
        "QListWidget::item:selected { background: #3a6fd8; color: #ffffff; }"));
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

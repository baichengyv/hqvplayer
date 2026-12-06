#pragma once

#include <QListWidget>

#include <functional>
#include <QString>
#include <QStringList>

namespace xc::ui {

// 播放列表：支持拖拽入列、增删、激活切换，全部通过回调解耦。
class PlaylistWidget : public QListWidget {
public:
    explicit PlaylistWidget(QWidget* parent = nullptr);

    void addFiles(const QStringList& paths);
    void removeCurrent();

    void setActivateCallback(std::function<void(const QString&)> callback);
    void setFilesDroppedCallback(std::function<void(const QStringList&)> callback);

protected:
    void dragEnterEvent(class QDragEnterEvent* event) override;
    void dropEvent(class QDropEvent* event) override;
    void keyPressEvent(class QKeyEvent* event) override;

private:
    std::function<void(const QString&)> activateCallback_;
    std::function<void(const QStringList&)> filesDroppedCallback_;
};

}  // namespace xc::ui

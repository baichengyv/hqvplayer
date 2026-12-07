#pragma once

#include <QWidget>

#include <functional>

class QFileSystemModel;
class QModelIndex;
class QPushButton;
class QSortFilterProxyModel;
class QString;
class QStringList;
class QTreeView;

namespace xc::ui {

// 文件浏览面板：基于 QFileSystemModel 的目录树，只显示目录与常见视频文件。
// 双击视频文件直接激活播放；「加入列表」按钮把所选视频（或目录内的视频）入列。
class DirectoryBrowserWidget : public QWidget {
public:
    explicit DirectoryBrowserWidget(QWidget* parent = nullptr);

    // 双击视频文件：MainWindow 负责加入播放列表并立即播放。
    void setFileActivatedCallback(std::function<void(const QString&)> callback);
    // 「加入列表」按钮：只入列，不自动播放。
    void setFilesAddedCallback(std::function<void(const QStringList&)> callback);

private:
    void onTreeDoubleClicked(const QModelIndex& index);
    void addSelectedToPlaylist();
    void cdUp();
    QString selectedPath() const;

    QFileSystemModel* model_{nullptr};
    QSortFilterProxyModel* proxy_{nullptr};
    QTreeView* tree_{nullptr};
    QPushButton* upButton_{nullptr};
    QPushButton* addButton_{nullptr};
    std::function<void(const QString&)> fileActivatedCallback_;
    std::function<void(const QStringList&)> filesAddedCallback_;
};

}  // namespace xc::ui

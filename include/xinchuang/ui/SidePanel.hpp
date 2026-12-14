#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QStackedWidget;
class QToolButton;

namespace xc::ui {

class DirectoryBrowserWidget;
class PlaylistWidget;

// 右侧栏：圆角卡片容器 + 头部（标题 / 浏览切换 / 添加文件）+ QStackedWidget。
//
// 卡片几何：外边距 0/8/8/8（上 8、右 8、下 8），圆角 10 —— 由 paintEvent 直接绘制，
// 不依赖 QSS 的 border-radius（Qt 5.9 下自定义 QWidget 子类的圆角裁剪不可靠）。
class SidePanel : public QWidget {
    Q_OBJECT
public:
    enum class View { Playlist, Browser };

    explicit SidePanel(QWidget* parent = nullptr);

    void setHeaderTitle(const QString& text);
    void setView(View view);
    View view() const { return view_; }
    void setPlaylistWidget(PlaylistWidget* widget);
    void setBrowserWidget(DirectoryBrowserWidget* widget);
    QToolButton* browseButton() const { return browseButton_; }
    QPushButton* addButton() const { return addButton_; }
    QToolButton* removeButton() const { return removeButton_; }
    QStackedWidget* stack() const { return stack_; }

signals:
    void addFileRequested();
    void viewToggleRequested();
    // 0.7.0：侧栏头部「删除所选」按钮。实际删除由 MainWindow 调
    // PlaylistWidget::removeSelected 完成（删除通知再回到 MainWindow）。
    void removeSelectedRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QLabel* title_ = nullptr;
    QToolButton* browseButton_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QToolButton* removeButton_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    PlaylistWidget* playlist_ = nullptr;
    DirectoryBrowserWidget* browser_ = nullptr;
    View view_ = View::Playlist;
};

}  // namespace xc::ui

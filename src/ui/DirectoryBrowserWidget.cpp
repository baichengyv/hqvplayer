#include "xinchuang/ui/DirectoryBrowserWidget.hpp"

#include <QAbstractItemView>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QModelIndex>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <Qt>

#include <utility>

namespace xc::ui {
namespace {

const char* kBrowserStyle = R"(
QWidget { background: #232a36; }
QPushButton {
    background: #2b3444; color: #e2e9f2; border: 1px solid #3c4a5e;
    border-radius: 12px; padding: 6px 14px; font-size: 12px;
}
QPushButton:hover { background: #3d5f8a; border-color: #9dc0ec; color: #9dc0ec; }
QPushButton:pressed { background: #334d70; }
QTreeView {
    background: #232a36; color: #e2e9f2; border: 1px solid #3c4a5e;
    border-radius: 12px; font-size: 12px;
    selection-background-color: #3d5f8a; selection-color: #ffffff;
    alternate-background-color: #2b3444;
}
QTreeView::item { padding: 3px 4px; border-radius: 8px; }
QHeaderView::section {
    background: #2b3444; color: #9fb0c6; border: 0;
    border-bottom: 1px solid #3c4a5e; padding: 5px 8px;
}
)";

bool isVideoFile(const QFileInfo& info) {
    if (!info.isFile()) {
        return false;
    }
    static const QStringList kSuffixes = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("ts"),  QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("m4v"), QStringLiteral("wmv"),
        QStringLiteral("mpg"),  QStringLiteral("mpeg")};
    return kSuffixes.contains(info.suffix().toLower());
}

// 只保留目录与视频文件。注意两点（银河麒麟 Qt 5.15 实测）：
//   1) QDir::Readable 会把根目录下大量目录过滤掉，因此源文件模型不加该标志；
//   2) setNameFilters(false) 会连目录一起隐藏，因此改用本代理；
//   3) 必须重写 hasChildren，否则 QTreeView 不给目录显示可展开箭头。
class VideoFilterProxyModel : public QSortFilterProxyModel {
public:
    explicit VideoFilterProxyModel(QObject* parent = nullptr)
        : QSortFilterProxyModel(parent) {}

    bool hasChildren(const QModelIndex& parent = QModelIndex()) const override {
        if (parent.isValid()) {
            auto* fsModel = qobject_cast<QFileSystemModel*>(sourceModel());
            const QModelIndex sourceIndex = mapToSource(parent);
            if (fsModel != nullptr && fsModel->fileInfo(sourceIndex).isDir()) {
                return true;
            }
        }
        return QSortFilterProxyModel::hasChildren(parent);
    }

protected:
    bool filterAcceptsRow(int sourceRow,
                          const QModelIndex& sourceParent) const override {
        auto* fsModel = qobject_cast<QFileSystemModel*>(sourceModel());
        if (fsModel == nullptr) {
            return false;
        }
        const QModelIndex sourceIndex =
            fsModel->index(sourceRow, 0, sourceParent);
        if (!sourceIndex.isValid()) {
            return false;
        }
        const QFileInfo info = fsModel->fileInfo(sourceIndex);
        return info.isDir() || isVideoFile(info);
    }
};

// 递归收集目录内视频；传入普通文件则只收集该文件自身。
QStringList collectVideos(const QString& path) {
    QStringList result;
    const QFileInfo info(path);
    if (isVideoFile(info)) {
        result.append(info.absoluteFilePath());
        return result;
    }
    if (!info.isDir()) {
        return result;
    }
    QDirIterator iterator(path, QDir::Files | QDir::Readable,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QString candidate = iterator.next();
        if (isVideoFile(QFileInfo(candidate))) {
            result.append(candidate);
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

}  // namespace

DirectoryBrowserWidget::DirectoryBrowserWidget(QWidget* parent)
    : QWidget(parent) {
    setStyleSheet(QString::fromUtf8(kBrowserStyle));
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 8, 8, 8);
    rootLayout->setSpacing(8);

    auto* buttonLayout = new QHBoxLayout();
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(8);
    upButton_ = new QPushButton(QStringLiteral("↑ 上级目录"), this);
    addButton_ = new QPushButton(QStringLiteral("＋ 加入列表"), this);
    upButton_->setToolTip(QStringLiteral("回到上一级目录"));
    addButton_->setToolTip(QStringLiteral("将选中的视频或目录内的视频加入播放列表"));
    buttonLayout->addWidget(upButton_, 1);
    buttonLayout->addWidget(addButton_, 1);
    rootLayout->addLayout(buttonLayout);

    model_ = new QFileSystemModel(this);
    // 不启用 QDir::Readable：银河麒麟上该标志会过滤掉根目录下绝大多数目录。
    model_->setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
    // 浏览范围设为系统根目录，用户可逐层翻看整机所有文件夹。
    const QString root = QDir::rootPath();
    model_->setRootPath(root);

    proxy_ = new VideoFilterProxyModel(this);
    proxy_->setSourceModel(model_);

    tree_ = new QTreeView(this);
    tree_->setModel(proxy_);
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setSortingEnabled(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree_->setAnimated(false);
    tree_->setIndentation(16);
    for (int column = 3; column >= 1; --column) {
        tree_->hideColumn(column);
    }
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    rootLayout->addWidget(tree_, 1);

    // QFileSystemModel 异步加载根目录，索引未就绪时设置根节点会得到空节点，
    // 表现为"看不到目录"。立即尝试一次，并在根目录加载完成后再确保设置成功。
    auto applyRoot = [this, root]() {
        const QModelIndex rootIndex =
            proxy_->mapFromSource(model_->index(root));
        if (!rootIndex.isValid()) {
            return;
        }
        tree_->setRootIndex(rootIndex);
        tree_->expand(rootIndex);
    };
    QTimer::singleShot(0, this, [applyRoot]() { applyRoot(); });
    connect(model_, &QFileSystemModel::directoryLoaded, this,
            [this, applyRoot](const QString& path) {
                if (path == QDir::rootPath()) {
                    applyRoot();
                }
            });

    connect(tree_, &QTreeView::doubleClicked, this,
            [this](const QModelIndex& index) { onTreeDoubleClicked(index); });
    connect(upButton_, &QPushButton::clicked, this,
            [this]() { cdUp(); });
    connect(addButton_, &QPushButton::clicked, this,
            [this]() { addSelectedToPlaylist(); });
}

void DirectoryBrowserWidget::setFileActivatedCallback(
    std::function<void(const QString&)> callback) {
    fileActivatedCallback_ = std::move(callback);
}

void DirectoryBrowserWidget::setFilesAddedCallback(
    std::function<void(const QStringList&)> callback) {
    filesAddedCallback_ = std::move(callback);
}

QString DirectoryBrowserWidget::selectedPath() const {
    const QModelIndex index = tree_->currentIndex();
    if (!index.isValid()) {
        return QString();
    }
    const QModelIndex sourceIndex = proxy_->mapToSource(index);
    if (!sourceIndex.isValid()) {
        return QString();
    }
    return model_->filePath(sourceIndex);
}

void DirectoryBrowserWidget::onTreeDoubleClicked(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }
    const QModelIndex sourceIndex = proxy_->mapToSource(index);
    if (!sourceIndex.isValid()) {
        return;
    }
    const QFileInfo info = model_->fileInfo(sourceIndex);
    if (!isVideoFile(info)) {
        return;  // 目录交给 QTreeView 默认展开行为。
    }
    if (fileActivatedCallback_) {
        fileActivatedCallback_(info.absoluteFilePath());
    }
}

void DirectoryBrowserWidget::addSelectedToPlaylist() {
    const QString path = selectedPath();
    if (path.isEmpty()) {
        return;
    }
    const QStringList videos = collectVideos(path);
    if (!videos.isEmpty() && filesAddedCallback_) {
        filesAddedCallback_(videos);
    }
}

void DirectoryBrowserWidget::cdUp() {
    QString current = selectedPath();
    if (current.isEmpty()) {
        const QModelIndex rootIndex = tree_->rootIndex();
        const QModelIndex sourceRoot = proxy_->mapToSource(rootIndex);
        current = sourceRoot.isValid() ? model_->filePath(sourceRoot)
                                       : model_->rootPath();
    }
    QDir dir(current);
    if (!dir.isRoot() && !dir.cdUp()) {
        return;
    }
    const QString parent = dir.absolutePath();
    const QModelIndex parentIndex =
        proxy_->mapFromSource(model_->index(parent));
    tree_->setRootIndex(parentIndex);
    tree_->expand(parentIndex);
    tree_->scrollTo(parentIndex);
}

}  // namespace xc::ui

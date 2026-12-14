#include "xinchuang/ui/SidePanel.hpp"

#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPushButton>
#include <QStackedWidget>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "xinchuang/ui/DirectoryBrowserWidget.hpp"
#include "xinchuang/ui/IconFactory.hpp"
#include "xinchuang/ui/PlaylistWidget.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

constexpr int kCardTopMargin = 8;
constexpr int kCardRightMargin = 8;
constexpr int kCardBottomMargin = 8;
constexpr int kHeaderHeight = 48;

}  // namespace

SidePanel::SidePanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("sidePanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumWidth(240);

    auto* layout = new QVBoxLayout(this);
    // 内容整体位于卡片内部：左 12、上 8+12、右 8+12、下 8+12。
    layout->setContentsMargins(12, kCardTopMargin + 12, kCardRightMargin + 12,
                               kCardBottomMargin + 12);
    layout->setSpacing(8);

    // ---- 头部 ----
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("panelHeader"));
    header->setFixedHeight(kHeaderHeight);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(8);

    title_ = new QLabel(QString::fromUtf8("播放列表"), header);
    title_->setObjectName(QStringLiteral("panelTitle"));
    QFont titleFont = title_->font();
    titleFont.setPixelSize(Theme::tokens().fontSizeBody);
    title_->setFont(titleFont);

    // 侧栏头部的次级「浏览」切换按钮：设计稿没有，但 0.5.x 的文件浏览功能不能丢，
    // 因此保留为 20×20 的次级灰图标（视觉权重最低）。
    browseButton_ = new QToolButton(header);
    browseButton_->setObjectName(QStringLiteral("viewToggleButton"));
    browseButton_->setProperty("xcNoDrag", true);
    browseButton_->setFixedSize(20, 20);
    browseButton_->setIconSize(QSize(16, 16));
    browseButton_->setCursor(Qt::PointingHandCursor);
    browseButton_->setFocusPolicy(Qt::NoFocus);
    browseButton_->setAttribute(Qt::WA_Hover, true);
    browseButton_->setToolTip(QString::fromUtf8("切换到文件浏览"));
    const ThemeTokens& tokens = Theme::tokens();
    browseButton_->setIcon(IconFactory::icon(Glyph::Folder, 16, tokens.textSecondary,
                                             tokens.iconHover, tokens.iconHover));

    // 0.7.0：头部新增「删除所选」入口。此前播放列表只能靠键盘 Delete 键删除，
    // 界面上没有任何鼠标可达的入口（用户反馈「添加了视频不能删除」）。
    // 用 20×20 图标按钮而不是文字按钮：头部在 240px 最窄侧栏里已经放不下第二个文字按钮。
    removeButton_ = new QToolButton(header);
    // objectName 必须与 browseButton_ 区分开：两个按钮同名的后果是 findChildren 拿到两个、
    // 后续按名字定位（自测探针 / QA 断言）无法区分，且样式表规则命中面含糊。
    removeButton_->setObjectName(QStringLiteral("removeSelectedButton"));
    removeButton_->setProperty("xcNoDrag", true);
    removeButton_->setFixedSize(20, 20);
    removeButton_->setIconSize(QSize(16, 16));
    removeButton_->setCursor(Qt::PointingHandCursor);
    removeButton_->setFocusPolicy(Qt::NoFocus);
    removeButton_->setAttribute(Qt::WA_Hover, true);
    removeButton_->setToolTip(QString::fromUtf8("从播放列表移除所选条目"));
    removeButton_->setIcon(IconFactory::icon(Glyph::Remove, 16, tokens.textSecondary,
                                             tokens.iconHover, tokens.iconHover));

    addButton_ = new QPushButton(QString::fromUtf8("+ 添加文件"), header);
    addButton_->setObjectName(QStringLiteral("addFileButton"));
    addButton_->setProperty("xcNoDrag", true);
    addButton_->setCursor(Qt::PointingHandCursor);
    addButton_->setFocusPolicy(Qt::NoFocus);
    addButton_->setFixedHeight(22);
    addButton_->setToolTip(QString::fromUtf8("添加本地媒体文件到播放列表"));

    headerLayout->addWidget(title_);
    headerLayout->addStretch(1);
    headerLayout->addWidget(browseButton_);
    headerLayout->addWidget(removeButton_);
    headerLayout->addWidget(addButton_);
    layout->addWidget(header);

    // ---- 内容栈 ----
    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("sideStack"));
    layout->addWidget(stack_, 1);

    connect(addButton_, &QPushButton::clicked, this,
            [this]() { emit addFileRequested(); });
    connect(removeButton_, &QToolButton::clicked, this,
            [this]() { emit removeSelectedRequested(); });
    connect(browseButton_, &QToolButton::clicked, this, [this]() {
        setView(view_ == View::Playlist ? View::Browser : View::Playlist);
        emit viewToggleRequested();
    });
}

void SidePanel::setHeaderTitle(const QString& text) { title_->setText(text); }

void SidePanel::setView(View view) {
    view_ = view;
    if (view_ == View::Playlist) {
        setHeaderTitle(QString::fromUtf8("播放列表"));
        if (playlist_ != nullptr) {
            stack_->setCurrentWidget(playlist_);
        }
        browseButton_->setToolTip(QString::fromUtf8("切换到文件浏览"));
        addButton_->setVisible(true);
        removeButton_->setVisible(true);
    } else {
        setHeaderTitle(QString::fromUtf8("文件浏览"));
        if (browser_ != nullptr) {
            stack_->setCurrentWidget(browser_);
        }
        browseButton_->setToolTip(QString::fromUtf8("返回播放列表"));
        addButton_->setVisible(false);
        // 文件浏览视图下没有"所选条目"可删，隐藏入口避免误触。
        removeButton_->setVisible(false);
    }
}

void SidePanel::setPlaylistWidget(PlaylistWidget* widget) {
    playlist_ = widget;
    if (playlist_ != nullptr && stack_->indexOf(playlist_) < 0) {
        stack_->addWidget(playlist_);
    }
    setView(view_);
}

void SidePanel::setBrowserWidget(DirectoryBrowserWidget* widget) {
    browser_ = widget;
    if (browser_ != nullptr && stack_->indexOf(browser_) < 0) {
        stack_->addWidget(browser_);
    }
    setView(view_);
}

void SidePanel::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF card = QRectF(rect()).adjusted(0.0, kCardTopMargin,
                                               -kCardRightMargin, -kCardBottomMargin);
    if (card.width() <= 0.0 || card.height() <= 0.0) {
        return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(Theme::tokens().bgSidePanel);
    painter.drawRoundedRect(card, Theme::tokens().panelRadius, Theme::tokens().panelRadius);
}

}  // namespace xc::ui

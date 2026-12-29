/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_command_palette.h"

#include "../base/caf_utils.h"
#include "../base/document.h"
#include "../base/xcaf.h"
#include "../gui/gui_document.h"
#include "../qtcommon/qstring_conv.h"
#include "commands_api.h"
#include "theme.h"

#include <QAction> // WARNING Qt5 <QtWidgets/...> / Qt6 <QtGui/...>
#include <QtCore/QEvent>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QKeySequence>
#include <QtGui/QPainter>
#include <QtGui/QShowEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QStyle>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <unordered_set>

namespace Mayo {

namespace {

constexpr int PaletteWidthPx = 540;
constexpr int MaxVisibleRows = 10;

constexpr int Role_EntryIndex = Qt::UserRole + 1;
constexpr int Role_ShortcutText = Qt::UserRole + 2;

QString stripMnemonic(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        if (text.at(i) == QLatin1Char('&')) {
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) {
                out.append(QLatin1Char('&'));
                ++i;
            }
        }
        else {
            out.append(text.at(i));
        }
    }
    return out.trimmed();
}

QStringList splitWhitespaceTokens(const QString& query)
{
    QStringList tokens;
    int start = -1;
    for (int i = 0; i < query.size(); ++i) {
        if (query.at(i).isSpace()) {
            if (start >= 0) {
                tokens.push_back(query.mid(start, i - start));
                start = -1;
            }
        }
        else if (start < 0) {
            start = i;
        }
    }
    if (start >= 0)
        tokens.push_back(query.mid(start));

    return tokens;
}

class PaletteItemDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        this->initStyleOption(&opt, index);

        const QString primaryText = opt.text;
        const QString shortcutText = index.data(Role_ShortcutText).toString();
        const QIcon icon = opt.icon;

        // Draw item background (selection/hover) without default text/icon
        opt.text.clear();
        opt.icon = QIcon();
        const QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool isSelected = opt.state.testFlag(QStyle::State_Selected);
        const QRect contentRect = opt.rect.adjusted(10, 2, -10, -2);
        int leftX = contentRect.left();
        int rightX = contentRect.right();

        // Optional icon on the left
        if (!icon.isNull()) {
            constexpr int iconSize = 16;
            const QRect iconRect(
                leftX,
                contentRect.center().y() - iconSize / 2,
                iconSize,
                iconSize
            );
            icon.paint(painter, iconRect, Qt::AlignCenter, isSelected ? QIcon::Selected : QIcon::Normal);
            leftX += iconSize + 8;
        }

        // Right-aligned shortcut label
        if (!shortcutText.isEmpty()) {
            QFont shortcutFont = opt.font;
            if (shortcutFont.pointSizeF() > 1.0)
                shortcutFont.setPointSizeF(std::max(7.5, shortcutFont.pointSizeF() - 0.75));
            const QFontMetrics shortcutFm(shortcutFont);
            const int textW = shortcutFm.horizontalAdvance(shortcutText);
            const int badgeW = textW + 12;
            const int badgeH = std::min(contentRect.height() - 4, shortcutFm.height() + 4);
            const QRect badgeRect(
                rightX - badgeW,
                contentRect.center().y() - badgeH / 2,
                badgeW,
                badgeH
            );

            QColor badgeBg = opt.palette.color(QPalette::Button);
            badgeBg.setAlpha(isSelected ? 70 : 140);
            painter->setPen(Qt::NoPen);
            painter->setBrush(badgeBg);
            painter->drawRoundedRect(badgeRect, 3.0, 3.0);

            QColor shortcutFg = isSelected ?
                opt.palette.color(QPalette::HighlightedText) :
                opt.palette.color(QPalette::PlaceholderText);
            if (!shortcutFg.isValid() || shortcutFg == opt.palette.color(QPalette::Base))
                shortcutFg = opt.palette.color(QPalette::Text);
            if (!isSelected)
                shortcutFg.setAlpha(185);

            painter->setFont(shortcutFont);
            painter->setPen(shortcutFg);
            painter->drawText(badgeRect, Qt::AlignCenter, shortcutText);
            rightX = badgeRect.left() - 10;
        }

        // Primary label on the left
        const QRect textRect(leftX, contentRect.top(), std::max(0, rightX - leftX), contentRect.height());
        painter->setFont(opt.font);
        painter->setPen(
            isSelected ?
                opt.palette.color(QPalette::HighlightedText) :
                opt.palette.color(QPalette::Text)
        );
        const QString elided = opt.fontMetrics.elidedText(primaryText, Qt::ElideRight, textRect.width());
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, elided);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        const int rowHeight = std::max(30, option.fontMetrics.height() + 12);
        size.setHeight(rowHeight);
        return size;
    }
};

} // namespace

DialogCommandPalette::DialogCommandPalette(
    CommandContainer* cmdContainer,
    GuiDocument* activeGuiDoc,
    QWidget* parent
)
    : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    this->setFixedWidth(PaletteWidthPx);

    auto rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("commandPaletteFrame"));
    frame->setFrameShape(QFrame::StyledPanel);
    rootLayout->addWidget(frame);

    auto frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(6, 6, 6, 6);
    frameLayout->setSpacing(4);

    m_editSearch = new QLineEdit(frame);
    m_editSearch->setPlaceholderText(tr("Search commands or assembly parts..."));
    m_editSearch->setClearButtonEnabled(true);
    m_editSearch->installEventFilter(this);
    {
        QFont editFont = m_editSearch->font();
        if (editFont.pointSizeF() > 0.0)
            editFont.setPointSizeF(editFont.pointSizeF() + 1.0);
        m_editSearch->setFont(editFont);
    }
    frameLayout->addWidget(m_editSearch);

    m_listResults = new QListWidget(frame);
    m_listResults->setFrameShape(QFrame::NoFrame);
    m_listResults->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listResults->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listResults->setUniformItemSizes(true);
    m_listResults->setFocusPolicy(Qt::NoFocus);
    m_listResults->setItemDelegate(new PaletteItemDelegate(m_listResults));
    frameLayout->addWidget(m_listResults);

    m_labelEmpty = new QLabel(tr("No matching commands or parts"), frame);
    m_labelEmpty->setAlignment(Qt::AlignCenter);
    m_labelEmpty->setContentsMargins(8, 12, 8, 12);
    m_labelEmpty->hide();
    frameLayout->addWidget(m_labelEmpty);

    const QColor borderColor = this->palette().color(QPalette::Mid);
    const QColor bgColor = mayoTheme() ?
        mayoTheme()->color(Theme::Color::Palette_Window) :
        this->palette().color(QPalette::Window);
    frame->setStyleSheet(
        QStringLiteral(
            "QFrame#commandPaletteFrame { background: %1; border: 1px solid %2; border-radius: 4px; }"
            "QLineEdit { padding: 6px 8px; }"
        ).arg(bgColor.name(), borderColor.name())
    );

    QObject::connect(m_editSearch, &QLineEdit::textChanged, this, &DialogCommandPalette::applyFilter);
    QObject::connect(m_listResults, &QListWidget::itemClicked, this, &DialogCommandPalette::activateItem);

    this->populateEntries(cmdContainer, activeGuiDoc);
    this->applyFilter(QString());
    this->positionNearParentTopCenter();
}

DialogCommandPalette::~DialogCommandPalette() = default;

void DialogCommandPalette::setFilterText(const QString& text)
{
    m_editSearch->setText(text);
}

void DialogCommandPalette::triggerCurrentItem()
{
    this->activateItem(m_listResults->currentItem());
}

bool DialogCommandPalette::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_editSearch && event && event->type() == QEvent::KeyPress) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        switch (keyEvent->key()) {
        case Qt::Key_Down:
            this->moveSelection(+1);
            return true;
        case Qt::Key_Up:
            this->moveSelection(-1);
            return true;
        case Qt::Key_PageDown:
            this->moveSelection(+MaxVisibleRows);
            return true;
        case Qt::Key_PageUp:
            this->moveSelection(-MaxVisibleRows);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            this->triggerCurrentItem();
            return true;
        case Qt::Key_Escape:
            this->reject();
            return true;
        default:
            break;
        }
    }

    return QDialog::eventFilter(watched, event);
}

void DialogCommandPalette::keyPressEvent(QKeyEvent* event)
{
    if (!event)
        return;

    switch (event->key()) {
    case Qt::Key_Down:
        this->moveSelection(+1);
        event->accept();
        return;
    case Qt::Key_Up:
        this->moveSelection(-1);
        event->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        this->triggerCurrentItem();
        event->accept();
        return;
    case Qt::Key_Escape:
        this->reject();
        event->accept();
        return;
    default:
        break;
    }

    QDialog::keyPressEvent(event);
}

void DialogCommandPalette::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    this->positionNearParentTopCenter();
    m_editSearch->setFocus(Qt::PopupFocusReason);
    m_editSearch->selectAll();
}

void DialogCommandPalette::populateEntries(CommandContainer* cmdContainer, GuiDocument* activeGuiDoc)
{
    m_entries.clear();

    // 1. Enabled/available commands
    if (cmdContainer) {
        std::vector<Entry> cmdEntries;
        cmdContainer->foreachCommand([&](std::string_view cmdName, Command* cmd) {
            if (!cmd)
                return;

            QAction* action = cmd->action();
            if (!action || action->isSeparator() || action->menu() != nullptr)
                return;

            if (!action->isEnabled() || !cmd->getEnabledStatus())
                return;

            const QString cleanedText = stripMnemonic(action->text());
            if (cleanedText.isEmpty())
                return;

            Entry entry;
            entry.kind = EntryKind::Command;
            entry.label = cleanedText;
            entry.shortcutText = action->shortcut().toString(QKeySequence::NativeText);
            entry.searchText = cleanedText;
            if (!entry.shortcutText.isEmpty())
                entry.searchText += QLatin1Char(' ') + entry.shortcutText;
            if (!cmdName.empty())
                entry.searchText += QLatin1Char(' ') + to_QString(cmdName);
            entry.icon = action->icon();
            entry.command = cmd;
            cmdEntries.push_back(std::move(entry));
        });

        std::sort(cmdEntries.begin(), cmdEntries.end(), [](const Entry& lhs, const Entry& rhs) {
            return QString::compare(lhs.label, rhs.label, Qt::CaseInsensitive) < 0;
        });

        m_entries.reserve(cmdEntries.size());
        for (Entry& entry : cmdEntries)
            m_entries.push_back(std::move(entry));
    }

    // 2. Active document assembly / leaf part nodes
    if (activeGuiDoc && !activeGuiDoc->document().IsNull()) {
        const DocumentPtr doc = activeGuiDoc->document();
        const Tree<TDF_Label>& modelTree = doc->modelTree();
        std::unordered_set<TreeNodeId> visitedNodeIds;

        traverseTree_preOrder(modelTree, [&](TreeNodeId nodeId) {
            const TDF_Label& nodeLabel = modelTree.nodeData(nodeId);
            const bool isLeaf = modelTree.nodeIsLeaf(nodeId);

            // Merge XCAF reference nodes with their referred product child, matching
            // GuiDocument and WidgetModelTreeBuilder_Xde node ID conventions.
            if (XCaf::isShapeReference(nodeLabel) && !isLeaf)
                return;

            TreeNodeId effectiveNodeId = nodeId;
            QString productName = to_QString(CafUtils::labelAttrStdName(nodeLabel)).trimmed();
            QString instanceName;

            const TreeNodeId parentId = modelTree.nodeParent(nodeId);
            if (parentId != 0) {
                const TDF_Label& parentLabel = modelTree.nodeData(parentId);
                if (XCaf::isShapeReference(parentLabel)) {
                    effectiveNodeId = parentId;
                    instanceName = to_QString(CafUtils::labelAttrStdName(parentLabel)).trimmed();
                }
            }

            if (visitedNodeIds.find(effectiveNodeId) != visitedNodeIds.cend())
                return;

            QString displayName = !productName.isEmpty() ? productName : instanceName;
            if (displayName.isEmpty()) {
                if (!isLeaf)
                    return; // Skip unnamed intermediate assembly nodes
                displayName = tr("<unnamed>");
            }

            visitedNodeIds.insert(effectiveNodeId);

            Entry entry;
            entry.kind = EntryKind::Part;
            entry.label = tr("[Part] %1").arg(displayName);
            entry.searchText = entry.label;
            if (!instanceName.isEmpty() && instanceName != displayName)
                entry.searchText += QLatin1Char(' ') + instanceName;
            if (mayoTheme()) {
                entry.icon = isLeaf ?
                    mayoTheme()->icon(Theme::Icon::XdeSimpleShape) :
                    mayoTheme()->icon(Theme::Icon::XdeAssembly);
            }
            entry.nodeId = effectiveNodeId;
            m_entries.push_back(std::move(entry));
        });
    }
}

void DialogCommandPalette::applyFilter(const QString& query)
{
    const QStringList tokens = splitWhitespaceTokens(query);

    m_listResults->setUpdatesEnabled(false);
    m_listResults->clear();

    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& entry = m_entries[i];
        bool matched = true;
        for (const QString& token : tokens) {
            if (!entry.searchText.contains(token, Qt::CaseInsensitive)) {
                matched = false;
                break;
            }
        }

        if (!matched)
            continue;

        auto item = new QListWidgetItem(entry.icon, entry.label);
        item->setData(Role_EntryIndex, static_cast<int>(i));
        item->setData(Role_ShortcutText, entry.shortcutText);
        m_listResults->addItem(item);
    }

    if (m_listResults->count() > 0)
        m_listResults->setCurrentRow(0);

    m_listResults->setUpdatesEnabled(true);
    this->updateListHeight();
}

void DialogCommandPalette::activateItem(QListWidgetItem* item)
{
    if (!item)
        return;

    const int entryIndex = item->data(Role_EntryIndex).toInt();
    if (entryIndex < 0 || entryIndex >= static_cast<int>(m_entries.size()))
        return;

    const Entry entry = m_entries[static_cast<std::size_t>(entryIndex)];
    this->accept();

    if (entry.kind == EntryKind::Command) {
        if (entry.command) {
            if (QAction* action = entry.command->action())
                action->trigger();
            else
                entry.command->execute();
        }
    }
    else if (entry.kind == EntryKind::Part) {
        emit this->partSelected(entry.nodeId);
    }
}

void DialogCommandPalette::moveSelection(int delta)
{
    const int count = m_listResults->count();
    if (count <= 0)
        return;

    int row = m_listResults->currentRow();
    if (row < 0) {
        row = delta >= 0 ? 0 : count - 1;
    }
    else if (delta == 1 || delta == -1) {
        row = (row + delta + count) % count;
    }
    else {
        row = std::clamp(row + delta, 0, count - 1);
    }

    m_listResults->setCurrentRow(row);
    if (QListWidgetItem* item = m_listResults->currentItem())
        m_listResults->scrollToItem(item, QAbstractItemView::EnsureVisible);
}

void DialogCommandPalette::updateListHeight()
{
    const int count = m_listResults->count();
    const bool hasResults = count > 0;
    m_listResults->setVisible(hasResults);
    m_labelEmpty->setVisible(!hasResults);

    if (hasResults) {
        const int rowHeight = std::max(30, m_listResults->sizeHintForRow(0));
        const int visibleRows = std::min(count, MaxVisibleRows);
        m_listResults->setFixedHeight(visibleRows * rowHeight + 4);
    }

    this->adjustSize();
}

void DialogCommandPalette::positionNearParentTopCenter()
{
    QWidget* anchor = this->parentWidget();
    if (!anchor)
        return;

    const QWidget* topWin = anchor->window();
    const QWidget* ref = topWin ? topWin : anchor;
    const QPoint origin = ref->mapToGlobal(QPoint(0, 0));
    const int x = origin.x() + (ref->width() - this->width()) / 2;
    const int y = origin.y() + std::max(48, ref->height() / 10);
    this->move(x, y);
}

} // namespace Mayo

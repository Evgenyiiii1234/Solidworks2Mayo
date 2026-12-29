/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/libtree.h"

#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtGui/QIcon>
#include <QtWidgets/QDialog>

#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;

namespace Mayo {

class Command;
class CommandContainer;
class GuiDocument;

// Frameless popup palette for quick search across application commands and active assembly parts
class DialogCommandPalette : public QDialog {
    Q_OBJECT
public:
    DialogCommandPalette(
        CommandContainer* cmdContainer,
        GuiDocument* activeGuiDoc,
        QWidget* parent = nullptr
    );
    ~DialogCommandPalette() override;

    QLineEdit* searchEdit() const { return m_editSearch; }
    QListWidget* resultsList() const { return m_listResults; }

    void setFilterText(const QString& text);
    void triggerCurrentItem();

signals:
    void partSelected(Mayo::TreeNodeId nodeId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    enum class EntryKind {
        Command,
        Part
    };

    struct Entry {
        EntryKind kind = EntryKind::Command;
        QString label;
        QString shortcutText;
        QString searchText;
        QIcon icon;
        QPointer<Command> command;
        TreeNodeId nodeId = 0;
    };

    void populateEntries(CommandContainer* cmdContainer, GuiDocument* activeGuiDoc);
    void applyFilter(const QString& query);
    void activateItem(QListWidgetItem* item);
    void moveSelection(int delta);
    void updateListHeight();
    void positionNearParentTopCenter();

    QLineEdit* m_editSearch = nullptr;
    QListWidget* m_listResults = nullptr;
    QLabel* m_labelEmpty = nullptr;
    std::vector<Entry> m_entries;
};

} // namespace Mayo

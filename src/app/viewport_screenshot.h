/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <QtGui/QImage>

namespace Mayo {

class GuiDocument;

enum class ViewportScreenshotBackground {
    White,
    Transparent
};

class ViewportScreenshot {
public:
    static QImage captureCleanImage(GuiDocument* guiDoc, bool transparentBg);
    static QImage captureCleanImage(GuiDocument* guiDoc, ViewportScreenshotBackground bg);

    static bool captureCleanToClipboard(GuiDocument* guiDoc, bool transparentBg);
    static bool captureCleanToClipboard(GuiDocument* guiDoc, ViewportScreenshotBackground bg);
};

} // namespace Mayo

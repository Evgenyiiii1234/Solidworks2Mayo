/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "viewport_screenshot.h"

#include "../graphics/graphics_scene.h"
#include "../graphics/graphics_utils.h"
#include "../gui/gui_document.h"
#include "widget_occ_view.h"

#include <Aspect_GradientBackground.hxx>
#include <Graphic3d_Vec2.hxx>
#include <Image_PixMap.hxx>
#include <Standard_Version.hxx>
#include <V3d_View.hxx>

#include <QtCore/QBuffer>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>

#include <gsl/util>
#include <algorithm>
#include <cmath>
#include <vector>

namespace Mayo {

namespace {

void readPixelRgb(const Image_PixMap& pix, Standard_Size x, Standard_Size y, int& r, int& g, int& b)
{
    const Image_Format fmt = pix.Format();
    if (fmt == Image_Format_RGBA || fmt == Image_Format_RGB32) {
        const Standard_Byte* px = pix.RawValue(y, x);
        r = px[0];
        g = px[1];
        b = px[2];
        return;
    }
    if (fmt == Image_Format_BGRA || fmt == Image_Format_BGR32) {
        const Standard_Byte* px = pix.RawValue(y, x);
        r = px[2];
        g = px[1];
        b = px[0];
        return;
    }
    if (fmt == Image_Format_RGB) {
        const Standard_Byte* px = pix.RawValue(y, x);
        r = px[0];
        g = px[1];
        b = px[2];
        return;
    }
    if (fmt == Image_Format_BGR) {
        const Standard_Byte* px = pix.RawValue(y, x);
        r = px[2];
        g = px[1];
        b = px[0];
        return;
    }

    const Quantity_ColorRGBA c = pix.PixelColor(Standard_Integer(x), Standard_Integer(y));
    const Quantity_Color& rgb = c.GetRGB();
    r = std::clamp(static_cast<int>(std::lround(rgb.Red() * 255.0)), 0, 255);
    g = std::clamp(static_cast<int>(std::lround(rgb.Green() * 255.0)), 0, 255);
    b = std::clamp(static_cast<int>(std::lround(rgb.Blue() * 255.0)), 0, 255);
}

#if OCC_VERSION_HEX >= 0x070600
QOpenGLWidgetOccView* findOpenGLWidgetOccView(const OccHandle<V3d_View>& v3dView)
{
    if (v3dView.IsNull())
        return nullptr;

    for (QWidget* widget : QApplication::allWidgets()) {
        if (auto* occView = dynamic_cast<QOpenGLWidgetOccView*>(widget)) {
            if (occView->v3dView() == v3dView)
                return occView;
        }
    }

    return nullptr;
}
#endif

QImage pixMapToRgb32Image(const Image_PixMap& occPix)
{
    const int w = static_cast<int>(occPix.Width());
    const int h = static_cast<int>(occPix.Height());
    if (w <= 0 || h <= 0)
        return {};

    QImage result(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        auto* dstRow = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < w; ++x) {
            int r = 255, g = 255, b = 255;
            readPixelRgb(occPix, static_cast<Standard_Size>(x), static_cast<Standard_Size>(y), r, g, b);
            dstRow[x] = qRgba(r, g, b, 255);
        }
    }
    return result;
}

bool renderPassToImage(
    const OccHandle<V3d_View>& v3dView,
#if OCC_VERSION_HEX >= 0x070600
    QOpenGLWidgetOccView* glView,
#endif
    int width,
    int height,
    const Quantity_Color& bgColor,
    QImage& outImage
)
{
    v3dView->SetBgGradientStyle(Aspect_GFM_NONE, Standard_False);
    v3dView->SetBackgroundColor(bgColor);

#if OCC_VERSION_HEX >= 0x070600
    if (glView && glView->isValid()) {
        QImage grabbed = glView->grabFramebuffer();
        if (!grabbed.isNull()) {
            // Avoid un-premultiplying against alpha values written by OCCT shaders
            if (grabbed.format() == QImage::Format_ARGB32_Premultiplied)
                grabbed.reinterpretAsFormat(QImage::Format_ARGB32);
            else if (grabbed.format() == QImage::Format_RGBA8888_Premultiplied)
                grabbed.reinterpretAsFormat(QImage::Format_RGBA8888);

            if (grabbed.format() != QImage::Format_ARGB32)
                grabbed = grabbed.convertToFormat(QImage::Format_ARGB32);

            const Graphic3d_Vec2i winSize = GraphicsUtils::AspectWindow_size(v3dView->Window());
            if (winSize.x() > 0 && winSize.y() > 0
                && (grabbed.width() != winSize.x() || grabbed.height() != winSize.y()))
            {
                grabbed = grabbed.scaled(winSize.x(), winSize.y(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }

            outImage = std::move(grabbed);
            return !outImage.isNull();
        }
    }
#endif

    Image_PixMap occPix;
    occPix.SetTopDown(true);
    if (v3dView->ToPixMap(occPix, width, height, Graphic3d_BT_RGBA, Standard_True) == Standard_True) {
        outImage = pixMapToRgb32Image(occPix);
        return !outImage.isNull();
    }

    return false;
}

} // namespace

QImage ViewportScreenshot::captureCleanImage(GuiDocument* guiDoc, ViewportScreenshotBackground bg)
{
    return captureCleanImage(guiDoc, bg == ViewportScreenshotBackground::Transparent);
}

QImage ViewportScreenshot::captureCleanImage(GuiDocument* guiDoc, bool transparentBg)
{
    if (!guiDoc)
        return {};

    const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
    GraphicsScene* gfxScene = guiDoc->graphicsScene();
    if (v3dView.IsNull() || !gfxScene || !v3dView->IfWindow())
        return {};

    const Graphic3d_Vec2i winSize = GraphicsUtils::AspectWindow_size(v3dView->Window());
    const int width = winSize.x();
    const int height = winSize.y();
    if (width <= 0 || height <= 0)
        return {};

#if OCC_VERSION_HEX >= 0x070600
    QOpenGLWidgetOccView* glView = findOpenGLWidgetOccView(v3dView);
#endif

    // Save state that must be restored even on early return
    const Standard_Boolean savedShowStats = v3dView->ChangeRenderingParams().ToShowStats;
    const Standard_Integer savedMsaa = v3dView->ChangeRenderingParams().NbMsaaSamples;
    const Aspect_GradientBackground savedGradBg = v3dView->GradientBackground();
    const Quantity_Color savedBgColor = v3dView->BackgroundColor();
    const GuiDocument::ViewTrihedronMode savedTrihedronMode = guiDoc->viewTrihedronMode();
    const Aspect_TypeOfTriedronPosition savedTrihedronCorner = guiDoc->viewTrihedronCorner();
    const double savedDpr = guiDoc->devicePixelRatio();

    std::vector<GraphicsObjectPtr> hiddenViewCubes;
    gfxScene->foreachDisplayedObject([&](const GraphicsObjectPtr& gfxObj) {
        if (GuiDocument::isAisViewCubeObject(gfxObj) && gfxScene->isObjectVisible(gfxObj))
            hiddenViewCubes.push_back(gfxObj);
    });

    auto restoreGuard = gsl::finally([&] {
        v3dView->ChangeRenderingParams().ToShowStats = savedShowStats;
        v3dView->ChangeRenderingParams().NbMsaaSamples = savedMsaa;

        for (const GraphicsObjectPtr& obj : hiddenViewCubes)
            gfxScene->setObjectVisible(obj, true);

        if (savedTrihedronMode == GuiDocument::ViewTrihedronMode::V3dViewZBuffer) {
            const double scale = 0.075 * savedDpr;
            v3dView->TriedronDisplay(savedTrihedronCorner, Quantity_NOC_GRAY50, scale, V3d_ZBUFFER);
        }

        if (savedGradBg.BgGradientFillMethod() != Aspect_GFM_NONE) {
            Quantity_Color c1;
            Quantity_Color c2;
            savedGradBg.Colors(c1, c2);
            v3dView->SetBgGradientColors(c1, c2, savedGradBg.BgGradientFillMethod(), Standard_False);
        }
        else {
            v3dView->SetBgGradientStyle(Aspect_GFM_NONE, Standard_False);
            v3dView->SetBackgroundColor(savedBgColor);
        }

        if (!gfxScene->isRedrawBlocked())
            gfxScene->redraw(v3dView);
    });

    // Hide viewport HUD overlays and disable MSAA FBO blitting during offscreen/FBO capture
    v3dView->ChangeRenderingParams().ToShowStats = Standard_False;
    v3dView->ChangeRenderingParams().NbMsaaSamples = 0;
    for (const GraphicsObjectPtr& obj : hiddenViewCubes)
        gfxScene->setObjectVisible(obj, false);

    if (savedTrihedronMode == GuiDocument::ViewTrihedronMode::V3dViewZBuffer)
        v3dView->TriedronErase();

    if (!transparentBg) {
        QImage imgWhite;
        if (!renderPassToImage(
                v3dView,
#if OCC_VERSION_HEX >= 0x070600
                glView,
#endif
                width,
                height,
                Quantity_NOC_WHITE,
                imgWhite))
        {
            return {};
        }

        const int w = imgWhite.width();
        const int h = imgWhite.height();
        QImage result(w, h, QImage::Format_ARGB32);
        for (int y = 0; y < h; ++y) {
            const auto* srcRow = reinterpret_cast<const QRgb*>(imgWhite.constScanLine(y));
            auto* dstRow = reinterpret_cast<QRgb*>(result.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb px = srcRow[x];
                dstRow[x] = qRgba(qRed(px), qGreen(px), qBlue(px), 255);
            }
        }
        return result;
    }

    // Transparent background: dual-pass black vs white difference matting
    QImage imgBlack;
    if (!renderPassToImage(
            v3dView,
#if OCC_VERSION_HEX >= 0x070600
            glView,
#endif
            width,
            height,
            Quantity_NOC_BLACK,
            imgBlack))
    {
        return {};
    }

    QImage imgWhite;
    if (!renderPassToImage(
            v3dView,
#if OCC_VERSION_HEX >= 0x070600
            glView,
#endif
            width,
            height,
            Quantity_NOC_WHITE,
            imgWhite))
    {
        return {};
    }

    const int w = std::min(imgBlack.width(), imgWhite.width());
    const int h = std::min(imgBlack.height(), imgWhite.height());
    if (w <= 0 || h <= 0)
        return {};

    QImage result(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        const auto* rowB = reinterpret_cast<const QRgb*>(imgBlack.constScanLine(y));
        const auto* rowW = reinterpret_cast<const QRgb*>(imgWhite.constScanLine(y));
        auto* dstRow = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int rB = qRed(rowB[x]);
            const int gB = qGreen(rowB[x]);
            const int bB = qBlue(rowB[x]);
            const int rW = qRed(rowW[x]);
            const int gW = qGreen(rowW[x]);
            const int bW = qBlue(rowW[x]);

            const double diffMean = ((rW - rB) + (gW - gB) + (bW - bB)) / (3.0 * 255.0);
            const double alpha = std::clamp(1.0 - diffMean, 0.0, 1.0);
            const int a = std::clamp(static_cast<int>(std::lround(alpha * 255.0)), 0, 255);
            if (a == 0) {
                dstRow[x] = qRgba(0, 0, 0, 0);
            }
            else {
                const double invAlpha = 1.0 / alpha;
                const double fgR = 0.5 * (rB + (rW - (1.0 - alpha) * 255.0)) * invAlpha;
                const double fgG = 0.5 * (gB + (gW - (1.0 - alpha) * 255.0)) * invAlpha;
                const double fgB = 0.5 * (bB + (bW - (1.0 - alpha) * 255.0)) * invAlpha;
                const int r = std::clamp(static_cast<int>(std::lround(fgR)), 0, 255);
                const int g = std::clamp(static_cast<int>(std::lround(fgG)), 0, 255);
                const int b = std::clamp(static_cast<int>(std::lround(fgB)), 0, 255);
                dstRow[x] = qRgba(r, g, b, a);
            }
        }
    }

    return result;
}

bool ViewportScreenshot::captureCleanToClipboard(GuiDocument* guiDoc, ViewportScreenshotBackground bg)
{
    return captureCleanToClipboard(guiDoc, bg == ViewportScreenshotBackground::Transparent);
}

bool ViewportScreenshot::captureCleanToClipboard(GuiDocument* guiDoc, bool transparentBg)
{
    const QImage img = captureCleanImage(guiDoc, transparentBg);
    if (img.isNull())
        return false;

    QClipboard* clipboard = QApplication::clipboard();
    if (!clipboard)
        return false;

    auto* mimeData = new QMimeData;
    mimeData->setImageData(img);

    QByteArray pngBytes;
    QBuffer buffer(&pngBytes);
    if (buffer.open(QIODevice::WriteOnly) && img.save(&buffer, "PNG")) {
        mimeData->setData(QStringLiteral("PNG"), pngBytes);
        mimeData->setData(QStringLiteral("image/png"), pngBytes);
    }

    clipboard->setMimeData(mimeData);
    return true;
}

} // namespace Mayo

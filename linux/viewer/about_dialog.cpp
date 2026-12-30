#include "about_dialog.h"

#include "fits_version.h"

#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace nux {

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("About NuxStellar"));

    const auto label = [this](const QString& html) {
        auto* l = new QLabel(html, this);
        l->setTextFormat(Qt::RichText);
        l->setOpenExternalLinks(true);
        return l;
    };
    auto* logo = new QLabel(this);
    logo->setPixmap(windowIcon().pixmap(QSize(72, 72), devicePixelRatioF()));

    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(24, 20, 24, 20);
    box->setSpacing(8);
    box->addWidget(logo);
    box->addWidget(label(QStringLiteral("<span style='font-size:18pt; font-weight:600'>NuxStellar</span>")));
    box->addWidget(label(tr("Version %1").arg(QStringLiteral(FITS_VERSION_STR)) +
                         QStringLiteral("<br><span style='color:#8b93a0'>%1 · %2 · Qt %3</span>")
                             .arg(QStringLiteral(FITS_VERSION_GIT_SHA), QStringLiteral(FITS_VERSION_BUILD_DATE),
                                  QString::fromLatin1(qVersion()))));
    box->addWidget(label(tr("A fast FITS, XISF and camera RAW viewer. The Linux edition of WinStellar.")));
    box->addWidget(label(
        QStringLiteral("<a href='https://winstellar.fr'>winstellar.fr</a> &nbsp;·&nbsp; "
                       "<a href='https://github.com/caelo-works/winstellar/releases'>%1</a> &nbsp;·&nbsp; "
                       "<a href='https://github.com/caelo-works/winstellar/issues'>%2</a> &nbsp;·&nbsp; "
                       "<a href='https://www.gnu.org/licenses/gpl-3.0.html'>GPL-3.0</a>")
            .arg(tr("Releases"), tr("Report a problem"))));

    box->addSpacing(8);
    box->addWidget(label(QStringLiteral("<b>%1</b>").arg(tr("Keyboard shortcuts"))));
    auto* keys = new QFormLayout;
    keys->setHorizontalSpacing(24);
    keys->setVerticalSpacing(3);
    const std::pair<QString, QString> rows[] = {
        {QStringLiteral("Ctrl+O · Ctrl+Shift+O"), tr("Open a file · a folder")},
        {QStringLiteral("Ctrl+S"), tr("Export the image")},
        {QStringLiteral("← / →  ·  PgUp / PgDn"), tr("Previous / next frame")},
        {QStringLiteral("T"), tr("Folder table")},
        {QStringLiteral("F"), tr("Fit to window")},
        {QStringLiteral("1"), tr("Actual size (100 %)")},
        {QStringLiteral("+ / −"), tr("Zoom in / out (the wheel zooms too)")},
        {QStringLiteral("R  ·  Shift+R"), tr("Rotate 90° right / left")},
        {QStringLiteral("A"), tr("Measurements panel")},
        {QStringLiteral("H"), tr("Headers panel")},
        {QStringLiteral("Ctrl+H"), tr("Histogram and stretch sliders")},
    };
    for (const auto& [key, what] : rows)
        keys->addRow(label(QStringLiteral("<span style='color:#7dd3fc'>%1</span>").arg(key.toHtmlEscaped())),
                     label(what.toHtmlEscaped()));
    box->addLayout(keys);
    box->addWidget(label(QStringLiteral("<span style='color:#8b93a0'>%1</span>")
                             .arg(tr("Drag with the left mouse button to pan."))));
    box->setSizeConstraint(QLayout::SetFixedSize);
}

}  // namespace nux

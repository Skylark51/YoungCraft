#include "app/MainWindow.h"

#include "analysis/AnalysisEngine.h"
#include "app/ParseWorker.h"
#include "animation/AnimationController.h"
#include "export/ImageExporter.h"
#include "render/MoleculeView.h"
#include "ui/AnalysisPanel.h"
#include "ui/StyleEditorDialog.h"

#include <QActionGroup>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QIcon>
#include <QCloseEvent>
#include <QCursor>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenuBar>
#include <QPushButton>
#include <QProcess>
#include <QSettings>
#include <QScreen>
#include <QWindow>
#include <QTimer>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextEdit>
#include <QThread>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <functional>

namespace youngcraft {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setObjectName(QStringLiteral("YoungcraftMainWindow"));
    setWindowIcon(QIcon(QStringLiteral(":/youngcraft/icon.png")));
    m_style = StyleManager::load();
    // C-bound hydrogens are hidden per atom on file load, matching the toolbar.
    // Keep other H visible and allow the reset action to restore C-H.
    m_style.showHydrogen = true;
    createUi();
    setAcceptDrops(true);
    createMenus();
    createToolBar();
    qApp->installEventFilter(this);
    const QSettings settings;
    if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray())) {
        auto *target = QGuiApplication::screenAt(QCursor::pos());
        if (!target) target = screen();
        const QRect area = target->availableGeometry();
        resize(QSize(1400, 900).boundedTo(area.size()));
        move(area.topLeft() + QPoint((area.width()-width())/2, (area.height()-height())/2));
    }
    restoreState(settings.value(QStringLiteral("window/sidebarPanelState")).toByteArray());
    m_explorerDock->show();
    m_analysis->setCurrentTab(7);

    // Use Qt logical pixels throughout, including the native window frame.
    create();
    auto *fit = new QTimer(this);
    fit->setSingleShot(true);
    connect(fit, &QTimer::timeout, this, [this] {
        if (!screen() || isMaximized() || isFullScreen() || isMinimized()) return;
        const QRect area = screen()->availableGeometry();
        const QSize border = frameGeometry().size() - size();
        resize(size().boundedTo(area.size() - border));
        const QRect frame = frameGeometry();
        move(qBound(area.left(), frame.left(), qMax(area.left(), area.right()-frame.width()+1)),
             qBound(area.top(), frame.top(), qMax(area.top(), area.bottom()-frame.height()+1)));
    });
    auto watchScreen = [fit](QScreen *target) {
        if (!target) return;
        QObject::connect(target, &QScreen::availableGeometryChanged, fit,
                         qOverload<>(&QTimer::start), Qt::UniqueConnection);
        fit->start();
    };
    connect(windowHandle(), &QWindow::screenChanged, this, watchScreen);
    connect(windowHandle(), &QWindow::visibleChanged, fit, [fit](bool visible) {
        if (visible) fit->start();
    });
    watchScreen(screen());
    updateWindowTitle();
}

MainWindow::~MainWindow() {
    if (m_mmProcess) {
        QProcess *process = m_mmProcess;
        m_mmProcess = nullptr;
        process->disconnect(this);
        process->kill();
        process->waitForFinished(3000);
        delete process;
    }
}

} // namespace youngcraft

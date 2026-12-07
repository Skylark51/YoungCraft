#include "ui/SidebarButton.h"
#include "ui/AnalysisPanel.h"
#include "ui/ScanResultsDialog.h"

#include "analysis/AnalysisEngine.h"
#include "ui/PlotWidget.h"

#include <QDialog>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QFontDatabase>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace youngcraft {

namespace {

QString numberOrDash(double value, int decimals = 4) {
    return std::isfinite(value) ? QString::number(value, 'f', decimals) : QStringLiteral("—");
}

QTableWidgetItem *item(const QString &text) { return new QTableWidgetItem(text); }

} // namespace

QWidget *AnalysisPanel::makeGeometryTab() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    m_structureNotice = new QLabel(page);
    m_structureNotice->setObjectName(QStringLiteral("ResultStructureNotice"));
    m_structureNotice->setWordWrap(true);
    layout->addWidget(m_structureNotice);
    m_attachStructure = new QPushButton(QStringLiteral("구조 파일 연결…"), page);
    m_attachStructure->setObjectName(QStringLiteral("AttachResultStructure"));
    m_attachStructure->setToolTip(QStringLiteral("이 계산에 사용한 XYZ 또는 좌표가 포함된 출력 파일을 선택하세요."));
    layout->addWidget(m_attachStructure);
    connect(m_attachStructure, &QPushButton::clicked, this, &AnalysisPanel::structureFileRequested);
    m_openOptimizationGraph = new QPushButton(QStringLiteral("최적화 그래프..."),page);
    makeSidebarIconButton(m_openOptimizationGraph, UiIcon::Spectrum);
    m_openOptimizationGraph->setObjectName("OpenOptimizationGraph");
    m_openOptimizationGraph->setEnabled(false);
    layout->addWidget(m_openOptimizationGraph);
    m_optimizationResults=new QDialog(this);m_optimizationResults->setObjectName("OptimizationResultsDialog");
    m_optimizationResults->setWindowTitle(QStringLiteral("최적화 에너지 그래프"));m_optimizationResults->resize(900,600);
    auto *graphLayout=new QVBoxLayout(m_optimizationResults);
    m_framePlot = new PlotWidget(m_optimizationResults);
    graphLayout->addWidget(m_framePlot);
    connect(m_openOptimizationGraph,&QPushButton::clicked,this,[this]{m_optimizationResults->show();m_optimizationResults->raise();m_optimizationResults->activateWindow();});
    m_framePlot->setObjectName(QStringLiteral("OptimizationEnergyPlot"));
    m_framePlot->setEmptyMessage(QString());
    m_framePlot->hide();

    m_frameList = new QListWidget;
    m_frameList->setObjectName(QStringLiteral("FrameList"));
    layout->addWidget(m_frameList, 1);
    m_framePreviewPlot = new PlotWidget(page);
    m_framePreviewPlot->setObjectName(QStringLiteral("OptimizationEnergyPreview"));
    m_framePreviewPlot->setMinimumHeight(130);
    m_framePreviewPlot->setMaximumHeight(180);
    m_framePreviewPlot->hide();
    m_framePreviewPlot->setToolTip(QStringLiteral("에너지 점을 선택하면 해당 구조를 표시합니다. 전체 그래프에서 축과 내보내기를 설정할 수 있습니다."));
    layout->addWidget(m_framePreviewPlot);
    auto *right = new QVBoxLayout;
    m_frameInfo = new QLabel;
    m_frameInfo->setWordWrap(true);
    right->addWidget(m_frameInfo);
    m_frameSlider = new QSlider(Qt::Horizontal);
    m_frameSlider->setObjectName(QStringLiteral("FrameSlider"));
    m_frameSlider->setMinimum(0);
    m_frameSlider->setMaximum(0);
    right->addWidget(m_frameSlider);
    auto *buttons = new QHBoxLayout;
    auto *play = new QPushButton(QStringLiteral("재생 / 일시정지"));
    play->setObjectName(QStringLiteral("GeometryPlay"));
    makeSidebarIconButton(play, UiIcon::Play);
    auto *last = new QPushButton(QStringLiteral("최종 구조"));
    last->setObjectName(QStringLiteral("GeometryLastFrame"));
    makeSidebarIconButton(last, QStyle::SP_MediaSkipForward);
    buttons->addWidget(play); buttons->addWidget(last);
    right->addLayout(buttons);
    layout->addLayout(right);
    connect(m_frameList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) { setCurrentFrame(row); emit frameRequested(row); }
    });
    connect(m_frameSlider, &QSlider::valueChanged, this, [this](int value) {
        if (value >= 0 && value < m_frameList->count()) { setCurrentFrame(value); emit frameRequested(value); }
    });
    connect(play, &QPushButton::clicked, this, &AnalysisPanel::framePlayRequested);
    connect(last, &QPushButton::clicked, this, [this]() {
        if (m_frameList->count()) { const int frame = m_frameList->count() - 1; setCurrentFrame(frame); emit frameRequested(frame); }
    });
    connect(m_framePlot, &PlotWidget::pointClicked, this, [this](int point) {
        if (point >= 0 && point < m_energyFrames.size()) {
            const int frame = m_energyFrames[point]; setCurrentFrame(frame); emit frameRequested(frame);
        }
    });
    connect(m_framePreviewPlot, &PlotWidget::pointClicked, this, [this](int point) {
        if (point >= 0 && point < m_energyFrames.size()) {
            const int frame = m_energyFrames[point]; setCurrentFrame(frame); emit frameRequested(frame);
        }
    });
    return page;
}

void AnalysisPanel::fillFrameList() {
    const bool missing = m_data.molecule.isEmpty() && m_data.frames.isEmpty();
    m_structureNotice->setText(missing
        ? QStringLiteral("이 결과 파일에는 원자 좌표가 없습니다. 계산에 사용한 구조 파일을 연결하면 분자 구조를 볼 수 있습니다.")
        : m_data.structureFilePath.isEmpty() ? QString()
        : QStringLiteral("연결한 구조: %1 (결과 파일과 별도)").arg(QFileInfo(m_data.structureFilePath).fileName()));
    m_structureNotice->setToolTip(m_data.structureFilePath);
    m_structureNotice->setVisible((missing && hasTabData(4)) || !m_data.structureFilePath.isEmpty());
    m_attachStructure->setVisible(missing && hasTabData(4));
    const QSignalBlocker listBlocker(m_frameList), sliderBlocker(m_frameSlider);
    m_frameList->clear();
    m_energyFrames.clear();
    QVector<QPointF> series;
    double minimum = std::numeric_limits<double>::infinity();
    for (const auto &frame : m_data.frames)
        if (std::isfinite(frame.metrics.energyHartree)) minimum = std::min(minimum, frame.metrics.energyHartree);
    m_frameSlider->setMaximum(qMax(0, m_data.frames.size() - 1));
    m_frameSlider->setEnabled(m_data.frames.size() > 1);
    for (const auto *name : {"GeometryPlay", "GeometryLastFrame"})
        if (auto *button = findChild<QPushButton*>(name)) button->setEnabled(!m_data.frames.isEmpty());
    for (int i = 0; i < m_data.frames.size(); ++i) {
        const FrameMetrics &m = m_data.frames[i].metrics;
        if (std::isfinite(m.energyHartree)) {
            m_energyFrames.push_back(i);
            series.push_back({double(i + 1), (m.energyHartree - minimum) * 627.509474});
        }
        m_frameList->addItem(QStringLiteral("프레임 %1  |  step %2  |  %3")
                                 .arg(i + 1).arg(m.step).arg(AnalysisEngine::formatEnergy(m.energyHartree)));
    }
    m_framePlot->setSeries(series, QStringLiteral("Optimization step"), QStringLiteral("ΔE (kcal mol⁻¹)"));
    m_openOptimizationGraph->setEnabled(!series.isEmpty());
    if(series.isEmpty())m_optimizationResults->hide();
    m_framePlot->setVisible(!series.isEmpty());
    m_framePlot->setMarkers(series);
    m_framePreviewPlot->setSeries(series, QStringLiteral("Optimization step"), QStringLiteral("ΔE (kcal mol⁻¹)"));
    m_framePreviewPlot->setMarkers(series);
    m_framePreviewPlot->setVisible(!series.isEmpty());
    m_frameInfo->clear();
    if (!m_data.frames.isEmpty()) setCurrentFrame(m_data.frames.size() - 1);
}

void AnalysisPanel::setCurrentFrame(int index) {
    if(m_scanResults)m_scanResults->setSelectedFrame(index);
    m_currentIrcPoint = -1;
    for (int i = 0; i < m_data.ircPoints.size(); ++i)
        if (m_data.ircPoints[i].frameIndex == index) { m_currentIrcPoint = i; break; }
    if (m_ircList && m_ircPlot) {
        const QSignalBlocker blocker(m_ircList);
        m_ircList->setCurrentRow(m_currentIrcPoint);
        m_ircPlot->setSelectedPoint(m_currentIrcPoint);
    }
    int scan = -1;
    for (int i = 0; i < m_data.scanPoints.size(); ++i)
        if (m_data.scanPoints[i].frameIndex == index ||
            m_data.scanPoints[i].optimizationFrames.contains(index)) { scan = i; break; }
    m_currentScanPoint = scan;
    if (scan >= 0 && m_scanList) setCurrentScanPoint(scan);

    if (!m_frameList || index < 0 || index >= m_frameList->count()) return;
    const QSignalBlocker listBlocker(m_frameList), sliderBlocker(m_frameSlider);
    m_frameList->setCurrentRow(index);
    m_frameSlider->setValue(index);
    Molecule molecule = m_data.molecule;
    const auto &coordinates = m_data.frames[index].coordinates;
    if (coordinates.size() == molecule.atoms.size()) {
        for (int i = 0; i < molecule.atoms.size(); ++i) molecule.atoms[i].position = coordinates[i];
        setCoordinateMolecule(molecule);
    }
    int point = m_energyFrames.indexOf(index);

    m_framePlot->setSelectedPoint(point);
    m_framePreviewPlot->setSelectedPoint(point);
    m_framePlot->setToolTip(point >= 0 ? QStringLiteral("프레임 %1 | E = %2 Hartree")
        .arg(m_energyFrames[point] + 1).arg(m_data.frames[m_energyFrames[point]].metrics.energyHartree, 0, 'f', 9) : QString());
    const FrameMetrics &metrics = m_data.frames[index].metrics;
    m_frameInfo->setText(QStringLiteral("프레임 %1 / %2\n에너지: %3\n최대/RMS force: %4 / %5\n최대/RMS displacement: %6 / %7")
                             .arg(index + 1).arg(m_data.frames.size()).arg(AnalysisEngine::formatEnergy(metrics.energyHartree))
                             .arg(numberOrDash(metrics.maxForce, 6)).arg(numberOrDash(metrics.rmsForce, 6))
                             .arg(numberOrDash(metrics.maxDisplacement, 6)).arg(numberOrDash(metrics.rmsDisplacement, 6)));
}

} // namespace youngcraft

#include "app/MainWindow.h"
#include "io/StructureReader.h"
#include <QComboBox>

#include "analysis/AnalysisEngine.h"
#include "animation/AnimationController.h"
#include "app/ParseWorker.h"
#include "animation/AnimationController.h"
#include "export/ImageExporter.h"
#include <QtMath>
#include "render/MoleculeView.h"
#include "ui/AnalysisPanel.h"
#include "ui/StyleEditorDialog.h"
#include "ui/ReactionCaptureDialog.h"
#include "ui/MultiCaptureDialog.h"
#include "ui/MechanismAnimationDialog.h"
#include <QTabWidget>
#include "export/ReactionCapture.h"
#include <QInputDialog>

#include <QActionGroup>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QSaveFile>
#include <QImageWriter>
#include <cmath>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextEdit>
#include <QThread>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <functional>

namespace youngcraft {

void MainWindow::openMechanismAnimation() {
    for(auto *dialog:findChildren<MechanismAnimationDialog *>("MechanismAnimationDialog")) {
        dialog->show();dialog->raise();dialog->activateWindow();return;
    }
    QVector<MechanismStep> steps;
    auto append=[&](MainWindow *owner){
        for(int i=0;i<owner->m_documentTabs->count();++i){const auto document=owner->m_documents.value(owner->m_documentTabs->widget(i));
            if(!document||!document->view||document->view->molecule().isEmpty())continue;
            MechanismStep step;step.name=owner->m_documentTabs->tabText(i);step.path=document->path;step.molecule=document->view->molecule();steps.push_back(step);
        }
    };
    append(this);
    for(auto *widget:QApplication::topLevelWidgets())if(auto *owner=qobject_cast<MainWindow *>(widget);owner&&owner!=this&&!owner->isRetainedClosedWindow())append(owner);
    (new MechanismAnimationDialog(m_view->style(),steps,this))->show();
}

void MainWindow::openReactionCapture() {
    if (ReactionCapture::companionPaths(m_currentFile).isEmpty()) {
        openMultiCapture();
        return;
    }
    for(auto *dialog:findChildren<QDialog *>(QStringLiteral("ReactionCaptureDialog"))) {
        if(dialog->property("tsPath").toString()==m_currentFile) {dialog->show();dialog->raise();dialog->activateWindow();return;}
    }
    auto *dialog=new ReactionCaptureDialog(m_data,m_view,m_analysis->frequencyAmplitude(),
        m_analysis->frequencyCycleTime(),m_analysis->recountBondsEnabled(),this);
    dialog->show();
    auto *button=new QPushButton(QStringLiteral("열린 창·탭 다중 캡처"),dialog);
    dialog->layout()->addWidget(button);
    connect(button,&QPushButton::clicked,this,&MainWindow::openMultiCapture);
}

void MainWindow::openMultiCapture() {
    QVector<CaptureSource> sources;
    QVector<MainWindow *> windows{this};
    for(auto *widget:QApplication::topLevelWidgets())if(auto *window=qobject_cast<MainWindow *>(widget);window&&window!=this&&!window->isRetainedClosedWindow())windows<<window;
    for(auto *window:windows) {
        for(int i=0;i<window->m_documentTabs->count();++i) {
            const auto document=window->m_documents.value(window->m_documentTabs->widget(i));
            if(!document || !document->view || document->view->molecule().isEmpty())continue;
            auto *view=document->view;
            auto data=document->data;auto snapshot=view->molecule();const int current=window->m_documentTabs->currentIndex()==i?window->m_currentFrame:document->frame;
            if(current>=0&&current<data.frames.size()){const auto frame=data.frames[current];for(int atom=0;atom<snapshot.atoms.size();++atom)if(frame.mullikenSpin.size()==snapshot.atoms.size())snapshot.atoms[atom].spinDensity=frame.mullikenSpin[atom];
                data.frames={frame};data.scfEnergies.clear();if(std::isfinite(frame.metrics.energyHartree))data.scfEnergies<<frame.metrics.energyHartree;}
            data.molecule=snapshot;
            sources.push_back({QFileInfo(document->path).completeBaseName().isEmpty()?window->m_documentTabs->tabText(i):QFileInfo(document->path).completeBaseName(),snapshot,view->style(),view->cameraState(),data});
        }
    }
    (new MultiCaptureDialog(sources,this))->show();
}

void MainWindow::copyImage() {
    const auto pixels = m_view->size().scaled(3000, 3000, Qt::KeepAspectRatio);
    const auto rendered = m_view->imageAtSize(pixels, true);
    const QRect bounds = ImageExporter::contentBounds(rendered);
    const int padding = m_animation->isPlaying()
        ? qMax(2, qCeil(qMax(bounds.width(), bounds.height()) * 0.02)) : 0;
    const auto image = ImageExporter::cropToContent(rendered, padding);
    if (image.isNull()) { setStatus(QStringLiteral("고해상도 그림을 렌더링할 수 없습니다")); return; }
    ImageExporter::copyToClipboard(image);
    setStatus(QStringLiteral("투명 배경 고해상도 그림을 복사했습니다 (%1 × %2 px, 600 dpi)").arg(image.width()).arg(image.height()));
}

void MainWindow::saveStructure() {
    if(m_view->molecule().isEmpty()){setStatus(QStringLiteral("저장할 구조가 없습니다"));return;}
    QDialog choice(this);choice.setObjectName("SaveStructureChoice");choice.setWindowTitle(QStringLiteral("저장 형식 선택"));
    auto *layout=new QVBoxLayout(&choice);layout->addWidget(new QLabel(QStringLiteral("무엇을 저장할까요?"),&choice));
    auto *picture=new QPushButton(QStringLiteral("그림 저장"),&choice);picture->setObjectName("SavePictureChoice");
    auto *xyz=new QPushButton(QStringLiteral("XYZ 좌표 저장"),&choice);xyz->setObjectName("SaveXYZChoice");
    layout->addWidget(picture);layout->addWidget(xyz);
    if (m_crystal && !m_crystal->sourceCif.isEmpty()) {
        auto *cif = new QPushButton(QStringLiteral("CIF 결정구조 저장"), &choice);
        cif->setObjectName("SaveCIFChoice");
        layout->addWidget(cif);
        connect(cif, &QPushButton::clicked, &choice, [this, &choice] {
            if (m_crystalMode->currentIndex() != 0) {
                QMessageBox::warning(this, QStringLiteral("CIF 저장"),
                    QStringLiteral("비대칭 단위 표시에서 좌표를 편집하고 저장하세요."));
                return;
            }
            const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("CIF 저장"),
                QStringLiteral("structure.cif"), QStringLiteral("CIF (*.cif)"));
            if (path.isEmpty()) return;
            QString error;
            if (!StructureReader::saveCif(path, *m_crystal, m_view->molecule(), &error)) {
                QMessageBox::warning(this, QStringLiteral("CIF 저장 실패"), error);
                return;
            }
            setStatus(QStringLiteral("CIF 저장 완료. 원문의 변위·거리·각도 등 파생 데이터는 재계산하지 않았습니다: %1").arg(path));
            choice.reject();
        });
    }

    auto *cancel=new QDialogButtonBox(QDialogButtonBox::Cancel,&choice);cancel->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("취소"));layout->addWidget(cancel);
    bool coordinates=false;
    connect(picture,&QPushButton::clicked,&choice,&QDialog::accept);
    connect(xyz,&QPushButton::clicked,&choice,[&]{coordinates=true;choice.accept();});
    connect(cancel,&QDialogButtonBox::rejected,&choice,&QDialog::reject);
    if(choice.exec()!=QDialog::Accepted)return;
    if(coordinates)saveXYZ();else saveImage();
}

void MainWindow::saveXYZ() {
    const auto molecule=m_view->molecule();
    if(molecule.isEmpty()){setStatus(QStringLiteral("저장할 구조가 없습니다"));return;}
    QString text=QStringLiteral("%1\n%2\n").arg(molecule.atoms.size()).arg(molecule.title.simplified());
    for(const auto &atom:molecule.atoms){
        if(!std::isfinite(atom.position.x())||!std::isfinite(atom.position.y())||!std::isfinite(atom.position.z())){
            QMessageBox::warning(this,QStringLiteral("XYZ 저장 실패"),QStringLiteral("유효하지 않은 원자 좌표가 있습니다."));return;
        }
        text+=QStringLiteral("%1 %2 %3 %4\n").arg(atom.element.isEmpty()?elementSymbol(atom.atomicNumber):atom.element)
            .arg(atom.position.x(),0,'f',8).arg(atom.position.y(),0,'f',8).arg(atom.position.z(),0,'f',8);
    }
    QString path=QFileDialog::getSaveFileName(this,QStringLiteral("XYZ 좌표 저장"),QStringLiteral("structure.xyz"),QStringLiteral("XYZ 좌표 (*.xyz)"));
    if(path.isEmpty())return;
    if(QFileInfo(path).suffix().compare(QStringLiteral("xyz"),Qt::CaseInsensitive)!=0)path+=QStringLiteral(".xyz");
    QSaveFile file(path);const auto bytes=text.toUtf8();
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){
        QMessageBox::warning(this,QStringLiteral("XYZ 저장 실패"),file.errorString());return;
    }
    setStatus(QStringLiteral("XYZ 저장 완료: %1 (%2개 원자)").arg(path).arg(molecule.atoms.size()));
}

void MainWindow::saveImage() {
    if (m_view->molecule().isEmpty()) { setStatus(QStringLiteral("저장할 구조가 없습니다")); return; }
    QString filters=QStringLiteral("PNG 그림 (*.png);;GIF 그림 (*.gif);;JPEG 그림 (*.jpg *.jpeg);;TIFF 그림 (*.tif *.tiff);;BMP 그림 (*.bmp)");
    if(QImageWriter::supportedImageFormats().contains("webp"))filters+=QStringLiteral(";;WebP 그림 (*.webp)");
    QFileDialog dialog(this, QStringLiteral("그림 저장"));
    dialog.setObjectName(QStringLiteral("ImageSaveDialog"));
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters(filters.split(QStringLiteral(";;")));
    dialog.selectNameFilter(QStringLiteral("PNG 그림 (*.png)"));
    dialog.setDefaultSuffix(QStringLiteral("png"));
    auto *options = new QWidget(&dialog);
    auto *form = new QFormLayout(options);
    form->setContentsMargins(0, 4, 0, 0);
    auto *longEdgeControl = new QSpinBox(options);
    longEdgeControl->setObjectName(QStringLiteral("ImageSaveLongEdge"));
    longEdgeControl->setRange(512, 8192);
    longEdgeControl->setSingleStep(256);
    longEdgeControl->setValue(3000);
    longEdgeControl->setSuffix(QStringLiteral(" px"));
    longEdgeControl->setToolTip(QStringLiteral("긴 변의 픽셀 수. GIF를 제외한 그림에는 600 dpi 정보를 포함합니다."));
    auto *transparentControl = new QCheckBox(QStringLiteral("투명 배경"), options);
    transparentControl->setObjectName(QStringLiteral("ImageSaveTransparent"));
    transparentControl->setChecked(true);
    transparentControl->setToolTip(QStringLiteral("PNG·GIF·TIFF·WebP에서 사용할 수 있습니다."));
    auto *preset = new QComboBox(options);
    preset->setObjectName("PublicationPreset");
    preset->addItems({tr("현재 화면 스타일"), tr("논문 · 흰 배경 · 원소 기호"),
                      tr("논문 · 투명 배경 · 구조만"), tr("발표 · 흰 배경 · 원자 번호")});
    connect(preset, &QComboBox::currentIndexChanged, options, [=](int index) {
        longEdgeControl->setValue(index == 0 ? 3000 : index == 3 ? 1920 : 4096);
        transparentControl->setChecked(index == 0 || index == 2);
    });
    form->addRow(tr("출력 프리셋"), preset);
    form->addRow(QStringLiteral("그림 크기"), longEdgeControl);
    form->addRow(transparentControl);
    if (auto *grid = qobject_cast<QGridLayout *>(dialog.layout()))
        grid->addWidget(options, grid->rowCount(), 0, 1, grid->columnCount());
    else dialog.layout()->addWidget(options);
    connect(&dialog, &QFileDialog::filterSelected, &dialog, [&](const QString &filter) {
        const QString extension = filter.contains("TIFF") ? "tif" : filter.contains("JPEG") ? "jpg"
            : filter.contains("GIF") ? "gif" : filter.contains("BMP") ? "bmp" : filter.contains("WebP") ? "webp" : "png";
        dialog.setDefaultSuffix(extension);
        transparentControl->setEnabled(extension != "jpg" && extension != "bmp");
    });
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    const QString selected = dialog.selectedNameFilter();
    QString path = dialog.selectedFiles().first();
    if (path.isEmpty()) return;
    if(QFileInfo(path).suffix().isEmpty()){
        const QString extension=selected.contains("TIFF")?"tif":selected.contains("JPEG")?"jpg":selected.contains("GIF")?"gif":selected.contains("BMP")?"bmp":selected.contains("WebP")?"webp":"png";
        path+=QStringLiteral(".")+extension;
    }
    const auto suffix=QFileInfo(path).suffix().toLower();
    const int longEdge = longEdgeControl->value();
    const bool transparent = transparentControl->isChecked() &&
        (suffix=="png"||suffix=="gif"||suffix=="tif"||suffix=="tiff"||suffix=="webp");
    QString error;
    const auto pixels = m_view->size().scaled(longEdge, longEdge, Qt::KeepAspectRatio);
    const auto original = m_view->style();
    const int mode = preset->currentIndex();
    if (mode) {
        auto print = original;
        print.background = Qt::white;
        print.labelColor = Qt::black;
        print.showAxes = false;
        print.showLabels = mode == 3;
        print.showElementSymbols = mode == 1;
        print.showProperties = false;
        m_view->setStyle(print);
    }
    const auto image = m_view->imageAtSize(pixels, transparent);
    if (mode) m_view->setStyle(original);
    if (image.isNull()) { QMessageBox::warning(this, QStringLiteral("그림 저장 실패"), QStringLiteral("이 해상도로 렌더링할 수 없습니다. 픽셀 수를 줄여주세요.")); return; }
    if (ImageExporter::saveImage(image, path, 1, transparent, &error)) setStatus((suffix=="gif"?QStringLiteral("그림 저장 완료: %1 (%2 × %3 px)"):QStringLiteral("그림 저장 완료: %1 (%2 × %3 px, 600 dpi)")).arg(path).arg(image.width()).arg(image.height()));
    else QMessageBox::warning(this, QStringLiteral("그림 저장 실패"), error);
}

} // namespace youngcraft

#include "ui/MultiCaptureDialog.h"
#include "ui/CaptureRotationControls.h"
#include "export/ImageExporter.h"
#include <QBuffer>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QScrollArea>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>

namespace youngcraft {
MultiCaptureDialog::MultiCaptureDialog(const QVector<CaptureSource> &sources,QWidget *parent)
    :QDialog(parent),m_sources(sources) {
    setAttribute(Qt::WA_DeleteOnClose);setObjectName("MultiCaptureDialog");setWindowTitle(QStringLiteral("논문 그림 / 반응 비교"));resize(1260,900);
    auto *layout=new QVBoxLayout(this);
    auto *help=new QLabel(QStringLiteral("첫 구조가 원자 대응 기준이에요. 핵심 원자는 첫 그림에서 선택하세요. 우클릭 회전, 휠 확대, Ctrl+우클릭 이동. 파일별 캡처 이름은 목록에서 편집할 수 있어요."));help->setWordWrap(true);layout->addWidget(help);
    m_list=new QListWidget;m_list->setObjectName("CaptureSources");m_list->setMaximumHeight(105);layout->addWidget(m_list);
    auto *scroll=new QScrollArea;scroll->setWidgetResizable(true);auto *canvas=new QWidget;canvas->setProperty("sidebarPatternPaper",true);m_grid=new QGridLayout(canvas);scroll->setWidget(canvas);layout->addWidget(scroll,1);
    for(int i=0;i<sources.size();++i) {
        auto *item=new QListWidgetItem(sources[i].name,m_list);item->setFlags(item->flags()|Qt::ItemIsUserCheckable|Qt::ItemIsEditable);item->setCheckState(Qt::Checked);
        auto *name=new QLabel(sources[i].name,canvas);name->setWordWrap(true);name->setAlignment(Qt::AlignLeft|Qt::AlignTop);auto policy=name->sizePolicy();policy.setHorizontalPolicy(QSizePolicy::Ignored);name->setSizePolicy(policy);m_names.push_back(name);
        auto *view=new MoleculeView(canvas);view->setProperty("publicationCapture",true);view->setMinimumSize(260,240);view->setStyle(sources[i].style);view->setMolecule(sources[i].molecule);view->setCameraState(sources[i].camera);
        m_views.push_back(view);
        connect(view,&MoleculeView::cameraChanged,this,[this,view]{synchronize(view);});
    }
    createPublicationControls(layout);
    m_rotationControls=captureRotationControls(m_views,this,[this]{for(int i=0;i<m_views.size();++i)m_views[i]->setCameraState(m_sources[i].camera);});layout->addWidget(m_rotationControls);
    auto *buttons=new QHBoxLayout;layout->addLayout(buttons);
    m_width=new QDoubleSpinBox;m_width->setRange(1,30);m_width->setValue(5);m_width->setSuffix(QStringLiteral(" cm / 그림"));buttons->addWidget(m_width);
    for(bool save:{false,true}) {auto *button=new QPushButton(save?QStringLiteral("선택한 PNG 모두 저장"):QStringLiteral("선택한 그림 한 줄 복사"));button->setObjectName(save?"SaveMultiCapture":"CopyMultiCapture");buttons->addWidget(button);connect(button,&QPushButton::clicked,this,[this,save]{exportPanels(save);});}
    m_status=new QLabel;layout->addWidget(m_status);
    connect(m_list,&QListWidget::itemChanged,this,[this](QListWidgetItem *item){const int i=m_list->row(item);m_names[i]->setText(item->text());m_sources[i].name=item->text();arrange();});
    proposeMappings();arrange();
}
void MultiCaptureDialog::arrange() {
    while(auto *item=m_grid->takeAt(0))delete item;
    for(int row=0;row<m_grid->rowCount();++row)m_grid->setRowStretch(row,0);
    int n=0;for(int i=0;i<m_views.size();++i) {const bool checked=m_list->item(i)->checkState()==Qt::Checked;m_names[i]->setVisible(checked);m_views[i]->setVisible(checked);if(checked){m_grid->addWidget(m_names[i],2*(n/3),n%3);m_grid->addWidget(m_views[i],2*(n/3)+1,n%3);++n;}}
    for(int column=0;column<3;++column)m_grid->setColumnStretch(column,column<qMin(3,n)?1:0);
    for(int row=0;row<(n+2)/3;++row)m_grid->setRowStretch(2*row+1,1);
    m_status->setText(QStringLiteral("%1개 선택 · 투명 PNG · 원본 구조는 변경하지 않습니다.").arg(n));
}
void MultiCaptureDialog::synchronize(MoleculeView *source) {
    if(m_updating)return;
    const auto camera=source->cameraState();
    // Convert the local bounding-box offset to a world target. Preserve physical scale.
    auto center=[](const Molecule &m){QVector3D low,high;bool first=true;for(const auto &a:m.atoms){if(first){low=high=a.position;first=false;}for(int k=0;k<3;++k){low[k]=qMin(low[k],a.position[k]);high[k]=qMax(high[k],a.position[k]);}}return (low+high)*.5f;};
    const auto target=center(source->molecule())+camera.centerOffset;
    for(int i=0;i<m_views.size();++i)if(m_list->item(i)->checkState()==Qt::Checked){auto local=camera;local.centerOffset=target-center(m_views[i]->molecule());m_views[i]->setCameraState(local);}
}
QVector<QImage> MultiCaptureDialog::renderPanels() {
    QVector<QImage> images;QRect bounds;
    int selected=0;for(int i=0;i<m_list->count();++i)selected+=m_list->item(i)->checkState()==Qt::Checked;
    if(qint64(selected)*m_pixels->value()*m_pixels->value()>64000000)return {};
    for(int i=0;i<m_views.size();++i)if(m_list->item(i)->checkState()==Qt::Checked) {
        auto image=m_views[i]->imageAtSize({m_pixels->value(),m_pixels->value()},true,true);
        if(image.isNull())return {};
        bounds=bounds.united(ImageExporter::contentBounds(image));images.push_back(image);
    }
    if(images.isEmpty() || bounds.isEmpty())return {};
    bounds=bounds.adjusted(-12,-12,12,12).intersected(images.first().rect());
    const int pixels=m_pixels->value();
    for(auto &image:images) {
        image=image.copy(bounds).scaledToWidth(pixels,Qt::SmoothTransformation);const int dpm=qRound(pixels*100/m_width->value());image.setDotsPerMeterX(dpm);image.setDotsPerMeterY(dpm);
    }
    return images;
}
void MultiCaptureDialog::exportPanels(bool save,const QString &targetDirectory) {
    if(m_list->count()==0)return;
    QString directory=targetDirectory;
    if(save && directory.isEmpty()){directory=QFileDialog::getExistingDirectory(this,QStringLiteral("다중 캡처 저장 위치"));if(directory.isEmpty())return;}
    const auto images=renderPanels();if(images.isEmpty()){m_status->setText(QStringLiteral("구조를 선택하거나 렌더링 상태를 확인하세요."));return;}
    if(save) {
        if(!QDir(directory).exists()){m_status->setText(QStringLiteral("기존 저장 폴더를 선택하세요."));return;}
        QStringList paths;QSet<QString> unique;
        for(int i=0;i<m_views.size();++i)if(m_list->item(i)->checkState()==Qt::Checked){
            QString stem=m_sources[i].name.trimmed();stem.replace(QRegularExpression("[<>:\"/\\\\|?*\\x00-\\x1f]"),"_");
            while(stem.endsWith('.')||stem.endsWith(' '))stem.chop(1);
            if(stem.isEmpty()||QRegularExpression("^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])$",QRegularExpression::CaseInsensitiveOption).match(stem).hasMatch()){m_status->setText(QStringLiteral("목록에서 유효한 저장 이름을 지정하세요."));return;}
            const QString path=QDir(directory).filePath(stem+".png");
            if(unique.contains(path.toCaseFolded())){m_status->setText(QStringLiteral("같은 저장 이름이 있어요. 목록의 이름을 수정하세요: ")+stem);return;}
            unique.insert(path.toCaseFolded());paths<<path;
        }
        for(const auto &path:paths)if(QFileInfo::exists(path)){m_status->setText(QStringLiteral("기존 파일을 보존했어요. 저장 이름이나 위치를 바꾸세요: ")+path);return;}
        for(int n=0;n<paths.size();++n){QSaveFile file(paths[n]);file.setDirectWriteFallback(false);
            if(!file.open(QIODevice::WriteOnly)||!images[n].save(&file,"PNG")||!file.commit()){m_status->setText(QStringLiteral("PNG 저장 실패: ")+paths[n]);return;}}
        m_status->setText(QStringLiteral("저장 완료: ")+directory);return;
    }
    // Bound the composite allocation for large selections.
    const int cell=qMin(images.first().width(),qMax(1,16000/int(images.size())));
    const int height=qMax(1,qRound(double(images.first().height())*cell/images.first().width()));
    QImage row(cell*images.size(),height,QImage::Format_ARGB32);row.fill(Qt::transparent);const int dpm=qRound(cell*100/m_width->value());row.setDotsPerMeterX(dpm);row.setDotsPerMeterY(dpm);QPainter p(&row);
    QString html=QStringLiteral("<html><body><p style='white-space:nowrap'>");
    for(int i=0;i<images.size();++i){p.drawImage(QRect(i*cell,0,cell,height),images[i]);QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);images[i].save(&buffer,"PNG");html+=QStringLiteral("<img src='data:image/png;base64,%1' style='width:%2cm;height:%3cm'>").arg(QString::fromLatin1(bytes.toBase64())).arg(m_width->value(),0,'f',4).arg(images[i].height()*m_width->value()/images[i].width(),0,'f',4);}
    p.end();html+="</p></body></html>";
    ImageExporter::copyToClipboard(row);auto *mime=new QMimeData;const auto *original=QApplication::clipboard()->mimeData();for(const auto &format:original->formats())mime->setData(format,original->data(format));mime->setHtml(html);QApplication::clipboard()->setMimeData(mime);
    m_status->setText(QStringLiteral("%1개 그림 복사 완료 · 각 %2 cm").arg(images.size()).arg(m_width->value()));
}
}

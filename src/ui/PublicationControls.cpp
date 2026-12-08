#include "ui/MultiCaptureDialog.h"
#include "ui/MechanismAnimationDialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <numeric>

namespace youngcraft {
using namespace publication;
void MultiCaptureDialog::createPublicationControls(QVBoxLayout *layout) {
    auto *tabs=new QTabWidget;tabs->setObjectName("PublicationControls");layout->addWidget(tabs);
    auto page=[&](const QString &name){auto *w=new QWidget;auto *l=new QHBoxLayout(w);tabs->addTab(w,name);return l;};
    auto button=[&](QHBoxLayout *l,const QString &name,const char *id,auto callback){auto *b=new QPushButton(name);b->setObjectName(id);l->addWidget(b);connect(b,&QPushButton::clicked,this,callback);return b;};
    auto *style=page(QStringLiteral("논문 / Figure"));
    m_preset=new QComboBox;m_preset->setObjectName("PublicationPreset");m_preset->addItems({QStringLiteral("원본 스타일"),QStringLiteral("논문 컬러"),QStringLiteral("논문 흑백")});style->addWidget(m_preset);
    connect(m_preset,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{applyPublicationStyle();});
    m_atomLabels=new QCheckBox(QStringLiteral("원자 번호"));m_atomLabels->setObjectName("PublicationAtomLabels");style->addWidget(m_atomLabels);
    m_spinLabels=new QCheckBox(QStringLiteral("Mulliken spin"));m_spinLabels->setObjectName("PublicationSpinLabels");style->addWidget(m_spinLabels);
    m_distanceLabels=new QCheckBox(QStringLiteral("결합거리"));style->addWidget(m_distanceLabels);
    for(auto *c:{m_atomLabels,m_spinLabels,m_distanceLabels})connect(c,&QCheckBox::toggled,this,[this]{refreshAnalysis();});
    style->addWidget(new QLabel(QStringLiteral("PNG 너비")));m_pixels=new QSpinBox;m_pixels->setObjectName("PublicationPixels");m_pixels->setRange(256,4096);m_pixels->setValue(1400);m_pixels->setSuffix(" px");style->addWidget(m_pixels);
    auto *mapping=page(QStringLiteral("원자 대응 / 정렬"));
    button(mapping,QStringLiteral("자동 대응 제안"),"ProposePublicationMapping",[this]{proposeMappings();});
    button(mapping,QStringLiteral("대응 검토 / 수정"),"EditPublicationMapping",[this]{editMapping();});
    button(mapping,QStringLiteral("핵심 원자 RMSD 정렬"),"AlignPublicationStructures",[this]{alignStructures();});
    button(mapping,QStringLiteral("공통 배율 맞춤"),"FitPublicationCamera",[this]{fitCommonCamera();});
    auto *focus=page(QStringLiteral("활성 부위 / Spin"));
    m_shells=new QSpinBox;m_shells->setRange(0,5);m_shells->setSuffix(QStringLiteral(" 결합 범위"));focus->addWidget(m_shells);
    m_focusMode=new QComboBox;m_focusMode->addItems({QStringLiteral("전체 표시"),QStringLiteral("선택 부위만"),QStringLiteral("주변 반투명")});m_focusMode->setObjectName("PublicationFocusMode");focus->addWidget(m_focusMode);
    button(focus,QStringLiteral("첫 그림의 선택 적용"),"ApplyPublicationFocus",[this]{m_focus=m_views.isEmpty()?QSet<int>{}:m_views.first()->analysisSelection();applyFocus(m_focusMode->currentIndex());});
    m_surfaceMode=new QComboBox;m_surfaceMode->addItems({QStringLiteral("등가면 끄기"),QStringLiteral("Spin density"),QStringLiteral("추적 궤도")});focus->addWidget(m_surfaceMode);
    m_iso=new QDoubleSpinBox;m_iso->setObjectName("PublicationIsovalue");m_iso->setDecimals(4);m_iso->setRange(.0001,2);m_iso->setSingleStep(.001);m_iso->setValue(.005);focus->addWidget(m_iso);
    m_iso->setToolTip(QStringLiteral("공통 등가면 값. Spin density: e/bohr³, MO: 원자 단위. Mulliken spin은 원자별 적분 population이에요."));
    button(focus,QStringLiteral("Spin cube 연결"),"LoadPublicationSpinCube",[this]{loadCube(false);});
    connect(m_iso,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{updateSurfaces();});
    connect(m_surfaceMode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{updateSurfaces();});
    auto *analysis=page(QStringLiteral("분석 / 저장"));
    button(analysis,QStringLiteral("Wiberg 변화"),"PublicationBondAnalysis",[this]{showBondAnalysis();});
    button(analysis,QStringLiteral("궤도 cube 추가"),"LoadPublicationOrbitalCube",[this]{loadCube(true);});
    button(analysis,QStringLiteral("궤도 추적"),"PublicationOrbitalTracking",[this]{showOrbitalTracking();});
    button(analysis,QStringLiteral("분석 영상"),"PublicationAnimation",[this]{openAnnotatedAnimation();});
    button(analysis,QStringLiteral("그림 세션 저장"),"SaveFigureSession",[this]{const auto path=QFileDialog::getSaveFileName(this,QStringLiteral("그림 세션 저장"),{},"Youngcraft figure (*.ycfigure)");if(!path.isEmpty())saveSession(path);});
    button(analysis,QStringLiteral("그림 세션 열기"),"LoadFigureSession",[this]{const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("그림 세션 열기"),{},"Youngcraft figure (*.ycfigure)");if(!path.isEmpty())loadSession(path);});
    if(!m_views.isEmpty())connect(m_views.first(),&MoleculeView::atomSelectionChanged,this,[this]{if(!m_updating)refreshAnalysis();});
}
void MultiCaptureDialog::proposeMappings() {
    m_mappings.clear();m_confirmed.clear();m_fits.fill(Fit{},m_sources.size());m_spinGrids.resize(m_sources.size());m_orbitalGrids.resize(m_sources.size());m_displayGrids.resize(m_sources.size());
    if(m_sources.isEmpty())return;int ambiguous=0,missing=0;
    for(int i=0;i<m_sources.size();++i){auto matchResult=match(m_sources.first().molecule,m_sources[i].molecule);
        if(i==0){matchResult.referenceToMoving.resize(m_sources[0].molecule.atoms.size());std::iota(matchResult.referenceToMoving.begin(),matchResult.referenceToMoving.end(),0);matchResult.ambiguous=0;}
        m_mappings<<matchResult.referenceToMoving;m_confirmed<<(matchResult.ambiguous==0);ambiguous+=matchResult.ambiguous;
        missing+=int(std::count(matchResult.referenceToMoving.begin(),matchResult.referenceToMoving.end(),-1));}
    m_updating=true;for(int i=0;i<m_views.size();++i){m_views[i]->setMolecule(m_sources[i].molecule);m_views[i]->setCameraState(m_sources[i].camera);}m_updating=false;
    refreshAnalysis();updateSurfaces();
    if(m_status)m_status->setText(QStringLiteral("대응 제안: 대칭 후보 %1개, 대응 없는 원자 %2개. 대칭 후보는 대응 검토에서 확인하세요.").arg(ambiguous).arg(missing));
}
void MultiCaptureDialog::editMapping() {
    const int stage=m_list->currentRow();if(stage<=0||stage>=m_sources.size()){m_status->setText(QStringLiteral("목록에서 두 번째 이후 구조를 선택하세요."));return;}
    QDialog dialog(this);dialog.setWindowTitle(QStringLiteral("원자 대응 검토 — 기준 원자 → 현재 구조 원자"));dialog.resize(600,650);auto *l=new QVBoxLayout(&dialog);
    l->addWidget(new QLabel(QStringLiteral("원소와 원자 중복을 검사해요. 대응 없음은 원자 출입을 나타내요.")));
    auto *table=new QTableWidget(m_sources[0].molecule.atoms.size(),2);table->setHorizontalHeaderLabels({QStringLiteral("기준 원자"),QStringLiteral("대응 원자")});l->addWidget(table);QVector<QComboBox*> choices;
    for(int i=0;i<table->rowCount();++i){const auto &a=m_sources[0].molecule.atoms[i];auto *item=new QTableWidgetItem(QString("%1 %2").arg(i+1).arg(a.element));item->setFlags(item->flags()&~Qt::ItemIsEditable);table->setItem(i,0,item);
        auto *c=new QComboBox;c->addItem(QStringLiteral("대응 없음"),-1);for(int j=0;j<m_sources[stage].molecule.atoms.size();++j){const auto &b=m_sources[stage].molecule.atoms[j];if(a.atomicNumber==b.atomicNumber)c->addItem(QString("%1 %2").arg(j+1).arg(b.element),j);}c->setCurrentIndex(c->findData(m_mappings[stage][i]));table->setCellWidget(i,1,c);choices<<c;}
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);auto *error=new QLabel;l->addWidget(error);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);l->addWidget(buttons);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{QVector<int> map;for(auto *c:choices)map<<c->currentData().toInt();if(!validMapping(m_sources[0].molecule,m_sources[stage].molecule,map)){error->setText(QStringLiteral("같은 원자에 중복 대응했어요. 대응을 수정하세요."));return;}m_mappings[stage]=map;m_confirmed[stage]=true;dialog.accept();});
    if(dialog.exec()==QDialog::Accepted)m_status->setText(QStringLiteral("원자 대응을 확정했어요. 핵심 원자 RMSD 정렬을 적용하세요."));
}
bool MultiCaptureDialog::alignStructures() {
    if(m_sources.isEmpty())return false;
    for(int i=1;i<m_sources.size();++i)if(m_list->item(i)->checkState()==Qt::Checked&&!m_confirmed[i]){m_status->setText(QStringLiteral("대칭 후보의 대응을 먼저 검토하세요: ")+m_sources[i].name);return false;}
    const auto anchors=m_views.first()->analysisSelection();QVector<Fit> fits(m_sources.size());
    for(int i=0;i<m_sources.size();++i){fits[i]=fit(m_sources[0].molecule,m_sources[i].molecule,m_mappings[i],anchors);
        if(m_list->item(i)->checkState()==Qt::Checked&&!fits[i].count){m_status->setText(QStringLiteral("정렬에 대응 가능한 핵심 원자가 필요해요: ")+m_sources[i].name);return false;}}
    m_updating=true;m_fits=fits;QStringList values;
    for(int i=0;i<m_views.size();++i){auto molecule=m_sources[i].molecule;for(auto &a:molecule.atoms)a.position=m_fits[i].point(a.position);m_views[i]->setMolecule(molecule);
        if(m_fits[i].count)values<<QStringLiteral("%1: %2 Å (%3 atoms)").arg(m_sources[i].name).arg(m_fits[i].rmsd,0,'f',3).arg(m_fits[i].count);}
    m_updating=false;applyFocus(m_focusMode->currentIndex());refreshAnalysis();updateSurfaces();fitCommonCamera();m_status->setText(values.join(" / "));return true;
}
void MultiCaptureDialog::fitCommonCamera() {
    if(m_views.isEmpty())return;QVector3D low,high;bool first=true;
    for(int i=0;i<m_views.size();++i)if(m_list->item(i)->checkState()==Qt::Checked)for(const auto &a:m_views[i]->molecule().atoms)if(a.visible){
        const float radius=qMax(.5f,covalentRadius(a.atomicNumber)*m_views[i]->style().atomScale);
        if(first){low=high=a.position;first=false;}for(int k=0;k<3;++k){low[k]=qMin(low[k],a.position[k]-radius);high[k]=qMax(high[k],a.position[k]+radius);}}
    for(int i=0;i<m_views.size();++i)if(m_list->item(i)->checkState()==Qt::Checked){const auto g=m_surfaceMode->currentIndex()==1?m_spinGrids.value(i):m_surfaceMode->currentIndex()==2?m_displayGrids.value(i):nullptr;
        if(g)for(int z=0;z<g->nz;++z)for(int y=0;y<g->ny;++y)for(int x=0;x<g->nx;++x)if(std::abs(g->value(x,y,z))>=m_iso->value()){
            auto p=g->origin+g->axisX*float(x)+g->axisY*float(y)+g->axisZ*float(z);if(m_fits[i].count)p=m_fits[i].point(p);
            if(first){low=high=p;first=false;}for(int k=0;k<3;++k){low[k]=qMin(low[k],p[k]-.25f);high[k]=qMax(high[k],p[k]+.25f);}}}
    if(first)return;const auto target=(low+high)*.5f;float radius=(high-low).length()*.5f;
    auto camera=m_views.first()->cameraState();camera.centerOffset={};camera.perspective=false;camera.orthoScale=qMax(.75f,radius*1.12f);camera.distance=qMax(8.f,radius*3);
    m_updating=true;for(auto *view:m_views){auto local=camera;QVector3D lo,hi;bool init=true;for(const auto &a:view->molecule().atoms){if(init){lo=hi=a.position;init=false;}for(int k=0;k<3;++k){lo[k]=qMin(lo[k],a.position[k]);hi[k]=qMax(hi[k],a.position[k]);}}local.centerOffset=target-(lo+hi)*.5f;view->setCameraState(local);}m_updating=false;
}
void MultiCaptureDialog::applyPublicationStyle() {
    for(int i=0;i<m_views.size();++i){auto s=m_sources[i].style;
        if(m_preset->currentIndex()>0){s.name="Publication";s.atomScale=.40f;s.bondRadius=.10f;s.ambientIntensity=.38f;s.diffuseIntensity=.72f;s.specularIntensity=.18f;s.shininess=48;s.lighting=true;s.twoLights=true;s.cameraRelativeLights=true;s.lightDirection={-1,1.3f,2};s.secondLightDirection={1.5f,.3f,1};s.shadows=false;s.depthCueing=false;s.perspective=false;s.monochrome=m_preset->currentIndex()==2;s.elementColors.clear();s.elementRadiusScales.clear();s.background=Qt::white;s.labelColor=QColor(30,30,30);s.showAxes=false;s.antiAliasing=true;}
        s.isoValue=float(m_iso->value());s.positiveSurfaceColor=QColor(55,110,220);s.negativeSurfaceColor=QColor(215,60,70);m_views[i]->setStyle(s);}
    refreshAnalysis();
}
void MultiCaptureDialog::applyFocus(int mode) {
    if(mode&&m_focus.isEmpty()){m_status->setText(QStringLiteral("첫 그림에서 반응 중심 원자를 선택하세요."));return;}
    const auto selected=m_sources.isEmpty()?QSet<int>{}:neighborhood(m_sources.first().molecule,m_focus,m_shells->value());
    for(int i=0;i<m_views.size();++i){QSet<int> local;for(int atom:selected)if(m_confirmed.value(i)&&atom<m_mappings[i].size()&&m_mappings[i][atom]>=0)local.insert(m_mappings[i][atom]);
        if(mode&&!m_confirmed.value(i)){m_status->setText(QStringLiteral("활성 부위 적용 전 대응을 검토하세요: ")+m_sources[i].name);return;}}
    for(int i=0;i<m_views.size();++i){auto appearance=m_views[i]->molecule();QSet<int> local;for(int atom:selected)if(m_mappings[i].value(atom,-1)>=0)local.insert(m_mappings[i][atom]);
        for(int j=0;j<appearance.atoms.size();++j){const auto &original=m_sources[i].molecule.atoms[j];appearance.atoms[j].visible=original.visible&&(mode!=1||local.contains(j));appearance.atoms[j].displayOpacity=mode==2&&!local.contains(j)?qMin(.15f,original.displayOpacity):original.displayOpacity;}m_views[i]->setAtomDisplay(appearance);
        m_views[i]->setAnalysisFragment(mode?MoleculeView::FragmentDisplay::FadeOthers:MoleculeView::FragmentDisplay::All,local);}
    m_status->setText(QStringLiteral("활성 부위 %1개 원자를 모든 구조에 적용했어요.").arg(selected.size()));
}
void MultiCaptureDialog::refreshAnalysis() {
    for(int i=0;i<m_views.size();++i){auto *v=m_views[i];auto s=v->style();s.showLabels=m_atomLabels->isChecked();v->setStyle(s);
        auto m=v->molecule();for(int j=0;j<m.atoms.size();++j)m.atoms[j].label.clear();
        for(int j=0;j<m_mappings.value(i).size();++j)if(m_confirmed.value(i)&&m_mappings[i][j]>=0)m.atoms[m_mappings[i][j]].label=QString("%1%2").arg(m_sources[0].molecule.atoms[j].element).arg(j+1);
        QStringList labels;for(const auto &a:m.atoms)labels<<a.label;v->setPresentationLabels(labels);v->setDetailedAnalysis(m_spinLabels->isChecked()||m_distanceLabels->isChecked());v->setAnalysisLabelVisible(MoleculeView::AnalysisLabel::MullikenSpin,m_spinLabels->isChecked());v->setAnalysisLabelVisible(MoleculeView::AnalysisLabel::NboCharge,false);v->setAnalysisLabelVisible(MoleculeView::AnalysisLabel::BondLength,m_distanceLabels->isChecked());}
}
void MultiCaptureDialog::loadCube(bool orbital) {
    const int stage=m_list->currentRow();if(stage<0){m_status->setText(QStringLiteral("목록에서 구조를 선택하세요."));return;}
    const auto path=QFileDialog::getOpenFileName(this,orbital?QStringLiteral("단일 MO cube 선택"):QStringLiteral("Spin density cube 선택"),{},"Cube (*.cube *.cub)");if(path.isEmpty())return;
    auto grid=std::make_shared<CubeGrid>(CubeParser::parse(path));if(!grid->valid){m_status->setText(grid->error);return;}
    const auto &m=m_sources[stage].molecule;
    if(grid->molecule.atoms.size()!=m.atoms.size()){m_status->setText(QStringLiteral("Cube와 구조의 원자 수가 달라요."));return;}
    double error=0;for(int j=0;j<m.atoms.size();++j){if(m.atoms[j].atomicNumber!=grid->molecule.atoms[j].atomicNumber){m_status->setText(QStringLiteral("Cube의 원자 순서가 구조와 달라요."));return;}error+=(m.atoms[j].position-grid->molecule.atoms[j].position).lengthSquared();}
    if(std::sqrt(error/qMax(1,int(m.atoms.size())))>.05){m_status->setText(QStringLiteral("Cube의 좌표가 구조와 달라요. 같은 계산 구조의 cube를 선택하세요."));return;}
    if(orbital){bool ok=false;const auto spin=QInputDialog::getItem(this,QStringLiteral("궤도 spin"),QStringLiteral("같은 spin 채널끼리 비교해요."),{"Alpha","Beta","Restricted"},0,false,&ok);if(!ok)return;m_orbitalGrids[stage].push_back({QFileInfo(path).completeBaseName(),spin,grid});}
    else m_spinGrids[stage]=grid;
    m_surfaceMode->setCurrentIndex(orbital?2:1);updateSurfaces();m_status->setText(QStringLiteral("연결했어요: ")+QFileInfo(path).fileName());
}
void MultiCaptureDialog::updateSurfaces() {
    for(int i=0;i<m_views.size();++i){std::shared_ptr<const CubeGrid> grid;
        if(m_surfaceMode->currentIndex()==1)grid=m_spinGrids.value(i);
        else if(m_surfaceMode->currentIndex()==2)grid=m_displayGrids.value(i);
        if(grid){auto transformedGrid=std::make_shared<CubeGrid>(m_fits.value(i).count?transformed(*grid,m_fits[i]):*grid);m_views[i]->setCubeGrid(transformedGrid,float(m_iso->value()),false);}
        else m_views[i]->clearCubeGrid();}
}
void MultiCaptureDialog::showBondAnalysis() {
    if(m_sources.isEmpty())return;for(int i=0;i<m_sources.size();++i)if(!m_confirmed[i]){m_status->setText(QStringLiteral("결합 비교 전 원자 대응을 검토하세요."));return;}
    QSet<int> selected=m_views.first()->analysisSelection();if(selected.size()<2)selected=m_focus;
    QVector<QPair<int,int>> pairs;const auto ids=selected.values();if(ids.size()==2)pairs<<qMakePair(qMin(ids[0],ids[1]),qMax(ids[0],ids[1]));
    else for(const auto &b:m_sources[0].molecule.bonds)if(selected.isEmpty()||(selected.contains(b.first)&&selected.contains(b.second)))pairs<<qMakePair(b.first,b.second);
    auto *d=new QDialog(this);d->setAttribute(Qt::WA_DeleteOnClose);d->setWindowTitle(QStringLiteral("Wiberg 결합차수 / 기준 구조 대비 변화"));d->resize(1000,550);auto *l=new QVBoxLayout(d);
    l->addWidget(new QLabel(QStringLiteral("WBI는 출력의 마지막 해당 원자쌍 자료를 사용해요. —는 자료 없음, Δ는 첫 구조 대비 변화예요.")));
    auto *t=new QTableWidget(pairs.size(),1+3*m_sources.size());t->setObjectName("PublicationBondTable");QStringList headers{QStringLiteral("기준 원자쌍")};for(const auto &s:m_sources)headers<<s.name+" WBI"<<QStringLiteral("ΔWBI")<<QStringLiteral("거리 (Å)");t->setHorizontalHeaderLabels(headers);
    auto item=[](double v){return new QTableWidgetItem(std::isfinite(v)?QString::number(v,'f',3):QStringLiteral("—"));};
    for(int r=0;r<pairs.size();++r){const auto [a,b]=pairs[r];t->setItem(r,0,new QTableWidgetItem(QString("%1–%2").arg(a+1).arg(b+1)));const double base=wiberg(m_sources[0].data.nbo,a,b);
        for(int s=0;s<m_sources.size();++s){const int x=m_mappings[s][a],y=m_mappings[s][b];double w=kNaN,length=kNaN;if(x>=0&&y>=0){w=wiberg(m_sources[s].data.nbo,x,y);length=m_sources[s].molecule.atoms[x].position.distanceToPoint(m_sources[s].molecule.atoms[y].position);}
            t->setItem(r,1+3*s,item(w));t->setItem(r,2+3*s,item(w-base));t->setItem(r,3+3*s,item(length));}}
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);l->addWidget(t);
    connect(t,&QTableWidget::cellClicked,d,[this,t,pairs](int row,int){const auto [a,b]=pairs[row];for(int s=0;s<m_views.size();++s){QVector<int> selection;for(int id:{a,b})if(m_mappings[s][id]>=0)selection<<m_mappings[s][id];m_views[s]->setGeometrySelection(selection);}t->selectRow(row);});d->show();
}
void MultiCaptureDialog::showOrbitalTracking() {
    if(m_sources.size()<2||m_orbitalGrids.first().isEmpty()){m_status->setText(QStringLiteral("첫 구조와 비교 구조에 같은 spin 채널의 MO cube를 추가하세요."));return;}
    for(int i=0;i<m_sources.size();++i)if(!m_confirmed[i]||!m_fits[i].count){m_status->setText(QStringLiteral("궤도 비교 전 원자 대응과 RMSD 정렬을 적용하세요."));return;}
    auto *d=new QDialog(this);d->setAttribute(Qt::WA_DeleteOnClose);d->setWindowTitle(QStringLiteral("궤도 추적 — 정규화 공간 겹침"));d->resize(1000,500);auto *l=new QVBoxLayout(d);
    l->addWidget(new QLabel(QStringLiteral("|겹침|을 최대화하는 일대일 대응이에요. 부호 −는 위상 반전, 0.70 미만 또는 차순위 차이 0.05 미만은 검토 대상이에요. 행을 클릭하면 등가면을 비교해요.")));
    int rows=0;for(int s=1;s<m_sources.size();++s)rows+=int(m_orbitalGrids[0].size());auto *t=new QTableWidget(rows,6);t->setObjectName("PublicationOrbitalTable");t->setHorizontalHeaderLabels({QStringLiteral("구조"),QStringLiteral("기준 궤도"),QStringLiteral("대응 궤도"),QStringLiteral("겹침"),QStringLiteral("차순위 차이"),QStringLiteral("검토")});l->addWidget(t);
    struct Pair{int stage,first,second;double sign;};QVector<Pair> picks;int row=0;
    for(int s=1;s<m_sources.size();++s){const auto &a=m_orbitalGrids[0],&b=m_orbitalGrids[s];QVector<QVector<double>> costs(a.size(),QVector<double>(b.size(),1e9)),values=costs;
        for(int i=0;i<a.size();++i)for(int j=0;j<b.size();++j)if(a[i].spin==b[j].spin){const auto ag=transformed(*a[i].grid,m_fits[0]),bg=transformed(*b[j].grid,m_fits[s]);const auto fwd=overlap(ag,bg),rev=overlap(bg,ag);if(std::isfinite(fwd.cosine)&&std::isfinite(rev.cosine)){values[i][j]=.5*(fwd.cosine+rev.cosine);costs[i][j]=1-std::abs(values[i][j]);}}
        const auto map=assignment(costs);
        for(int i=0;i<a.size();++i,++row){const int j=map[i];double margin=kNaN,value=kNaN;if(j>=0){value=values[i][j];double next=0;for(int k=0;k<b.size();++k)if(k!=j&&costs[i][k]<1e8)next=qMax(next,std::abs(values[i][k]));margin=std::abs(value)-next;}
            const QStringList fields{m_sources[s].name,a[i].name,j>=0?b[j].name:QStringLiteral("대응 없음"),std::isfinite(value)?QString::number(value,'f',3):"—",std::isfinite(margin)?QString::number(margin,'f',3):"—",j<0?QStringLiteral("cube / spin / 격자 범위"):std::abs(value)<.70||margin<.05?QStringLiteral("검토 필요"):QStringLiteral("대응 후보")};
            for(int c=0;c<fields.size();++c)t->setItem(row,c,new QTableWidgetItem(fields[c]));picks.push_back({s,i,j,value});}}
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    connect(t,&QTableWidget::cellClicked,d,[this,picks](int row,int){const auto p=picks[row];if(p.second<0)return;
        for(auto &g:m_displayGrids)g.reset();m_displayGrids[0]=m_orbitalGrids[0][p.first].grid;auto target=std::make_shared<CubeGrid>(*m_orbitalGrids[p.stage][p.second].grid);
        if(p.sign<0){for(auto &value:target->values)value=-value;const float oldMin=target->minValue;target->minValue=-target->maxValue;target->maxValue=-oldMin;}m_displayGrids[p.stage]=target;m_surfaceMode->setCurrentIndex(2);updateSurfaces();});d->show();
}
void MultiCaptureDialog::openAnnotatedAnimation() {
    if(m_list->count()<2||m_list->item(0)->checkState()!=Qt::Checked){m_status->setText(QStringLiteral("원자 번호 기준인 첫 구조를 영상에 포함하세요."));return;}
    QVector<MechanismStep> steps;QSet<int> focus=m_views[0]->analysisSelection();if(focus.isEmpty())focus=m_focus;
    if(focus.isEmpty())for(int id=0;id<m_sources[0].molecule.atoms.size()&&focus.size()<3;++id)if(std::isfinite(m_sources[0].molecule.atoms[id].spinDensity))focus.insert(id);
    if(focus.size()<2&&!m_sources[0].molecule.bonds.isEmpty()){focus.insert(m_sources[0].molecule.bonds[0].first);focus.insert(m_sources[0].molecule.bonds[0].second);}
    for(int i=0;i<m_sources.size();++i)if(m_list->item(i)->checkState()==Qt::Checked){if(!m_confirmed[i]){m_status->setText(QStringLiteral("영상 연결 전 원자 대응을 검토하세요."));return;}
        MechanismStep step=MechanismStep::fromCalculation(m_sources[i].data,false);step.name=m_sources[i].name;step.molecule=m_views[i]->molecule();step.frames.clear();QVector<QVector3D> frame;for(const auto &a:step.molecule.atoms)frame<<a.position;step.frames<<frame;
        if(!steps.isEmpty()){step.mapping.fill(-1,step.molecule.atoms.size());for(int ref=0;ref<m_mappings[i].size();++ref)if(m_mappings[i][ref]>=0)step.mapping[m_mappings[i][ref]]=ref;}
        // Track identities for atom additions are assigned by the timeline.
        QJsonArray tracks,pairs;for(int ref:focus)if(m_mappings[i].value(ref,-1)>=0)tracks<<m_mappings[i][ref];
        for(int first:focus)for(int second:focus)if(first<second&&m_mappings[i].value(first,-1)>=0&&m_mappings[i].value(second,-1)>=0)pairs<<QJsonArray{m_mappings[i][first],m_mappings[i][second]};
        step.presentation["analysisTracks"]=tracks;step.presentation["analysisPairs"]=pairs;
        if(!m_sources[i].data.scfEnergies.isEmpty())step.presentation["sourceEnergyHartree"]=m_sources[i].data.scfEnergies.last();
        step.presentation["analysisAnnotations"]=true;steps<<step;}
    if(steps.size()<2){m_status->setText(QStringLiteral("영상에 넣을 구조를 두 개 이상 선택하세요."));return;}
    auto *dialog=new MechanismAnimationDialog(m_views[0]->style(),steps,this);dialog->setSteps(steps);dialog->show();
}
}

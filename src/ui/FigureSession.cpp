#include "ui/MultiCaptureDialog.h"
#include "model/StructureTools.h"
#include "ui/CaptureRotationControls.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDoubleSpinBox>
#include <QFile>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QtEndian>

namespace youngcraft {
namespace {
QJsonArray vectorJson(QVector3D v){return {v.x(),v.y(),v.z()};}
QVector3D vectorRead(QJsonValue v){const auto a=v.toArray();if(a.size()!=3)return {};return {float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())};}
QJsonObject cameraJson(const CameraState &c){return {{"center",vectorJson(c.centerOffset)},{"rotation",QJsonArray{c.rotation.scalar(),c.rotation.x(),c.rotation.y(),c.rotation.z()}},{"distance",c.distance},{"scale",c.orthoScale},{"perspective",c.perspective},{"fov",c.perspectiveFov}};}
CameraState cameraRead(QJsonObject o){CameraState c;c.centerOffset=vectorRead(o["center"]);const auto q=o["rotation"].toArray();if(q.size()==4)c.rotation=QQuaternion(float(q[0].toDouble()),float(q[1].toDouble()),float(q[2].toDouble()),float(q[3].toDouble())).normalized();c.distance=float(o["distance"].toDouble(8));c.orthoScale=float(o["scale"].toDouble(5));c.perspective=o["perspective"].toBool();c.perspectiveFov=float(o["fov"].toDouble(45));return c;}
#define STYLE_FLOATS(X) X(atomScale) X(bondRadius) X(atomBorderWidth) X(labelSize) X(opacity) X(ambientIntensity) X(diffuseIntensity) X(specularIntensity) X(shininess) X(atomSheenStrength) X(colorSaturation) X(spaceFillingScale) X(doubleBondSpacing) X(bondOpacity) X(dashLength) X(dashGap) X(shadowStrength) X(depthCueStrength) X(vectorScale) X(vectorWidth) X(vectorThreshold) X(recountCutoffScale) X(perspectiveFov) X(isoValue) X(isoOpacity)
#define STYLE_BOOLS(X) X(lighting) X(twoLights) X(cameraRelativeLights) X(shadows) X(monochrome) X(depthCueing) X(gridOnAtoms) X(fixedBorderWidth) X(showHydrogen) X(showBondOrders) X(showLabels) X(showElementSymbols) X(showProperties) X(showAxes) X(centerAxes) X(perspective) X(showVdwSpheres) X(antiAliasing) X(showVibrationVectors) X(recountHydrogen) X(recountMetalCoordination) X(showPositiveSurface) X(showNegativeSurface)
#define STYLE_COLORS(X) X(background) X(bondColor) X(labelColor) X(selectionColor) X(axisColor) X(lightColor) X(secondLightColor) X(vectorColor) X(positiveSurfaceColor) X(negativeSurfaceColor)
QJsonObject styleJson(const RenderStyle &s){QJsonObject o;
#define SF(name) o[#name]=s.name;
STYLE_FLOATS(SF) STYLE_BOOLS(SF)
#undef SF
#define SC(field) o[#field]=s.field.name(QColor::HexArgb);
STYLE_COLORS(SC)
#undef SC
o["name"]=s.name;o["displayMode"]=int(s.displayMode);o["bondColorMode"]=int(s.bondColorMode);o["surfacePattern"]=int(s.surfacePattern);o["lightDirection"]=vectorJson(s.lightDirection);o["secondLightDirection"]=vectorJson(s.secondLightDirection);
QJsonObject colors,radii;for(auto it=s.elementColors.cbegin();it!=s.elementColors.cend();++it)colors[QString::number(it.key())]=it.value().name(QColor::HexArgb);for(auto it=s.elementRadiusScales.cbegin();it!=s.elementRadiusScales.cend();++it)radii[QString::number(it.key())]=it.value();o["elementColors"]=colors;o["elementRadii"]=radii;return o;}
RenderStyle styleRead(QJsonObject o){RenderStyle s;
#define SF(name) s.name=float(o[#name].toDouble(s.name));
STYLE_FLOATS(SF)
#undef SF
#define SB(name) s.name=o[#name].toBool(s.name);
STYLE_BOOLS(SB)
#undef SB
#define SC(field) s.field=QColor(o[#field].toString(s.field.name(QColor::HexArgb)));
STYLE_COLORS(SC)
#undef SC
s.name=o["name"].toString();s.displayMode=DisplayMode(qBound(0,o["displayMode"].toInt(),2));s.bondColorMode=BondColorMode(qBound(0,o["bondColorMode"].toInt(),2));s.surfacePattern=SurfacePattern(qBound(0,o["surfacePattern"].toInt(),4));s.lightDirection=vectorRead(o["lightDirection"]);s.secondLightDirection=vectorRead(o["secondLightDirection"]);
const auto colors=o["elementColors"].toObject(),radii=o["elementRadii"].toObject();for(auto it=colors.begin();it!=colors.end();++it)s.elementColors[it.key().toInt()]=QColor(it.value().toString());for(auto it=radii.begin();it!=radii.end();++it)s.elementRadiusScales[it.key().toInt()]=float(it.value().toDouble());return s;}
#undef STYLE_FLOATS
#undef STYLE_BOOLS
#undef STYLE_COLORS
QString cubeJson(const std::shared_ptr<const CubeGrid> &g){if(!g)return {};QByteArray bytes;QDataStream s(&bytes,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_4);
s<<g->filePath<<g->comment1<<g->comment2<<g->origin<<g->axisX<<g->axisY<<g->axisZ<<g->nx<<g->ny<<g->nz<<g->minValue<<g->maxValue;
for(float v:g->values)s<<v;return QString::fromLatin1(qCompress(bytes).toBase64());}
std::shared_ptr<const CubeGrid> cubeRead(QString text,bool &ok,qint64 &budget){if(text.isEmpty())return {};const auto zipped=QByteArray::fromBase64(text.toLatin1());if(zipped.size()<4||qFromBigEndian<quint32>(zipped.constData())>128*1024*1024){ok=false;return {};}
const qint64 unpacked=qFromBigEndian<quint32>(zipped.constData());if(unpacked>budget){ok=false;return {};}budget-=unpacked;const auto bytes=qUncompress(zipped);if(bytes.isEmpty()){ok=false;return {};}QDataStream s(bytes);s.setVersion(QDataStream::Qt_6_4);auto g=std::make_shared<CubeGrid>();s>>g->filePath>>g->comment1>>g->comment2>>g->origin>>g->axisX>>g->axisY>>g->axisZ>>g->nx>>g->ny>>g->nz>>g->minValue>>g->maxValue;
const qint64 size=qint64(g->nx)*g->ny*g->nz;if(g->nx<1||g->ny<1||g->nz<1||size>8000000||size<1||std::abs(QVector3D::dotProduct(g->axisX,QVector3D::crossProduct(g->axisY,g->axisZ)))<1e-15){ok=false;return {};}
g->values.resize(size);for(auto &v:g->values){s>>v;if(!std::isfinite(v)){ok=false;return {};}}
ok=ok&&s.status()==QDataStream::Ok&&s.atEnd();g->valid=ok;return ok?g:nullptr;}
QJsonObject moleculeJson(const Molecule &m){QJsonArray opacities;for(const auto &a:m.atoms)opacities<<a.displayOpacity;return {{"data",QString::fromLatin1(StructureTools::encode(m).toBase64())},{"opacity",opacities}};}
bool moleculeRead(QJsonObject o,Molecule &m){if(!StructureTools::decode(QByteArray::fromBase64(o["data"].toString().toLatin1()),m))return false;const auto a=o["opacity"].toArray();if(a.size()!=m.atoms.size())return false;for(int i=0;i<m.atoms.size();++i)m.atoms[i].displayOpacity=float(qBound(0.,a[i].toDouble(1),1.));return true;}
}
bool MultiCaptureDialog::saveSession(const QString &path) {
    qint64 gridValues=0;for(int i=0;i<m_sources.size();++i){for(const auto &g:{m_spinGrids[i],m_displayGrids[i]})if(g)gridValues+=g->values.size();for(const auto &g:m_orbitalGrids[i])if(g.grid)gridValues+=g.grid->values.size();}if(gridValues>15000000||m_sources.isEmpty()||m_sources.size()>40){m_status->setText(QStringLiteral("세션은 1–40개 구조와 합계 1,500만 격자점까지 저장해요."));return false;}
    QJsonArray sources;for(int i=0;i<m_sources.size();++i){QJsonArray map,rows,orbitals,selection;
        for(int id:m_mappings[i])map<<id;for(int id:m_views[i]->analysisSelection())selection<<id;
        for(const auto &r:m_sources[i].data.nbo.wiberg){QJsonArray fields;for(const auto &v:r.values)fields<<v;rows<<QJsonObject{{"section",r.section},{"values",fields}};}
        for(const auto &g:m_orbitalGrids[i])orbitals<<QJsonObject{{"name",g.name},{"spin",g.spin},{"cube",cubeJson(g.grid)}};
        sources<<QJsonObject{{"name",m_sources[i].name},{"source",moleculeJson(m_sources[i].molecule)},{"view",moleculeJson(m_views[i]->molecule())},{"style",styleJson(m_views[i]->style())},{"originalStyle",styleJson(m_sources[i].style)},{"camera",cameraJson(m_views[i]->cameraState())},{"originalCamera",cameraJson(m_sources[i].camera)},{"mapping",map},{"confirmed",m_confirmed[i]},{"checked",m_list->item(i)->checkState()==Qt::Checked},{"selection",selection},{"rotation",cameraJson(CameraState{{},m_fits[i].rotation})},{"movingCenter",vectorJson(m_fits[i].movingCenter)},{"referenceCenter",vectorJson(m_fits[i].referenceCenter)},{"fitCount",m_fits[i].count},{"rmsd",std::isfinite(m_fits[i].rmsd)?QJsonValue(m_fits[i].rmsd):QJsonValue()},{"spinCube",cubeJson(m_spinGrids[i])},{"orbitals",orbitals},{"displayCube",cubeJson(m_displayGrids[i])},{"wiberg",rows},{"energy",m_sources[i].data.scfEnergies.isEmpty()?QJsonValue():QJsonValue(m_sources[i].data.scfEnergies.last())}};}
    QJsonArray focus;for(int id:m_focus)focus<<id;
    const auto bytes=QJsonDocument(QJsonObject{{"format","YoungcraftFigure"},{"version",1},{"sources",sources},{"focus",focus},{"focusMode",m_focusMode->currentIndex()},{"shells",m_shells->value()},{"preset",m_preset->currentIndex()},{"spinLabels",m_spinLabels->isChecked()},{"atomLabels",m_atomLabels->isChecked()},{"distanceLabels",m_distanceLabels->isChecked()},{"surfaceMode",m_surfaceMode->currentIndex()},{"iso",m_iso->value()},{"pixels",m_pixels->value()},{"cm",m_width->value()}}).toJson(QJsonDocument::Compact);
    if(bytes.size()>128*1024*1024){m_status->setText(QStringLiteral("세션이 128 MiB를 넘었어요. 연결한 궤도 수를 줄이세요."));return false;}
    QSaveFile file(path);file.setDirectWriteFallback(false);if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){m_status->setText(QStringLiteral("세션 저장 실패: ")+file.errorString());return false;}m_status->setText(QStringLiteral("그림 세션을 저장했어요: ")+path);return true;
}
void MultiCaptureDialog::replaceSources(const QVector<CaptureSource> &sources) {
    for(const auto &id:{"PublicationBondTable","PublicationOrbitalTable"})if(auto *table=findChild<QWidget*>(id))delete table->window();
    const QSignalBlocker block(m_list);const int rotationIndex=static_cast<QVBoxLayout*>(layout())->indexOf(m_rotationControls);delete m_rotationControls;while(auto *item=m_grid->takeAt(0))delete item;for(auto *v:m_views)delete v;for(auto *n:m_names)delete n;m_views.clear();m_names.clear();m_list->clear();m_sources=sources;
    auto *canvas=m_grid->parentWidget();for(const auto &s:sources){auto *item=new QListWidgetItem(s.name,m_list);item->setFlags(item->flags()|Qt::ItemIsUserCheckable|Qt::ItemIsEditable);item->setCheckState(Qt::Checked);auto *name=new QLabel(s.name,canvas);name->setWordWrap(true);name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);m_names<<name;auto *v=new MoleculeView(canvas);v->setProperty("publicationCapture",true);v->setMinimumSize(260,240);v->setStyle(s.style);v->setMolecule(s.molecule);v->setCameraState(s.camera);connect(v,&MoleculeView::cameraChanged,this,[this,v]{synchronize(v);});m_views<<v;}
    m_rotationControls=captureRotationControls(m_views,this,[this]{for(int i=0;i<m_views.size();++i)m_views[i]->setCameraState(m_sources[i].camera);});static_cast<QVBoxLayout*>(layout())->insertWidget(rotationIndex,m_rotationControls);
    if(!m_views.isEmpty())connect(m_views.first(),&MoleculeView::atomSelectionChanged,this,[this]{if(!m_updating)refreshAnalysis();});
}
bool MultiCaptureDialog::loadSession(const QString &path) {
    auto fail=[&]{m_status->setText(QStringLiteral("유효한 그림 세션이 아니에요. 현재 그림을 유지했어요."));return false;};QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>128*1024*1024)return fail();QJsonParseError error;const auto doc=QJsonDocument::fromJson(file.readAll(),&error);const auto o=doc.object();const auto array=o["sources"].toArray();
    if(error.error!=QJsonParseError::NoError||o["format"]!="YoungcraftFigure"||o["version"].toInt()!=1||array.isEmpty()||array.size()>40)return fail();
    QVector<CaptureSource> sources;QVector<Molecule> views;QVector<QVector<int>> mappings;QVector<bool> confirmed;QVector<publication::Fit> fits;QVector<std::shared_ptr<const CubeGrid>> spins,display;QVector<QVector<OrbitalCandidate>> orbitals;QVector<QVector<int>> selections;
    bool ok=true;qint64 budget=128*1024*1024;
    for(const auto &entry:array){const auto a=entry.toObject();CaptureSource s;s.name=a["name"].toString();if(!moleculeRead(a["source"].toObject(),s.molecule)||s.molecule.atoms.size()>2000)return fail();Molecule view;if(!moleculeRead(a["view"].toObject(),view)||view.atoms.size()!=s.molecule.atoms.size())return fail();
        s.style=styleRead(a["originalStyle"].toObject());s.camera=cameraRead(a["originalCamera"].toObject());s.data.molecule=s.molecule;for(const auto &row:a["wiberg"].toArray()){NboRow r;r.section=row.toObject()["section"].toInt();for(const auto &v:row.toObject()["values"].toArray())r.values<<v.toString();s.data.nbo.wiberg<<r;}if(a["energy"].isDouble())s.data.scfEnergies<<a["energy"].toDouble();
        QVector<int> map;for(const auto &v:a["mapping"].toArray())map<<v.toInt(-2);if(!publication::validMapping(sources.isEmpty()?s.molecule:sources.first().molecule,s.molecule,map))return fail();
        QVector<int> selection;for(const auto &v:a["selection"].toArray()){int id=v.toInt(-1);if(id<0||id>=s.molecule.atoms.size())return fail();selection<<id;}
        publication::Fit fit;fit.rotation=cameraRead(a["rotation"].toObject()).rotation;fit.referenceCenter=vectorRead(a["referenceCenter"]);fit.movingCenter=vectorRead(a["movingCenter"]);fit.count=a["fitCount"].toInt();fit.rmsd=a["rmsd"].toDouble(kNaN);fits<<fit;
        const auto camera=cameraRead(a["camera"].toObject());if(!std::isfinite(camera.orthoScale)||camera.orthoScale<=0||camera.orthoScale>1e6||!std::isfinite(camera.distance)||camera.distance<=0)return fail();
        spins<<cubeRead(a["spinCube"].toString(),ok,budget);display<<cubeRead(a["displayCube"].toString(),ok,budget);QVector<OrbitalCandidate> candidates;for(const auto &c:a["orbitals"].toArray()){auto g=c.toObject();candidates.push_back({g["name"].toString(),g["spin"].toString(),cubeRead(g["cube"].toString(),ok,budget)});if(!candidates.last().grid)return fail();}if(!ok||candidates.size()>40)return fail();
        sources<<s;views<<view;mappings<<map;confirmed<<a["confirmed"].toBool();orbitals<<candidates;selections<<selection;}
    QSet<int> focus;for(const auto &v:o["focus"].toArray()){int id=v.toInt(-1);if(id<0||id>=sources.first().molecule.atoms.size())return fail();focus.insert(id);}
    m_updating=true;replaceSources(sources);m_mappings=mappings;m_confirmed=confirmed;m_fits=fits;m_spinGrids=spins;m_orbitalGrids=orbitals;m_displayGrids=display;m_focus=focus;
    const auto setCombo=[](QComboBox *c,int index){QSignalBlocker b(c);c->setCurrentIndex(qBound(0,index,c->count()-1));};setCombo(m_preset,o["preset"].toInt());setCombo(m_focusMode,o["focusMode"].toInt());setCombo(m_surfaceMode,o["surfaceMode"].toInt());
    {QSignalBlocker b(m_iso);m_iso->setValue(o["iso"].toDouble(.005));}m_pixels->setValue(o["pixels"].toInt(1400));m_width->setValue(o["cm"].toDouble(5));m_shells->setValue(o["shells"].toInt());
    for(auto pair:{qMakePair(m_spinLabels,"spinLabels"),qMakePair(m_atomLabels,"atomLabels"),qMakePair(m_distanceLabels,"distanceLabels")}){QSignalBlocker b(pair.first);pair.first->setChecked(o[pair.second].toBool());}
    for(int i=0;i<m_views.size();++i){const auto a=array[i].toObject();m_views[i]->setStyle(styleRead(a["style"].toObject()));m_views[i]->setMolecule(views[i]);m_views[i]->setCameraState(cameraRead(a["camera"].toObject()));m_views[i]->selection().atoms=QSet<int>(selections[i].cbegin(),selections[i].cend());QSignalBlocker b(m_list);m_list->item(i)->setCheckState(a["checked"].toBool()?Qt::Checked:Qt::Unchecked);}
    m_updating=false;applyFocus(m_focusMode->currentIndex());refreshAnalysis();updateSurfaces();arrange();m_status->setText(QStringLiteral("그림 세션을 복원했어요: ")+path);return true;
}
}

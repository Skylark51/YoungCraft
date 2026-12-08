#pragma once
#include "model/Molecule.h"
#include "io/CubeParser.h"
#include <QQuaternion>
#include <algorithm>
#include <cmath>

namespace youngcraft::publication {
// Rectangular Hungarian assignment. Dummy columns represent genuinely absent atoms.
inline QVector<int> assignment(const QVector<QVector<double>> &cost) {
    const int rows=int(cost.size()), cols=rows?int(cost[0].size()):0, n=qMax(rows,cols);
    QVector<double> u(n+1),v(n+1); QVector<int> p(n+1),way(n+1);
    for(int i=1;i<=n;++i) {
        p[0]=i; int j0=0; QVector<double> best(n+1,1e30); QVector<bool> used(n+1);
        do {
            used[j0]=true; const int i0=p[j0]; double delta=1e30; int j1=0;
            for(int j=1;j<=n;++j)if(!used[j]) {
                const double c=i0<=rows&&j<=cols?cost[i0-1][j-1]:1e6;
                const double cur=c-u[i0]-v[j];
                if(cur<best[j]){best[j]=cur;way[j]=j0;}
                if(best[j]<delta){delta=best[j];j1=j;}
            }
            for(int j=0;j<=n;++j)if(used[j]){u[p[j]]+=delta;v[j]-=delta;}else best[j]-=delta;
            j0=j1;
        }while(p[j0]!=0);
        do{const int j1=way[j0];p[j0]=p[j1];j0=j1;}while(j0);
    }
    QVector<int> result(rows,-1);
    for(int j=1;j<=cols;++j)if(p[j]>0&&p[j]<=rows&&cost[p[j]-1][j-1]<1e8)result[p[j]-1]=j-1;
    return result;
}
struct Match { QVector<int> referenceToMoving; int ambiguous=0; };
inline Match match(const Molecule &reference,const Molecule &moving) {
    // Rotation/translation-invariant distance spectra grouped by element and local connectivity.
    auto features=[](const Molecule &m) {
        QVector<QMap<int,QVector<double>>> f(m.atoms.size());
        for(int i=0;i<m.atoms.size();++i) {
            for(int j=0;j<m.atoms.size();++j)if(i!=j)
                f[i][m.atoms[j].atomicNumber].push_back(m.atoms[i].position.distanceToPoint(m.atoms[j].position));
            for(auto it=f[i].begin();it!=f[i].end();++it)std::sort(it.value().begin(),it.value().end());
        }return f;
    };
    const auto a=features(reference),b=features(moving);
    auto neighborCounts=[](const Molecule &m){QVector<QMap<int,int>> counts(m.atoms.size());for(const auto &bond:m.bonds){++counts[bond.first][m.atoms[bond.second].atomicNumber];++counts[bond.second][m.atoms[bond.first].atomicNumber];}return counts;};
    const auto referenceNeighbors=neighborCounts(reference),movingNeighbors=neighborCounts(moving);
    QVector<QVector<double>> cost(a.size(),QVector<double>(b.size(),1e9));
    Match result;
    for(int i=0;i<a.size();++i)for(int j=0;j<b.size();++j) {
        if(reference.atoms[i].atomicNumber!=moving.atoms[j].atomicNumber)continue;
        double sum=0; int count=0;
        for(auto it=a[i].cbegin();it!=a[i].cend();++it) {
            const auto other=b[j].value(it.key());
            for(int k=0;k<qMin(it.value().size(),other.size());++k){const double d=it.value()[k]-other[k];sum+=qMin(9.,d*d);++count;}
        }
        const auto &na=referenceNeighbors[i],&nb=movingNeighbors[j];
        double topology=0;for(auto it=na.cbegin();it!=na.cend();++it)topology+=std::abs(it.value()-nb.value(it.key()));
        for(auto it=nb.cbegin();it!=nb.cend();++it)if(!na.contains(it.key()))topology+=it.value();
        cost[i][j]=sum/qMax(1,count)+.08*topology;
    }
    result.referenceToMoving=assignment(cost);
    for(int i=0;i<cost.size();++i) {
        const int selected=result.referenceToMoving[i];if(selected<0)continue;
        double alternative=1e9;for(int j=0;j<cost[i].size();++j)if(j!=selected)alternative=qMin(alternative,cost[i][j]);
        if(alternative-cost[i][selected]<.025)++result.ambiguous;
    }return result;
}
inline bool validMapping(const Molecule &a,const Molecule &b,const QVector<int> &map) {
    if(map.size()!=a.atoms.size())return false;QSet<int> seen;
    for(int i=0;i<map.size();++i){int j=map[i];if(j==-1)continue;
        if(j<0||j>=b.atoms.size()||seen.contains(j)||a.atoms[i].atomicNumber!=b.atoms[j].atomicNumber)return false;seen.insert(j);}
    return true;
}
struct Fit {
    QQuaternion rotation; QVector3D movingCenter,referenceCenter; double rmsd=kNaN; int count=0;
    QVector3D point(QVector3D p)const{return referenceCenter+rotation.rotatedVector(p-movingCenter);}
    QVector3D inverse(QVector3D p)const{return movingCenter+rotation.conjugated().rotatedVector(p-referenceCenter);}
};
inline Fit fit(const Molecule &reference,const Molecule &moving,const QVector<int> &map,const QSet<int> &anchors={}) {
    Fit f;if(!validMapping(reference,moving,map))return f;
    QVector<int> ids;
    for(int i=0;i<map.size();++i)if(map[i]>=0&&(anchors.isEmpty()?reference.atoms[i].atomicNumber!=1:anchors.contains(i)))ids<<i;
    if(ids.isEmpty())for(int i=0;i<map.size();++i)if(map[i]>=0&&(anchors.isEmpty()||anchors.contains(i)))ids<<i;
    f.count=int(ids.size());if(!f.count)return f;
    for(int i:ids){f.referenceCenter+=reference.atoms[i].position;f.movingCenter+=moving.atoms[map[i]].position;}
    f.referenceCenter/=float(f.count);f.movingCenter/=float(f.count);
    double s[3][3]={};for(int i:ids){auto x=moving.atoms[map[i]].position-f.movingCenter,y=reference.atoms[i].position-f.referenceCenter;
        for(int j=0;j<3;++j)for(int k=0;k<3;++k)s[j][k]+=double(x[j])*y[k];}
    double n[4][4]={{s[0][0]+s[1][1]+s[2][2],s[1][2]-s[2][1],s[2][0]-s[0][2],s[0][1]-s[1][0]},
        {s[1][2]-s[2][1],s[0][0]-s[1][1]-s[2][2],s[0][1]+s[1][0],s[2][0]+s[0][2]},
        {s[2][0]-s[0][2],s[0][1]+s[1][0],-s[0][0]+s[1][1]-s[2][2],s[1][2]+s[2][1]},
        {s[0][1]-s[1][0],s[2][0]+s[0][2],s[1][2]+s[2][1],-s[0][0]-s[1][1]+s[2][2]}};
    double eigen[4][4]={};for(int i=0;i<4;++i)eigen[i][i]=1;
    for(int iter=0;iter<80;++iter){int p=0,q=1;for(int i=0;i<4;++i)for(int j=i+1;j<4;++j)if(std::abs(n[i][j])>std::abs(n[p][q])){p=i;q=j;}
        if(std::abs(n[p][q])<1e-12)break;const double angle=.5*std::atan2(2*n[p][q],n[q][q]-n[p][p]),c=std::cos(angle),t=std::sin(angle);
        const double pp=n[p][p],qq=n[q][q],pq=n[p][q];
        for(int k=0;k<4;++k)if(k!=p&&k!=q){const double kp=n[k][p],kq=n[k][q];n[k][p]=n[p][k]=c*kp-t*kq;n[k][q]=n[q][k]=t*kp+c*kq;}
        n[p][p]=c*c*pp-2*c*t*pq+t*t*qq;n[q][q]=t*t*pp+2*c*t*pq+c*c*qq;n[p][q]=n[q][p]=0;
        for(int k=0;k<4;++k){const double kp=eigen[k][p],kq=eigen[k][q];eigen[k][p]=c*kp-t*kq;eigen[k][q]=t*kp+c*kq;}}
    int best=0;for(int i=1;i<4;++i)if(n[i][i]>n[best][best])best=i;
    f.rotation=QQuaternion(float(eigen[0][best]),float(eigen[1][best]),float(eigen[2][best]),float(eigen[3][best])).normalized();
    double error=0;for(int i:ids)error+=(f.point(moving.atoms[map[i]].position)-reference.atoms[i].position).lengthSquared();
    f.rmsd=std::sqrt(error/f.count);return f;
}
inline CubeGrid transformed(CubeGrid grid,const Fit &fit) {
    grid.origin=fit.point(grid.origin);grid.axisX=fit.rotation.rotatedVector(grid.axisX);grid.axisY=fit.rotation.rotatedVector(grid.axisY);grid.axisZ=fit.rotation.rotatedVector(grid.axisZ);
    for(auto &a:grid.molecule.atoms)a.position=fit.point(a.position);return grid;
}
struct Overlap { double cosine=kNaN,coverage=0; int samples=0; };
inline Overlap overlap(const CubeGrid &a,const CubeGrid &b) {
    Overlap out;if(!a.valid||!b.valid)return out;
    const int stride=qMax(1,int(std::ceil(std::cbrt(double(a.values.size())/120000.))));
    double aa=0,bb=0,ab=0,covered=0,total=0;
    for(int z=0;z<a.nz;z+=stride)for(int y=0;y<a.ny;y+=stride)for(int x=0;x<a.nx;x+=stride){
        const double av=a.value(x,y,z);const double bv=b.sample(a.origin+a.axisX*float(x)+a.axisY*float(y)+a.axisZ*float(z));
        total+=av*av;if(!std::isfinite(bv))continue;covered+=av*av;aa+=av*av;bb+=bv*bv;ab+=av*bv;++out.samples;}
    out.coverage=total>0?covered/total:0;
    if(out.coverage>=.9&&aa>1e-20&&bb>1e-20)out.cosine=qBound(-1.,ab/std::sqrt(aa*bb),1.);
    return out;
}
inline QSet<int> neighborhood(const Molecule &m,QSet<int> selected,int shells) {
    for(int s=0;s<shells;++s){auto next=selected;for(const auto &b:m.bonds){if(selected.contains(b.first))next.insert(b.second);if(selected.contains(b.second))next.insert(b.first);}selected=next;}return selected;
}
inline double wiberg(const NboData &data,int first,int second) {
    int section=-1;double result=kNaN;
    for(const auto &r:data.wiberg)if(r.values.size()>=3&&((r.values[0].toInt()==first+1&&r.values[1].toInt()==second+1)||(r.values[1].toInt()==first+1&&r.values[0].toInt()==second+1)))
        if(r.section>=section){bool ok=false;const double v=r.values[2].toDouble(&ok);if(ok){result=v;section=r.section;}}
    return result;
}
} // namespace youngcraft::publication

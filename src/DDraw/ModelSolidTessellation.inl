// Even/odd trapezoid decomposition for solid faces that contain touching or
// crossing edges. Texture quads retain their original corner/UV contract.
// Every generated vertex lies on a validated original edge; no convex hull,
// guessed fan, new texture coordinates or per-unit exception is used.
bool PolygonBoundary(const std::vector<UnitPose::Vec3>& p,unsigned a,unsigned b)
{
    if((a+1)%p.size()==b || (b+1)%p.size()==a)return true;
    auto edge=Sub(p[b],p[a]);float length=Dot(edge,edge);if(length<1e-12f)return false;
    for(int direction:{1,-1})
    {
        unsigned at=a;bool boundary=true;for(unsigned n=0;n<p.size() && at!=b;++n)
        {
            at=static_cast<unsigned>((static_cast<int>(at)+direction+static_cast<int>(p.size()))%p.size());auto v=Sub(p[at],p[a]),cross=Cross(edge,v);float along=Dot(v,edge);
            if(Dot(cross,cross)>1e-10f*length || along< -1e-6f || along>length+1e-6f){boundary=false;break;}
        }
        if(boundary && at==b)return true;
    }
    return false;
}
bool TessellateSolid(const std::vector<UnitPose::Vec3>& p,unsigned piece,BYTE color,UnitPose::Vec3 normal,std::vector<GpuModels::Vertex>& out)
{
    if(p.size()<3 || p.size()>32)return false;UnitPose::Vec3 n;
    for(unsigned k=0;k<p.size();++k){const auto& a=p[k];const auto& b=p[(k+1)%p.size()];n.x+=(a.y-b.y)*(a.z+b.z);n.y+=(a.z-b.z)*(a.x+b.x);n.z+=(a.x-b.x)*(a.y+b.y);}
    int drop=fabsf(n.x)>fabsf(n.y)?0:1;if(fabsf(n.z)>(drop==0?fabsf(n.x):fabsf(n.y)))drop=2;
    auto xy=[&](const UnitPose::Vec3& v){return std::array<double,2>{{drop==0?v.y:v.x,drop==2?v.y:v.z}};};
    std::vector<double> levels;double area=0;for(unsigned k=0;k<p.size();++k){auto a=xy(p[k]),b=xy(p[(k+1)%p.size()]);levels.push_back(a[1]);area+=a[0]*b[1]-a[1]*b[0];}
    for(unsigned i=0;i<p.size();++i)for(unsigned j=i+1;j<p.size();++j)
    {
        auto a=xy(p[i]),b=xy(p[(i+1)%p.size()]),c=xy(p[j]),d=xy(p[(j+1)%p.size()]);double x=b[0]-a[0],y=b[1]-a[1],u=d[0]-c[0],v=d[1]-c[1],det=x*v-y*u;
        if(fabs(det)<1e-12)continue;double t=((c[0]-a[0])*v-(c[1]-a[1])*u)/det,s=((c[0]-a[0])*y-(c[1]-a[1])*x)/det;
        if(t>0 && t<1 && s>0 && s<1)levels.push_back(a[1]+t*y);
    }
    std::sort(levels.begin(),levels.end());levels.erase(std::unique(levels.begin(),levels.end(),[](double a,double b){return fabs(a-b)<1e-8;}),levels.end());if(levels.size()>1024)return false;
    struct Span {double middle;unsigned edge;};std::vector<Span> spans;std::vector<GpuModels::Vertex> made;
    auto point=[&](unsigned edge,double y){auto a=xy(p[edge]),b=xy(p[(edge+1)%p.size()]);double t=(y-a[1])/(b[1]-a[1]);auto v=Sub(p[(edge+1)%p.size()],p[edge]);return UnitPose::Vec3{p[edge].x+static_cast<float>(t)*v.x,p[edge].y+static_cast<float>(t)*v.y,p[edge].z+static_cast<float>(t)*v.z};};
    auto boundary=[&](UnitPose::Vec3 aa,UnitPose::Vec3 bb)
    {
        auto a=xy(aa),b=xy(bb);for(unsigned k=0;k<p.size();++k){auto c=xy(p[k]),d=xy(p[(k+1)%p.size()]);double x=d[0]-c[0],y=d[1]-c[1],len=x*x+y*y;if(len<1e-12)continue;
            double u=(a[0]-c[0])*x+(a[1]-c[1])*y,v=(b[0]-c[0])*x+(b[1]-c[1])*y;
            if(fabs((a[0]-c[0])*y-(a[1]-c[1])*x)<1e-5 && fabs((b[0]-c[0])*y-(b[1]-c[1])*x)<1e-5 && u>=-1e-5 && v>=-1e-5 && u<=len+1e-5 && v<=len+1e-5)return true;}return false;
    };
    for(unsigned band=1;band<levels.size();++band)
    {
        double lo=levels[band-1],hi=levels[band],mid=(lo+hi)*.5;if(hi-lo<1e-8)continue;spans.clear();
        for(unsigned k=0;k<p.size();++k){auto a=xy(p[k]),b=xy(p[(k+1)%p.size()]);if(mid>(std::min)(a[1],b[1]) && mid<(std::max)(a[1],b[1]))spans.push_back({a[0]+(mid-a[1])*(b[0]-a[0])/(b[1]-a[1]),k});}
        std::sort(spans.begin(),spans.end(),[](const Span& a,const Span& b){return a.middle<b.middle;});if(spans.size()%2)return false;
        for(unsigned k=0;k<spans.size();k+=2)
        {
            if(spans[k+1].middle-spans[k].middle<1e-8)continue;
            UnitPose::Vec3 corners[]={point(spans[k].edge,lo),point(spans[k+1].edge,lo),point(spans[k+1].edge,hi),point(spans[k].edge,hi)};
            const unsigned forward[]={0,1,2,0,2,3},reverse[]={0,2,1,0,3,2};const unsigned* order=area<0?reverse:forward;
            for(unsigned t=0;t<6;t+=3){auto a=xy(corners[order[t]]),b=xy(corners[order[t+1]]),c=xy(corners[order[t+2]]);if(fabs((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]))<1e-10)continue;
                for(unsigned v=0;v<3;++v){GpuModels::Vertex vertex;vertex.position=corners[order[t+v]];vertex.normal=normal;vertex.piece=static_cast<float>(piece);vertex.index=color;vertex.bary[v]=1;
                    for(unsigned edge=0;edge<3;++edge)vertex.boundary[edge]=boundary(corners[order[t+(edge+1)%3]],corners[order[t+(edge+2)%3]])?1.f:0.f;made.push_back(vertex);if(made.size()+out.size()>262144)return false;}}
        }
    }
    if(made.empty())return false;out.insert(out.end(),made.begin(),made.end());return true;
}

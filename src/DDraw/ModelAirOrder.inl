// Only resolve exact painter ties. Never move a model across an effect, GUI
// layer, different projected position/altitude or a non-aircraft model.
unsigned StabilizeAirTies(WorldFrame& frame)
{
    auto body=[](const Layer& l)->const VisualMotion::Track*
    {
        if(!l.draw || !l.counted || !l.unit || l.unit->opacity<1 || !l.unit->skinned || l.unit->skinned->constructing || l.unit->skinned->shadow)return nullptr;
        const auto& m=l.unit->skinned->motion;return m && m->displayGrid && m->aircraft && m->orderId?m.get():nullptr;
    };
    if(std::none_of(frame.layers.begin(),frame.layers.end(),[&](const Layer& l){return body(l)!=nullptr;}))return 0;
    struct Group {size_t first,count;const VisualMotion::Track* motion;};
    std::vector<Group> run;std::vector<size_t> order(frame.layers.size());for(size_t i=0;i<order.size();++i)order[i]=i;unsigned changes=0;
    auto flush=[&]()
    {
        for(size_t first=0;first<run.size();)
        {
            size_t last=first+1;const auto& key=*run[first].motion;
            while(last<run.size()){const auto& next=*run[last].motion;if(key.orderZ!=next.orderZ || key.orderHeight!=next.orderHeight || key.anchorY!=next.anchorY)break;++last;}
            if(last-first>1)
            {
                size_t at=run[first].first;std::stable_sort(run.begin()+first,run.begin()+last,[](const Group& a,const Group& b){return a.motion->orderId<b.motion->orderId;});
                for(size_t n=first;n<last;++n)for(size_t j=0;j<run[n].count;++j){order[at]=run[n].first+j;if(order[at]!=at)++changes;++at;}
            }
            first=last;
        }
        run.clear();
    };
    for(size_t i=0;i<frame.layers.size();)
    {
        const auto& l=frame.layers[i];const auto* m=body(l);size_t count=1;
        if(!m && i+1<frame.layers.size() && l.draw && l.effect && l.unit && l.unit->skinned && l.unit->skinned->shadow)
        {
            auto next=body(frame.layers[i+1]);const auto& shadow=l.unit->skinned->motion;
            if(next && shadow && shadow->orderId==next->orderId && shadow->orderZ==next->orderZ && shadow->orderHeight==next->orderHeight){m=next;count=2;}
        }
        if(m){run.push_back({i,count,m});i+=count;}else{flush();++i;}
    }
    flush();if(!changes)return 0;
    std::vector<size_t> inverse(order.size());std::vector<Layer> sorted;sorted.reserve(order.size());
    for(size_t i=0;i<order.size();++i){inverse[order[i]]=i;sorted.push_back(std::move(frame.layers[order[i]]));}
    frame.layers.swap(sorted);for(auto& op:frame.recoveryOps){if(op.layer>=inverse.size())throw 1;op.layer=static_cast<unsigned>(inverse[op.layer]);}
    static_cast<Layer&>(frame)=frame.layers.front();return changes;
}

#!/usr/bin/env python3
"""Exercise production clearance batches with native queue-toggle semantics."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from mex_upgrade_test import DDRAW, build_harness


CASES = r'''
static Upgrade TwoBlockerPlan(World& world) {
    PutExtractor(world,3,23,21,1); PutExtractor(world,4,23,22,1);
    allowedGridSites = {Packed(17,17)};
    auto plan = world.candidate();
    assert(PrepareCandidate(world.ta,plan,false) && plan.clearance.size()==2);
    return plan;
}
static std::vector<UnitOrdersStruct*> QueueNodes(UnitStruct& constructor) {
    std::vector<UnitOrdersStruct*> result;
    for(auto* order=constructor.UnitOrders;order;order=order->NextOrder) {
        assert(result.size()<kMaxOrders);result.push_back(order);
    }
    return result;
}
static void TestClearanceBatchOrderAndCancellation() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    auto orders=QueueNodes(builder);assert(orders.size()==4);
    const auto targets=DestructionTargets(builder);
    assert(targets.size()==3 && orders[3]->BuildUnitID==3);
    for(auto* expected:{&world.old(),&world.units[3],&world.units[4]})
        assert(std::count(targets.begin(),targets.end(),expected)==1);
    // The constructor approaches from the top left: the old anchor is the
    // nearest exposed mex and must not be forced behind its clearance list.
    assert(targets.front()==&world.old());
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,orders[2]));
    // Already completed clearance nodes may have been destroyed and freed.
    auto* completed=orders[0];auto* completedTarget=completed->AttackTargat;Remove(&builder,completed);
    allocatedOrders.erase(std::remove_if(allocatedOrders.begin(),allocatedOrders.end(),
        [=](const std::unique_ptr<UnitOrdersStruct>& order){return order.get()==completed;}),allocatedOrders.end());
    completedTarget->UnitID=0;completedTarget->UnitSelected=0;
    gridAllowed=false;world.defs[3].buildLimit=0;
    assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
    assert(!builder.UnitOrders && upgradeBatches.empty());
}
static void TestManualAndSharedBlockerOrdersAreIndependent() {
    {
        World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
        Position_Dword position={};position.X=world.units[3].XPos;position.Y=world.units[3].YPos;
        Append(11,0,&builder,&world.units[3],&position,0,0);
        auto* manual=builder.UnitOrders;
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),true));
        assert(QueueNodes(builder).size()==5 && builder.UnitOrders==manual);
        const auto targets=DestructionTargets(builder);
        assert(std::count(targets.begin(),targets.end(),manual->AttackTargat)==2); // Never toggled off.
        assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
        assert(builder.UnitOrders==manual && !manual->NextOrder);
    }
    {
        World world;auto& builder=world.units[1];
        // A lower-tier extractor straddles two adjacent non-overlapping upgrade footprints.
        PutExtractor(world,3,23,21,3);
        auto plan=world.candidate();assert(PrepareCandidate(world.ta,plan,false) && plan.clearance.size()==1);
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
        PutExtractor(world,5,26,18);
        Aim(world,440,328,5);auto second=world.candidate();
        assert(PrepareCandidate(world.ta,second,false) && second.clearance.size()==1);
        assert(second.clearance[0]==plan.clearance[0]);
        assert(QueueUpgrade(world.ta,second,UpgradeActions(builder),true));
        auto orders=QueueNodes(builder);assert(orders.size()==6);
        UnitOrdersStruct* firstShared=nullptr;UnitOrdersStruct* secondShared=nullptr;
        for(unsigned i=0;i<3;++i)if(orders[i]->AttackTargat==&world.units[3])firstShared=orders[i];
        for(unsigned i=3;i<6;++i)if(orders[i]->AttackTargat==&world.units[3])secondShared=orders[i];
        assert(firstShared && secondShared && firstShared!=secondShared);
        assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
        orders=QueueNodes(builder);assert(orders.size()==3);
        const auto targets=DestructionTargets(builder);
        assert(targets.size()==2 && std::count(targets.begin(),targets.end(),&world.units[3])==1
            && std::count(targets.begin(),targets.end(),second.target)==1 && orders.back()->BuildUnitID==3);
        assert(CancelUpgrade(world.ta,second,UpgradeActions(builder)) && !builder.UnitOrders);
    }
}
static void TestEveryPartialFailureRollsBackDestruction() {
    for(int failure=1;failure<=4;++failure)for(bool queued:{false,true}) {
        World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
        Position_Dword position={};UnitOrdersStruct* manual=nullptr;
        if(queued){Append(99,0,&builder,nullptr,&position,0,0);manual=builder.UnitOrders;}
        failSendAt=nativeSends+failure;
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),queued));
        assert(builder.UnitOrders==manual && (!manual || !manual->NextOrder));
        assert(upgradeBatches.empty());
    }
}
static void TestShiftManualBuildsDoNotSuppressAnUpgrade() {
    for(int offset:{0,8,16})for(int type:{3,4}) {
        World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
        Position_Dword position=plan.buildPos;position.X=static_cast<unsigned short>(position.X+offset);
        Append(12,0,&builder,nullptr,&position,type,0);
        auto* manual=builder.UnitOrders;const auto identity=DescribeOrder(*manual);
        bool applied=false;
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),true,false,&applied) && applied);
        const auto nodes=QueueNodes(builder);assert(nodes.size()==5 && nodes.front()==manual);
        assert(SameOrderIdentity(DescribeOrder(*manual),identity));
        assert(nodes.back()->BuildUnitID==3 && nodes.back()!=manual);
        assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
        assert(builder.UnitOrders==manual && !manual->NextOrder);
        assert(SameOrderIdentity(DescribeOrder(*manual),identity));
    }
}
static void TestFailedPlainReplacementDocumentsNativeQueueLoss() {
    // The first accepted non-Shift command replaces the old native queue.
    // A later failed insertion rolls back this batch, not the old execution state.
    for(int failure=2;failure<=4;++failure) {
        World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
        Position_Dword position={};Append(99,0,&builder,nullptr,&position,0,0);
        assert(builder.UnitOrders);failSendAt=nativeSends+failure;
        bool applied=true;
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false,false,&applied));
        assert(!applied && !builder.UnitOrders && upgradeBatches.empty());
    }
    // Rejection before the first dispatch leaves even a non-Shift old queue intact.
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    Position_Dword position={};Append(99,0,&builder,nullptr,&position,0,0);
    auto* manual=builder.UnitOrders;const int sends=nativeSends;
    PutBuilding(world,7,3,3);plan.clearance.push_back(&world.units[7]);
    assert(!QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    assert(builder.UnitOrders==manual && !manual->NextOrder && nativeSends==sends);
}
static void TestQueueIdentityLifecycleAndBounds() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false) && !upgradeBatches.empty());
    for(auto* order:QueueNodes(builder))Remove(&builder,order);
    allocatedOrders.clear(); // Retained addresses must never be dereferenced.
    Position_Dword position={};Append(99,0,&builder,nullptr,&position,0,0);
    auto* manual=builder.UnitOrders;
    RefreshUpgradeBatches(world.ta);
    assert(upgradeBatches.empty() && builder.UnitOrders==manual);
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),true));
    world.ta.GameTime=0;RefreshUpgradeBatches(world.ta);
    assert(upgradeBatches.empty());
    // Corrupt/cyclic native queues fail before issuing any command.
    builder.UnitOrders=manual;manual->NextOrder=manual;
    const int before=nativeSends;
    assert(!QueueUpgrade(world.ta,plan,UpgradeActions(builder),true) && nativeSends==before);
    manual->NextOrder=nullptr;
}
static void TestRestoredClearanceAndExplicitTeardown() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    const auto saved=QueueNodes(builder);
    upgradeBatches.clear(); // Native save data has no local group ownership.
    CancelUpgrade(world.ta,plan,UpgradeActions(builder));
    assert(QueueNodes(builder)==saved); // Never leave destructive reclaims without their build.
    const int sends=nativeSends, removals=removedOrders;
    MexUpgrade::OnGameTeardown();
    assert(upgradeBatches.empty() && !batchWorld && !batchDefinitions && !batchUnits);
    assert(!feedback.world && batchPlayer==-1 && batchTick==0);
    assert(QueueNodes(builder)==saved && nativeSends==sends && removedOrders==removals);
    MexUpgrade::OnGameTeardown(); // Idempotent; no native queue or freed-memory access.
}
static void TestShiftRestoredClearanceRequiresStopWithoutDuplicating() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    const auto saved=QueueNodes(builder);assert(saved.size()==4);
    assert(saved.front()->AttackTargat==plan.target); // Anchor is not the final reclaim.
    upgradeBatches.clear(); // Restore native orders without their local ownership metadata.
    const int sends=nativeSends, removals=removedOrders;
    bool applied=true;
    assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT,&applied));
    assert(!applied && QueueNodes(builder)==saved && upgradeBatches.empty());
    assert(nativeSends==sends && removedOrders==removals);
}

static void TestNoOffFootprintReclaimCanBeQueued() {
    for(bool changeAnchor:{false,true}) {
        World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
        if(changeAnchor) {
            PutExtractor(world,6,3,3);plan.target=&world.units[6];
        } else {
            PutBuilding(world,7,3,3);plan.clearance.push_back(&world.units[7]);
        }
        const int sends=nativeSends;
        assert(!QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
        assert(nativeSends==sends && !builder.UnitOrders);
    }
}
static void TestShiftCancelAfterOldExtractorDisappears() {
    World world;SelectPreparedExtractor(world,"ARMMOHO","ARMMAS",3);auto& builder=world.units[1];
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&world.ta,0));
    auto* reclaim=builder.UnitOrders;auto* build=reclaim->NextOrder;
    assert(build && build->BuildUnitID==3);Remove(&builder,reclaim);
    world.old().UnitID=0;world.old().UnitSelected=0;
    for(auto& tile:world.map)if(tile.occupyingUnitNumber==2)tile.occupyingUnitNumber=0;
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,nullptr));
    const int sends=nativeSends;
    assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT));
    assert(!builder.UnitOrders && nativeSends==sends && upgradeBatches.empty());
}

static void TestRestoredBuildProtectedAfterOldExtractorGone() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    auto nodes=QueueNodes(builder);assert(nodes.size()==4);
    auto* gone=nodes[2]->AttackTargat;assert(gone);
    nodes[2]->AttackTargat=nullptr;
    gone->UnitID=0;gone->UnitSelected=0;
    upgradeBatches.clear(); // Simulate a restored queue with no local metadata.
    const int before=nativeSends, removals=removedOrders;
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,nodes[2]));
    assert(QueueNodes(builder)==nodes && nativeSends==before && removedOrders==removals);
}
static void TestPreparedEveryPartialFailureRollsBack() {
    for(int failure=1;failure<=4;++failure)for(bool queued:{false,true}) {
        World world;SelectPreparedExtractor(world);PutExtractor(world,3,23,22,1);PutExtractor(world,5,17,17,2);
        auto& builder=world.units[1];UnitOrdersStruct* manual=nullptr;
        if(queued){Position_Dword position={};Append(99,0,&builder,nullptr,&position,0,0);manual=builder.UnitOrders;}
        failSendAt=nativeSends+failure;world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,queued?MK_SHIFT:0};DispatchPreparedExtractorBuild(message);
        assert(nativePreparedCommands==0 && builder.UnitOrders==manual && (!manual || !manual->NextOrder));
        assert(upgradeBatches.empty());
    }
}
static void TestPreparedExactCancellationAndOldGone() {
    World world;SelectPreparedExtractor(world);auto& builder=world.units[1];
    PutExtractor(world,5,26,18);
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    unsigned message[3]={0,0,MK_SHIFT};DispatchPreparedExtractorBuild(message);
    world.ta.MouseMapPos.X=440;world.ta.MouseMapPos.Y=328;DispatchPreparedExtractorBuild(message);
    auto orders=QueueNodes(builder);assert(orders.size()==4);
    auto* firstReclaim=orders[0];auto* secondReclaim=orders[2];auto* secondBuild=orders[3];
    Remove(&builder,firstReclaim);world.old().UnitID=0;world.old().UnitSelected=0;
    for(auto& tile:world.map)if(tile.occupyingUnitNumber==2)tile.occupyingUnitNumber=0;
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    const int sends=nativeSends;DispatchPreparedExtractorBuild(message);
    orders=QueueNodes(builder);
    assert(nativeSends==sends && nativePreparedCommands==0);
    assert(orders.size()==2 && orders[0]==secondReclaim && orders[1]==secondBuild);
}

// A larger real unit pool and dense map keep these scenarios independent of
// the small legacy fixture's slot count and deliberately unsorted clearances.
struct PackedSite {
    World world;
    std::vector<UnitStruct> units;
    PackedSite(int width,int height):world(width,height),units(64) {
        units[1]=world.units[1];
        auto& ta=world.ta;ta.BeginUnitsArray_p=units.data();ta.EndOfUnitsArray_p=units.data()+63;
        world.owner().Units=units.data()+1;world.owner().UnitsAry_End=units.data()+63;
        for(auto& cell:world.map)cell=FeatureStruct{};
    }
    UnitStruct& builder(){return units[1];}
    void Mex(int slot,int x,int y,int width=1,int height=1) {
        assert(slot>=2 && slot<64);
        auto& u=units[slot];u=UnitStruct{};u.UnitID=2;u.UnitInGameIndex=static_cast<short>(slot);
        u.UnitType=&world.defs[2];u.Owner_PlayerPtr0=&world.owner();u.UnitSelected=0x10000000;
        u.XGridPos=x;u.YGridPos=y;u.SizeFootX=width;u.SizeFootZ=height;
        u.XPos=static_cast<unsigned short>(x*16+width*8);u.YPos=static_cast<unsigned short>(y*16+height*8);
        for(int row=y;row<y+height;++row)for(int col=x;col<x+width;++col)
            world.map[row*32+col].occupyingUnitNumber=slot;
    }
    Upgrade Plan(int left,int top,int anchor) {
        auto& def=world.defs[3];Position_Dword position={};
        position.X=static_cast<unsigned short>(left*16+def.FootX*8);
        position.Y=static_cast<unsigned short>(top*16+def.FootY*8);position.Z=77;
        Upgrade plan={&builder(),&units[anchor],def.UnitName,3,position,{}};
        for(unsigned slot=2;slot<units.size();++slot)
            if(units[slot].UnitID && slot!=static_cast<unsigned>(anchor)
                && ReplacementIntersectsTarget(units[slot],def,left,top))plan.clearance.push_back(&units[slot]);
        std::reverse(plan.clearance.begin(),plan.clearance.end()); // Input scan order is not a reachability hint.
        return plan;
    }
};
static bool HasFreeSide(const UnitStruct& mex,const std::vector<FeatureStruct>& map) {
    const auto free=[&](int x,int y){return x>=0 && x<32 && y>=0 && y<32 && !map[y*32+x].occupyingUnitNumber;};
    for(int x=mex.XGridPos;x<mex.XGridPos+mex.SizeFootX;++x)
        if(free(x,mex.YGridPos-1)||free(x,mex.YGridPos+mex.SizeFootZ))return true;
    for(int y=mex.YGridPos;y<mex.YGridPos+mex.SizeFootZ;++y)
        if(free(mex.XGridPos-1,y)||free(mex.XGridPos+mex.SizeFootX,y))return true;
    return false;
}
static void AssertPackedReclaimSequence(PackedSite& site,const Upgrade& plan,bool requireWholeOuterLayer) {
    const auto map=site.world.map;
    std::vector<UnitStruct*> expected=plan.clearance;expected.push_back(plan.target);
    std::vector<UnitStruct*> initialEdges;
    for(auto* mex:expected)if(HasFreeSide(*mex,map))initialEdges.push_back(mex);
    assert(!initialEdges.empty());
    assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),false));
    const auto nodes=QueueNodes(site.builder());
    const auto targets=DestructionTargets(site.builder());
    assert(targets.size()==expected.size() && nodes.size()==expected.size()+1);
    assert(nodes.back()->BuildUnitID==3 && !nodes.back()->AttackTargat);
    auto cleared=map;
    for(unsigned index=0;index<targets.size();++index) {
        auto* mex=targets[index];
        assert(std::count(expected.begin(),expected.end(),mex)==1);
        assert(std::count(targets.begin(),targets.end(),mex)==1);
        // Independent physical occupancy check: each next reclaim has a free
        // exterior side after only its actual predecessors have been removed.
        assert(HasFreeSide(*mex,cleared));
        if(requireWholeOuterLayer && index<initialEdges.size())
            assert(std::find(initialEdges.begin(),initialEdges.end(),mex)!=initialEdges.end());
        for(auto& cell:cleared)if(cell.occupyingUnitNumber==static_cast<unsigned short>(mex->UnitInGameIndex))
            cell.occupyingUnitNumber=0;
    }
    assert(site.world.map.size()==map.size() && std::memcmp(map.data(),site.world.map.data(),map.size()*sizeof(map[0]))==0);
    assert(MexUpgrade::IsQueuedBuild(&site.world.ta,&site.builder(),nodes[nodes.size()-2]));
    assert(CancelUpgrade(site.world.ta,plan,UpgradeActions(site.builder())));
    assert(!site.builder().UnitOrders && upgradeBatches.empty());
}
static void TestPackedRectanglesStartAtAccessibleEdges() {
    for(int side=0;side<4;++side) {
        PackedSite site(7,3);const int left=10,top=12;
        for(int row=0;row<3;++row)for(int column=0;column<7;++column)
            site.Mex(2+row*7+column,left+column,top+row);
        site.builder().XPos=static_cast<unsigned short>((side==0?6:side==1?21:13)*16+8);
        site.builder().YPos=static_cast<unsigned short>((side==2?8:side==3?18:13)*16+8);
        auto plan=site.Plan(left,top,2+7+3); // Deliberately use an interior anchor.
        AssertPackedReclaimSequence(site,plan,true);
    }
}
static void TestLargerPackOutsideChosenFootprintIsUntouched() {
    PackedSite site(3,3);const int left=9,top=12;
    for(int row=0;row<3;++row)for(int column=0;column<9;++column)
        site.Mex(2+row*9+column,left+column,top+row);
    site.builder().XPos=6*16+8;site.builder().YPos=13*16+8;
    auto plan=site.Plan(left+3,top,2+9+4);
    assert(plan.clearance.size()==8);
    const auto originalMap=site.world.map;
    assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),false));
    auto targets=DestructionTargets(site.builder());assert(targets.size()==9);
    // A local left/right edge is still inside the larger pack: only the top
    // and bottom rows are initially exposed, even though the builder is left.
    for(unsigned i=0;i<6;++i)assert(targets[i]->YGridPos==top || targets[i]->YGridPos==top+2);
    for(auto* target:targets)assert(target->XGridPos>=left+3 && target->XGridPos<left+6);
    assert(std::memcmp(originalMap.data(),site.world.map.data(),originalMap.size()*sizeof(originalMap[0]))==0);
    assert(CancelUpgrade(site.world.ta,plan,UpgradeActions(site.builder())));
    assert(!site.builder().UnitOrders);
}

static void TestEnclosedHoleIsNotAnOutsideEntrance() {
    for(bool inside:{false,true}) {
        PackedSite site(5,5);const int left=10,top=10;
        for(int row=0;row<5;++row)for(int col=0;col<5;++col)
            if(row!=2 || col!=2)site.Mex(2+row*5+col,left+col,top+row);
        site.builder().XPos=static_cast<unsigned short>((inside?12:7)*16+8);
        site.builder().YPos=12*16+8;
        const auto plan=site.Plan(left,top,2+2*5+1);
        assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),false));
        const auto targets=DestructionTargets(site.builder());assert(targets.size()==24);
        if(inside) {
            // The constructor already occupies the cavity, so its adjacent mex
            // is reachable without walking through the surrounding buildings.
            const auto* first=targets.front();
            assert(((first->XGridPos==11 || first->XGridPos==13) && first->YGridPos==12)
                || ((first->YGridPos==11 || first->YGridPos==13) && first->XGridPos==12));
        } else {
            // Empty ground in the sealed centre is not an entrance from outside.
            for(unsigned i=0;i<16;++i)assert(targets[i]->XGridPos==left || targets[i]->XGridPos==left+4
                || targets[i]->YGridPos==top || targets[i]->YGridPos==top+4);
        }
        assert(CancelUpgrade(site.world.ta,plan,UpgradeActions(site.builder())));
    }
}

static void TestUnequalFootprintsAndAirConstructor() {
    for(bool air:{false,true}) {
        PackedSite site(4,4);if(air)site.world.defs[1].UnitTypeMask_0|=canfly;
        const int widths[]={1,2,1},offsets[]={0,1,3};
        for(int row=0;row<3;++row)for(int col=0;col<3;++col)
            site.Mex(2+row*3+col,10+offsets[col],12+offsets[row],widths[col],widths[row]);
        site.builder().XPos=6*16+8;site.builder().YPos=13*16+8;
        auto plan=site.Plan(10,12,6);AssertPackedReclaimSequence(site,plan,true);
    }
    PackedSite single(3,3);single.Mex(2,12,12,2,2);
    auto plan=single.Plan(11,11,2);assert(plan.clearance.empty());
    AssertPackedReclaimSequence(single,plan,true);
}
static void TestAnchorMayBeFirstOrMiddleAndTiesAreStable() {
    for(int anchor:{2,3}) {
        PackedSite site(3,1);for(int col=0;col<3;++col)site.Mex(2+col,12+col,12);
        site.builder().XPos=9*16+8;site.builder().YPos=12*16+8;
        const auto plan=site.Plan(12,12,anchor);
        assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),false));
        const auto targets=DestructionTargets(site.builder());
        assert(targets.size()==3 && targets[0]==&site.units[2] && targets[1]==&site.units[3]);
        assert(targets[anchor-2]==plan.target);
        assert(CancelUpgrade(site.world.ta,plan,UpgradeActions(site.builder())) && !site.builder().UnitOrders);
    }
    PackedSite tie(3,1);tie.Mex(2,12,12);tie.Mex(3,14,12);
    tie.builder().XPos=13*16+8;tie.builder().YPos=9*16+8;
    const auto plan=tie.Plan(12,12,3);
    assert(QueueUpgrade(tie.world.ta,plan,UpgradeActions(tie.builder()),false));
    const auto targets=DestructionTargets(tie.builder());assert(targets.size()==2 && targets[0]==&tie.units[2]);
    assert(CancelUpgrade(tie.world.ta,plan,UpgradeActions(tie.builder())));
}
static void TestPackedEveryInsertionFailureIsTransactional() {
    for(int failure=1;failure<=10;++failure)for(bool shift:{false,true}) {
        PackedSite site(3,3);for(int y=0;y<3;++y)for(int x=0;x<3;++x)site.Mex(2+y*3+x,12+x,12+y);
        site.builder().XPos=8*16;site.builder().YPos=13*16;
        const auto plan=site.Plan(12,12,6);UnitOrdersStruct* manual=nullptr;
        if(shift){Position_Dword pos={};Append(99,0,&site.builder(),nullptr,&pos,0,0);manual=site.builder().UnitOrders;}
        const int priorSends=nativeSends;failSendAt=priorSends+failure;
        assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),shift));
        assert(site.builder().UnitOrders==manual && (!manual || !manual->NextOrder));
        assert(upgradeBatches.empty());
    }
}
static void TestEdgeOrderingFallbackDoesNotExpandTargets() {
    PackedSite buried(1,1);for(int y=0;y<3;++y)for(int x=0;x<3;++x)buried.Mex(2+y*3+x,12+x,12+y);
    const auto plan=buried.Plan(13,13,6);assert(plan.clearance.empty());
    assert(QueueUpgrade(buried.world.ta,plan,UpgradeActions(buried.builder()),false));
    const auto targets=DestructionTargets(buried.builder());assert(targets.size()==1 && targets[0]==plan.target);
    assert(CancelUpgrade(buried.world.ta,plan,UpgradeActions(buried.builder())));
    // A missing map keeps a bounded deterministic fallback and cannot turn
    // neighbours into destruction targets.
    PackedSite invalid(3,1);invalid.Mex(2,12,12);invalid.Mex(3,14,12);
    std::vector<UnitStruct*> input={&invalid.units[3],&invalid.units[2]};
    invalid.world.ta.FeatureMap=nullptr;
    SortReclaimsFromEdges(invalid.world.ta,invalid.builder(),input);
    assert(input.size()==2 && input[0]==&invalid.units[2] && input[1]==&invalid.units[3]);
    // A too-wide geometry window must return before indexing map storage.
    invalid.world.ta.FeatureMap=invalid.world.map.data();invalid.world.ta.FeatureMapSizeX=512;
    invalid.units[2].XGridPos=0;invalid.units[2].SizeFootX=200;invalid.units[3].XGridPos=205;
    input={&invalid.units[3],&invalid.units[2]};
    SortReclaimsFromEdges(invalid.world.ta,invalid.builder(),input);
    assert(input.size()==2 && input[0]==&invalid.units[2] && input[1]==&invalid.units[3]);
}

static std::vector<short> ReclaimSlotsWithForeignHalo(bool foreignBuilding) {
    PackedSite site(3,3);
    for(int y=0;y<3;++y)for(int x=0;x<3;++x)site.Mex(2+y*3+x,12+x,12+y);
    site.builder().XPos=8*16;site.builder().YPos=13*16+8;
    if(foreignBuilding) {
        // Outside the replacement footprint, directly against its nearest edge.
        // Raw hidden occupancy used to defer the left-middle mex to an inner layer.
        site.Mex(40,11,12,1,3);
        site.units[40].Owner_PlayerPtr0=&site.world.ta.Players[1];
    }
    const auto originalMap=site.world.map;const auto plan=site.Plan(12,12,6);
    assert(plan.clearance.size()==8);
    assert(QueueUpgrade(site.world.ta,plan,UpgradeActions(site.builder()),false));
    std::vector<short> slots;
    for(auto* target:DestructionTargets(site.builder())) {
        assert(target->Owner_PlayerPtr0==&site.world.owner());
        assert(target->UnitInGameIndex!=40);slots.push_back(target->UnitInGameIndex);
    }
    assert(slots.size()==9);
    assert(std::memcmp(originalMap.data(),site.world.map.data(),originalMap.size()*sizeof(originalMap[0]))==0);
    assert(CancelUpgrade(site.world.ta,plan,UpgradeActions(site.builder())));
    return slots;
}
static void TestForeignHaloCannotRevealItselfThroughReclaimOrder() {
    assert(ReclaimSlotsWithForeignHalo(false)==ReclaimSlotsWithForeignHalo(true));
}

static void TestFocusedClearanceQueues() {
    TestPackedRectanglesStartAtAccessibleEdges();
    TestLargerPackOutsideChosenFootprintIsUntouched();
    TestEnclosedHoleIsNotAnOutsideEntrance();
    TestUnequalFootprintsAndAirConstructor();
    TestAnchorMayBeFirstOrMiddleAndTiesAreStable();
    TestPackedEveryInsertionFailureIsTransactional();
    TestEdgeOrderingFallbackDoesNotExpandTargets();
    TestForeignHaloCannotRevealItselfThroughReclaimOrder();
    TestClearanceBatchOrderAndCancellation();
    TestManualAndSharedBlockerOrdersAreIndependent();
    TestEveryPartialFailureRollsBackDestruction();
    TestShiftManualBuildsDoNotSuppressAnUpgrade();
    TestFailedPlainReplacementDocumentsNativeQueueLoss();
    TestQueueIdentityLifecycleAndBounds();
    TestRestoredClearanceAndExplicitTeardown();
    TestShiftRestoredClearanceRequiresStopWithoutDuplicating();
    TestRestoredBuildProtectedAfterOldExtractorGone();
    TestNoOffFootprintReclaimCanBeQueued();
    TestShiftCancelAfterOldExtractorDisappears();
    TestPreparedEveryPartialFailureRollsBack();
    TestPreparedExactCancellationAndOldGone();
    std::cout<<"Clearance batches: ordering, shared/manual nodes, rollback and lifecycle passed\n";
}
'''


def main():
    harness = build_harness((DDRAW / "MexUpgrade.cpp").read_text())
    harness = harness.replace("int main(int argc, char** argv) {", CASES + "\nint main(int argc, char** argv) {", 1)
    harness = harness.replace("        TestMenuPlacementOnlyAndEligibility();", "        TestMenuPlacementOnlyAndEligibility();\n        TestFocusedClearanceQueues();", 1)
    with tempfile.TemporaryDirectory(prefix="mex-clearance-queue-") as temp:
        cpp = Path(temp) / "queue.cpp"
        cpp.write_text(harness)
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = env.get("ASAN_OPTIONS", "") + ":detect_leaks=0"
        binary = Path(temp) / "queue"
        subprocess.run(shlex.split(os.environ.get("CXX", "g++")) + [
            "-std=c++11", "-Wall", "-Wextra", "-Werror", "-g",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
            "-I", str(DDRAW), "-DMEX_UPGRADE_ENABLE=1", "-DCONSTRUCTION_KICKOUT_ENABLE=1",
            str(cpp), "-o", str(binary),
        ], check=True)
        for enabled in ("1", "0"):
            subprocess.run([str(binary), enabled], check=True, env=env)



if __name__ == "__main__":
    main()

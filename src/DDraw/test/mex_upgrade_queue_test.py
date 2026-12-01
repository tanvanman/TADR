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
    PutBuilding(world,3,17,17); PutBuilding(world,4,23,22);
    allowedGridSites = {Packed(17,17)};
    auto plan = world.candidate();
    assert(PrepareUpgrade(world.ta,plan,false) && plan.clearance.size()==2);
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
    assert(orders[0]->AttackTargat==&world.units[3] && orders[1]->AttackTargat==&world.units[4]);
    assert(orders[2]->AttackTargat==&world.old() && orders[3]->BuildUnitID==3);
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,orders[2]));
    // Already completed clearance nodes may have been destroyed and freed.
    auto* completed=orders[0];Remove(&builder,completed);
    allocatedOrders.erase(std::remove_if(allocatedOrders.begin(),allocatedOrders.end(),
        [=](const std::unique_ptr<UnitOrdersStruct>& order){return order.get()==completed;}),allocatedOrders.end());
    world.units[3].UnitID=0;world.units[3].UnitSelected=0;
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
        assert(manual->NextOrder->AttackTargat==manual->AttackTargat); // Never toggled off.
        assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
        assert(builder.UnitOrders==manual && !manual->NextOrder);
    }
    {
        World world;auto& builder=world.units[1];
        // A wide windmill straddles two adjacent non-overlapping upgrade footprints.
        PutBuilding(world,3,23,17,3,1);
        auto plan=world.candidate();assert(PrepareUpgrade(world.ta,plan,false) && plan.clearance.size()==1);
        assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
        PutExtractor(world,5,26,18);
        Aim(world,440,328,5);auto second=world.candidate();
        assert(PrepareUpgrade(world.ta,second,false) && second.clearance.size()==1);
        assert(second.clearance[0]==plan.clearance[0]);
        assert(QueueUpgrade(world.ta,second,UpgradeActions(builder),true));
        auto orders=QueueNodes(builder);assert(orders.size()==6);
        assert(orders[0]->AttackTargat==orders[3]->AttackTargat && orders[0]!=orders[3]);
        assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
        orders=QueueNodes(builder);assert(orders.size()==3);
        assert(orders[0]->AttackTargat==&world.units[3] && orders[1]->AttackTargat==second.target);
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
    assert(CancelUpgrade(world.ta,plan,UpgradeActions(builder)));
    assert(QueueNodes(builder)==saved); // Never leave destructive reclaims without their build.
    const int sends=nativeSends, removals=removedOrders;
    MexUpgrade::OnGameTeardown();
    assert(upgradeBatches.empty() && !batchWorld && !batchDefinitions && !batchUnits);
    assert(!feedback.world && batchPlayer==-1 && batchTick==0);
    assert(QueueNodes(builder)==saved && nativeSends==sends && removedOrders==removals);
    MexUpgrade::OnGameTeardown(); // Idempotent; no native queue or freed-memory access.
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
    World world;auto& builder=world.units[1];MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
    auto* reclaim=builder.UnitOrders;auto* build=reclaim->NextOrder;
    assert(build && build->BuildUnitID==3);Remove(&builder,reclaim);
    world.old().UnitID=0;world.old().UnitSelected=0;
    for(auto& tile:world.map)if(tile.occupyingUnitNumber==2)tile.occupyingUnitNumber=0;
    Aim(world,build->Pos.X,build->Pos.Y);world.ta.MouseMapPos.Z=build->Pos.Z;
    assert(!MexUpgrade::GetPreview(&world.ta,preview));
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,nullptr));
    const int sends=nativeSends;click.fwKeys=MK_SHIFT;
    assert(MexUpgrade::TryCommand(&world.ta,&click));
    assert(!builder.UnitOrders && nativeSends==sends && upgradeBatches.empty());
}

static void TestRestoredBuildProtectedAfterOldExtractorGone() {
    World world;auto plan=TwoBlockerPlan(world);auto& builder=world.units[1];
    assert(QueueUpgrade(world.ta,plan,UpgradeActions(builder),false));
    auto nodes=QueueNodes(builder);assert(nodes.size()==4);
    nodes[2]->AttackTargat=nullptr;
    world.old().UnitID=0;world.old().UnitSelected=0;
    upgradeBatches.clear(); // Simulate a restored queue with no local metadata.
    const int before=nativeSends, removals=removedOrders;
    assert(MexUpgrade::IsQueuedBuild(&world.ta,&builder,nodes[2]));
    assert(QueueNodes(builder)==nodes && nativeSends==before && removedOrders==removals);
}
static void TestPreparedEveryPartialFailureRollsBack() {
    for(int failure=1;failure<=4;++failure)for(bool queued:{false,true}) {
        World world;SelectPreparedExtractor(world);PutBuilding(world,3,23,22);PutExtractor(world,5,17,17,2);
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
static void TestFocusedClearanceQueues() {
    TestClearanceBatchOrderAndCancellation();
    TestManualAndSharedBlockerOrdersAreIndependent();
    TestEveryPartialFailureRollsBackDestruction();
    TestQueueIdentityLifecycleAndBounds();
    TestRestoredClearanceAndExplicitTeardown();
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
    harness = harness.replace("        TestUpgradePreviewStateAndContext();", "        TestUpgradePreviewStateAndContext();\n        TestFocusedClearanceQueues();", 1)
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

#!/usr/bin/env python3
"""Run actual cursor transport with a TA-owned recorder/COM proxy mock.

No sockets, native process access or live DirectPlay objects are used. Only the
native signature-read address, SDK declarations and SEH spelling are adapted.
"""
from pathlib import Path
import os
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
source = re.sub(r'^#include "[^"\n]+"\s*$', '', (ROOT / 'AlliedCursorTransport.cpp').read_text(), flags=re.M)
assert source.count('reinterpret_cast<const void*>(kNativeSend)') == 1
source = source.replace('reinterpret_cast<const void*>(kNativeSend)', 'nativeSignature.data()')

STUBS = r'''
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "AlliedCursorTransport.h"
#include "ChatHijackIds.h"
#define WINAPI
#define __try try
#define __except(x) catch (...)
#define EXCEPTION_EXECUTE_HANDLER 1
using HRESULT = std::int32_t;
constexpr HRESULT E_FAIL = static_cast<HRESULT>(0x80004005u);
#define SUCCEEDED(result) ((result) >= 0)
constexpr unsigned WATCH = 0x40;
constexpr int TAInGame = 3;
enum PlayerType { Player_none=0,Player_LocalHuman=1,Player_LocalAI=2,Player_RemoteHuman=3,Player_RemoteAI=4 };
#pragma pack(push, 1)
struct PlayerInfoData { unsigned PropertyMask=0; PlayerType type=Player_LocalHuman; };
struct PlayerStruct {
    int PlayerActive=1, DirectPlayID=0;
    PlayerType My_PlayerType=Player_RemoteHuman;
    PlayerInfoData* PlayerInfo=nullptr;
    char AllyFlagAry[10]={};
};
struct HAPINETStruct { unsigned char prefix[0x4c5]={}; void* directPlayInterface=nullptr; };
struct TAdynmemStruct {
    unsigned char prefix[0x14]={};
    HAPINETStruct hapinet;
    PlayerStruct Players[10]; int LocalHumanPlayer_PlayerID=0;
};
#pragma pack(pop)
PlayerType GetInferredPlayerType(PlayerStruct* p) {
    if (p->My_PlayerType==Player_LocalHuman || p->My_PlayerType==Player_LocalAI) return p->My_PlayerType;
    return p->PlayerInfo->type==Player_LocalHuman ? Player_RemoteHuman : Player_RemoteAI;
}
struct Shared { int TAProgress=TAInGame; bool PlayingDemo=false; } shared;
Shared* DataShare=&shared;
TAdynmemStruct* world=nullptr;
TAdynmemStruct** TAmainStruct_PtrPtr=&world;
std::array<unsigned char,77> nativeSignature={};
std::uint32_t wallClock=20000;
unsigned GetTickCount() { return wallClock; }
std::vector<std::string> logs;
struct IDDrawSurface {
    static void OutptTxt(const char* value) { logs.emplace_back(value); }
    template<class... Args> static void OutptFmtTxt(const char* format,Args...) { logs.emplace_back(format); }
};
'''

TESTS = r'''
#if ALLIED_CURSORS_ENABLE
unsigned adds=0,releases=0,sends=0,references=1,flags=999,length=0,sourceDpid=0,targetDpid=0;
HRESULT providerResult=0;
bool throwAdd=false,throwSend=false,throwRelease=false;
unsigned sendTime=0;
AlliedCursorTransport::WirePacket captured={};
unsigned long Add(DirectPlay*) {
    ++adds;
    if (throwAdd) throw std::runtime_error("mock invalid AddRef");
    return ++references;
}
unsigned long Release(DirectPlay*) {
    ++releases; --references;
    if (throwRelease) throw std::runtime_error("mock invalid Release");
    return references;
}
HRESULT Send(DirectPlay*,unsigned from,unsigned to,unsigned nativeFlags,const void* bytes,unsigned size) {
    ++sends; flags=nativeFlags;length=size;sourceDpid=from;targetDpid=to;
    assert(references==2 && size==72 && nativeFlags==0);
    std::memcpy(captured.data(),bytes,size);wallClock+=sendTime;
    if (throwSend) throw std::runtime_error("mock invalid Send");
    return providerResult;
}
DirectPlayVTable methods={nullptr,Add,Release,{},Send};
DirectPlay object={&methods};

void Reset() {
    g_checked=false;g_ready=false;g_slowLogAt=0;
    std::copy(std::begin(kNativeSendBytes),std::end(kNativeSendBytes),nativeSignature.begin());
    adds=releases=sends=0;references=1;flags=999;length=0;
    providerResult=0;throwAdd=throwSend=throwRelease=false;sendTime=0;
    captured={};logs.clear();shared={};DataShare=&shared;wallClock=20000;object.methods=&methods;
}
struct World {
    TAdynmemStruct ta;PlayerInfoData info[10];
    World() {
        world=&ta;ta.hapinet.directPlayInterface=&object;
        for (int slot=0;slot<10;++slot) {
            ta.Players[slot].DirectPlayID=1000+slot;ta.Players[slot].PlayerInfo=&info[slot];
            ta.Players[slot].AllyFlagAry[0]=1;ta.Players[0].AllyFlagAry[slot]=1;
        }
        ta.Players[0].My_PlayerType=Player_LocalHuman;
    }
};
AlliedCursorProtocol::Packet Packet() {
    return AlliedCursorProtocol::Make(ChatHijackId::AlliedCursor,AlliedCursorProtocol::Hello,1234);
}
void TestInstallGuard() {
    Reset();World w;
    assert(!AlliedCursorTransport::Send(1000,1001,Packet()) && !adds);
    for (unsigned byte=0;byte<nativeSignature.size();++byte) {
        Reset();nativeSignature[byte]^=1;
        assert(!AlliedCursorTransport::Install());
        assert(!AlliedCursorTransport::Install());
        assert(logs.size()==1 && logs[0].find("signature mismatch")!=std::string::npos);
        assert(!AlliedCursorTransport::Send(1000,1001,Packet()) && !adds && !sends);
    }
    Reset();assert(AlliedCursorTransport::Install());assert(AlliedCursorTransport::Install());assert(logs.size()==1);
    assert(AlliedCursorTransport::Send(1000,1001,Packet()));
    assert(adds==1 && releases==1 && references==1 && sends==1 && flags==0 && length==72);
    assert(sourceDpid==1000 && targetDpid==1001 && captured==AlliedCursorTransport::Encode(Packet()));
}
void TestAuthorizationAndTransitions() {
    for (int reason=0;reason<19;++reason) {
        Reset();World w;assert(AlliedCursorTransport::Install());
        unsigned from=1000,to=1001;
        switch(reason) {
        case 0:from=1002;break;case 1:from=0;break;case 2:to=0;break;
        case 3:to=from;break;case 4:to=9876;break;
        case 5:w.ta.Players[0].AllyFlagAry[1]=0;break;
        case 6:w.ta.Players[1].AllyFlagAry[0]=0;break;
        case 7:w.info[1].type=Player_LocalAI;break;
        case 8:w.info[1].PropertyMask=WATCH;break;
        case 9:w.ta.Players[1].PlayerActive=0;break;
        case 10:w.ta.Players[0].PlayerInfo=nullptr;break;
        case 11:w.info[0].PropertyMask=WATCH;break;
        case 12:w.ta.Players[0].My_PlayerType=Player_LocalAI;break;
        case 13:DataShare=nullptr;break;case 14:shared.PlayingDemo=true;break;
        case 15:shared.TAProgress=0;break;case 16:world=nullptr;break;
        case 17:w.ta.LocalHumanPlayer_PlayerID=-1;break;case 18:w.ta.LocalHumanPlayer_PlayerID=10;break;
        }
        assert(!AlliedCursorTransport::Send(from,to,Packet()));
        assert(!adds && !releases && !sends && references==1 && g_ready);
    }
    Reset();World w;assert(AlliedCursorTransport::Install());
    w.ta.hapinet.directPlayInterface=nullptr;
    assert(!AlliedCursorTransport::Send(1000,1001,Packet()) && !adds && g_ready);
    w.ta.hapinet.directPlayInterface=&object;
    assert(AlliedCursorTransport::Send(1000,1001,Packet()));
}
void TestInvalidEnvelope() {
    Reset();World w;assert(AlliedCursorTransport::Install());
    auto packet=Packet();packet.msgId=0x60;
    assert(!AlliedCursorTransport::Send(1000,1001,packet));
    packet=Packet();packet.version=2;
    assert(!AlliedCursorTransport::Send(1000,1001,packet));
    packet=Packet();packet.reserved[8]=1;
    assert(!AlliedCursorTransport::Send(1000,1001,packet));
    assert(!adds && !releases && !sends);
}
void TestFailureCleanupAndNoFallback() {
    Reset();World w;assert(AlliedCursorTransport::Install());
    providerResult=E_FAIL;
    assert(!AlliedCursorTransport::Send(1000,1001,Packet()));
    assert(sends==1 && adds==1 && releases==1 && references==1 && g_ready);
    providerResult=0;
    assert(AlliedCursorTransport::Send(1000,1001,Packet()) && sends==2);
    for (int reason=0;reason<4;++reason) {
        Reset();assert(AlliedCursorTransport::Install());
        DirectPlayVTable broken=methods;
        if (reason==0) { broken.send=nullptr;object.methods=&broken; }
        if (reason==1) throwAdd=true;
        if (reason==2) throwSend=true;
        if (reason==3) throwRelease=true;
        assert(!AlliedCursorTransport::Send(1000,1001,Packet()) && !g_ready);
        const auto previousSends=sends;const auto previousAdds=adds;const auto previousLogs=logs.size();
        assert(!AlliedCursorTransport::Send(1000,1001,Packet()));
        assert(sends==previousSends && adds==previousAdds && logs.size()==previousLogs);
        assert(logs.size()==2 && references==1);
        if(reason>=2)assert(adds==1 && releases==1 && sends==1);
    }
}
void TestSlowSendDiagnostics() {
    Reset();World w;assert(AlliedCursorTransport::Install());
    sendTime=30;assert(AlliedCursorTransport::Send(1000,1001,Packet()));assert(logs.size()==2);
    for(int i=0;i<10;++i)assert(AlliedCursorTransport::Send(1000,1001,Packet()));
    assert(logs.size()==2);
    wallClock+=10000;assert(AlliedCursorTransport::Send(1000,1001,Packet()));assert(logs.size()==3);
    assert(references==1 && adds==releases && sends==12);
}
#endif
int main() {
#if ALLIED_CURSORS_ENABLE
    TestInstallGuard();TestAuthorizationAndTransitions();TestInvalidEnvelope();
    TestFailureCleanupAndNoFallback();TestSlowSendDiagnostics();
    std::cout << "Cursor transport: native guard, recorder COM path, flags0, ownership, failures and wire passed\n";
#else
    assert(!AlliedCursorTransport::Install());
    const auto packet=AlliedCursorProtocol::Make(ChatHijackId::AlliedCursor,AlliedCursorProtocol::Hello,1);
    assert(!AlliedCursorTransport::Send(1000,1001,packet));assert(logs.empty());
    std::cout << "Compiled-out cursor transport never reads native state or sends\n";
#endif
}
'''

with tempfile.TemporaryDirectory(prefix='cursor-transport-') as temp:
    path = Path(temp) / 'transport.cpp'
    path.write_text(STUBS + source + TESTS)
    for enabled in (0, 1):
        binary = Path(temp) / ('transport-' + str(enabled))
        command = shlex.split(os.environ.get('CXX', 'g++')) + [
            '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
            '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-pthread',
            '-DALLIED_CURSORS_ENABLE=' + str(enabled), '-I', str(ROOT), str(path), '-o', str(binary)]
        subprocess.run(command, check=True)
        env = os.environ.copy()
        env['ASAN_OPTIONS'] = env.get('ASAN_OPTIONS', '') + ':detect_leaks=0'
        subprocess.run([str(binary)], check=True, env=env)

#include "link.hpp"
#include <iostream>
#include <cmath>
#include <cstdlib>
using namespace naad::net;
using namespace std::chrono_literals;
void require(bool ok,const char* what){if(!ok){std::cerr<<"FAIL: "<<what<<'\n';std::exit(1);}}
int main(){
    Ring<2,8> r; int16_t a[16], b[16]{}; for(int i=0;i<16;++i)a[i]=i+1;
    require(r.push(a,6)==6,"ring write");require(r.pop(b,4)==4,"ring read");require(b[7]==8,"ring values");
    require(r.push(a,6)==6,"ring wrap");require(r.pop(b,8)==8 && b[0]==9 && b[4]==1 && b[15]==12,"ring wrap values");
    uint64_t key=0;require(parseKey("abcdef1234567890",key),"parse key");require(!parseKey("xyz",key),"reject key");
    require(parseKey("abcdef1234567890",key),"parse key");
    uint8_t packet[header]{};pack(packet,Hello,0,key,3);require(valid(packet,sizeof(packet),key)&&!valid(packet,sizeof(packet),key+1),"packet validation");
    Link<true> server; Link<false> phone; Link<false> wrong;
    require(server.start("127.0.0.1",key),"server start (port 5000 must be free)");
    require(wrong.start("127.0.0.1",key+1),"wrong client start");std::this_thread::sleep_for(350ms);
    require(!wrong.connected()&&!server.connected(),"wrong code rejected");wrong.stop();
    require(phone.start("127.0.0.1",key),"phone start");
    for(int i=0;i<100 && !phone.connected();++i)std::this_thread::sleep_for(10ms);
    require(phone.connected()&&server.connected(),"handshake");
    int16_t stereo[960], mono[960], out[960], in[480];
    bool audibleSpeaker=false,audibleMic=false; unsigned micSentBefore=phone.sent();
    for(int frame=0;frame<160;++frame){
        if(frame==30)server.setReceiveActive(true);
        for(int j=0;j<480;++j){auto v=static_cast<int16_t>(7000*std::sin(6.283185307179586*440*(frame*480+j)/48000.0));stereo[2*j]=v;stereo[2*j+1]=v/2;mono[j]=v;}
        server.capture(stereo,480);phone.capture(mono,480);
        phone.render(out,480);if(frame>=30)server.render(in,480);
        if(frame==29)require(phone.sent()==micSentBefore,"mic does not transmit before host capture");
        for(auto x:out)if(std::abs(static_cast<int>(x))>200)audibleSpeaker=true;
        if(frame>=30)for(auto x:in)if(std::abs(static_cast<int>(x))>200)audibleMic=true;
        std::this_thread::sleep_for(10ms);
    }
    require(audibleSpeaker&&audibleMic,"decoded audio both ways");
    require(server.sent()>50&&phone.sent()>20,"packet counts");
    server.setReceiveActive(false);std::this_thread::sleep_for(400ms);auto count=phone.sent();
    for(int i=0;i<30;++i){phone.capture(mono,480);std::this_thread::sleep_for(10ms);}
    require(phone.sent()==count,"mic stops after host release");
    std::cout<<"PASS: ring, packet validation, wrong code, handshake, both Opus audio directions, mic demand control.\n";
    phone.stop();std::this_thread::sleep_for(3700ms);require(!server.connected(),"peer timeout");
    require(phone.start("127.0.0.1",key,1),"speaker-only reconnect");
    for(int i=0;i<100 && !phone.connected();++i)std::this_thread::sleep_for(10ms);
    require(phone.connected()&&server.connected(),"reconnection");
    std::cout<<"PASS: timeout and reconnection.\n";
}

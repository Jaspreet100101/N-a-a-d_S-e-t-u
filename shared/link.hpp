#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <memory>
#include <string>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <opus.h>

namespace naad::net {
// Single producer / single consumer. Positions are never reset by the other thread.
// All sizes are PCM frames, not bytes. Supports unaligned PipeWire buffers.
template<unsigned Channels, unsigned Capacity=8192> class Ring {
    static_assert((Capacity & (Capacity-1)) == 0);
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    alignas(64) std::atomic<uint32_t> r_{0};
    alignas(64) std::atomic<uint32_t> w_{0};
    std::array<int16_t, Capacity*Channels> data_{};
public:
    unsigned available() const { return w_.load(std::memory_order_acquire)-r_.load(std::memory_order_acquire); }
    unsigned push(const void* src, unsigned frames) {
        auto w=w_.load(std::memory_order_relaxed), r=r_.load(std::memory_order_acquire);
        frames=std::min(frames, Capacity-(w-r));
        auto first=std::min(frames, Capacity-(w&(Capacity-1)));
        auto* p=static_cast<const unsigned char*>(src);
        constexpr auto stride=Channels*sizeof(int16_t);
        std::memcpy(data_.data()+(w&(Capacity-1))*Channels,p,first*stride);
        std::memcpy(data_.data(),p+first*stride,(frames-first)*stride);
        w_.store(w+frames,std::memory_order_release); return frames;
    }
    unsigned pop(void* dst,unsigned frames) {
        auto r=r_.load(std::memory_order_relaxed), w=w_.load(std::memory_order_acquire);
        frames=std::min(frames,w-r);
        auto first=std::min(frames,Capacity-(r&(Capacity-1)));
        auto* p=static_cast<unsigned char*>(dst);
        constexpr auto stride=Channels*sizeof(int16_t);
        std::memcpy(p,data_.data()+(r&(Capacity-1))*Channels,first*stride);
        std::memcpy(p+first*stride,data_.data(),(frames-first)*stride);
        r_.store(r+frames,std::memory_order_release); return frames;
    }
    void trim(unsigned keep) { // consumer only
        auto r=r_.load(std::memory_order_relaxed), w=w_.load(std::memory_order_acquire);
        if (w-r>keep) r_.store(w-keep,std::memory_order_release);
    }
};
inline constexpr uint16_t port=5000;
inline constexpr size_t header=16, maxPayload=1100;
enum Type : uint8_t { Hello=1, Ack=2, Speaker=3, Mic=4 };
inline void pack(uint8_t* p,Type type,uint16_t seq,uint64_t key,uint8_t flags=0) {
    p[0]='N';p[1]='S';p[2]='3';p[3]=1;p[4]=type;p[5]=flags;p[6]=seq>>8;p[7]=seq&255;
    for(int i=0;i<8;++i) p[8+i]=static_cast<uint8_t>(key>>(56-8*i));
}
inline bool valid(const uint8_t* p,size_t n,uint64_t key) {
    if(n<header||n>header+maxPayload||p[0]!='N'||p[1]!='S'||p[2]!='3'||p[3]!=1||p[5]>3) return false;
    uint64_t k=0;for(int i=0;i<8;++i) k=(k<<8)|p[8+i];return k==key;
}
inline bool parseKey(const std::string& s,uint64_t& k) {
    if(s.size()!=16) return false;
    k=0;for(char c:s){unsigned n;if(c>='0'&&c<='9')n=c-'0';else if(c>='a'&&c<='f')n=c-'a'+10;else if(c>='A'&&c<='F')n=c-'A'+10;else return false;k=(k<<4)|n;}return k!=0;
}
inline bool same(const sockaddr_in& a,const sockaddr_in& b) {return a.sin_addr.s_addr==b.sin_addr.s_addr && a.sin_port==b.sin_port;}

// Server=Arch: sends stereo, receives mono. Client=Android: inverse.
template<bool Server> class Link {
    static constexpr unsigned TX=Server?2:1, RX=Server?1:2;
    static constexpr unsigned txFrame=Server?480:960, rxFrame=Server?960:480;
    using Clock=std::chrono::steady_clock;
    Ring<TX> tx_; Ring<RX, Server ? 8192 : 32768> rx_;
    std::atomic<bool> running_{false}, connected_{false}, receiveActive_{!Server};
    std::atomic<unsigned> remoteMode_{0};
    unsigned localMode_=3;
    std::atomic<uint32_t> sent_{0},received_{0},lost_{0},underrun_{0};
    std::thread worker_; int fd_=-1; uint64_t key_=0;
    sockaddr_in peer_{};
    OpusEncoder* enc_=nullptr; OpusDecoder* dec_=nullptr;
    bool primed_=false; // audio output callback only
    std::atomic<uint32_t> epoch_{0};
    uint32_t renderEpoch_=0;
    uint16_t txSeq_=0, expected_=0; bool haveSeq_=false;
    void send(Type type,uint16_t seq,const uint8_t* payload=nullptr,size_t n=0) {
        std::array<uint8_t,header+maxPayload> p{}; pack(p.data(),type,seq,key_,type==Hello?localMode_:(type==Ack?(1u|(receiveActive_.load(std::memory_order_relaxed)?2u:0u)):0u));
        if(n) std::memcpy(p.data()+header,payload,n);
        if(::sendto(fd_,p.data(),header+n,0,reinterpret_cast<const sockaddr*>(&peer_),sizeof(peer_))==static_cast<ssize_t>(header+n) && n) sent_.fetch_add(1,std::memory_order_relaxed);
    }
    void decode(const uint8_t* p,int n) {
        std::array<int16_t,5760*RX> pcm{};
        int frames=opus_decode(dec_,p,n,pcm.data(),rxFrame,0);
        if(frames>0 && receiveActive_.load(std::memory_order_relaxed)) rx_.push(pcm.data(),static_cast<unsigned>(frames));
    }
    void resetSession() {
        connected_.store(false,std::memory_order_release); remoteMode_.store(0,std::memory_order_release); epoch_.fetch_add(1,std::memory_order_release); haveSeq_=false; txSeq_=0;
        tx_.trim(0); opus_encoder_ctl(enc_,OPUS_RESET_STATE); opus_decoder_ctl(dec_,OPUS_RESET_STATE);
    }
    void run() {
        using namespace std::chrono_literals;
        auto last=Clock::now(), nextHello=last;
        std::array<uint8_t,header+maxPayload+1> packet{};
        std::array<int16_t,txFrame*TX> pcm{};
        std::array<uint8_t,maxPayload> encoded{};
        while(running_.load(std::memory_order_acquire)) {
            auto now=Clock::now();
            if(connected() && now-last>3500ms) resetSession();
            if constexpr(!Server) if(now>=nextHello) {send(Hello,0);nextHello=now+250ms;}
            for(unsigned i=0;i<64;++i) {
                sockaddr_in from{};socklen_t len=sizeof(from);
                auto n=::recvfrom(fd_,packet.data(),packet.size(),0,reinterpret_cast<sockaddr*>(&from),&len);
                if(n<0) break;
                if(!valid(packet.data(),static_cast<size_t>(n),key_)) continue;
                auto type=packet[4];
                if constexpr(Server) {
                    if(type==Hello && n==static_cast<ssize_t>(header)) {
                        if(connected()&&!same(peer_,from)) continue;
                        if(!connected()){peer_=from;resetSession();connected_.store(true,std::memory_order_release);}
                        remoteMode_.store(packet[5],std::memory_order_release);last=now;send(Ack,0);continue;
                    }
                } else {
                    if(!same(peer_,from)) continue;
                    if(type==Ack && n==static_cast<ssize_t>(header)) {
                        if(!connected()){resetSession();connected_.store(true,std::memory_order_release);}
                        remoteMode_.store(packet[5],std::memory_order_release);last=now;continue;
                    }
                }
                if(!connected()||!same(peer_,from)||type!=(Server?Mic:Speaker)||n<=static_cast<ssize_t>(header)) continue;
                auto seq=static_cast<uint16_t>((packet[6]<<8)|packet[7]);
                if(haveSeq_) {
                    auto delta=static_cast<uint16_t>(seq-expected_);
                    if(delta>=32768) continue; // late or duplicate
                    if(delta) {
                        lost_.fetch_add(delta,std::memory_order_relaxed);
                        if(delta<=3) for(unsigned j=0;j<delta;++j) decode(nullptr,0);
                        else opus_decoder_ctl(dec_,OPUS_RESET_STATE);
                    }
                }
                expected_=static_cast<uint16_t>(seq+1);haveSeq_=true;
                decode(packet.data()+header,static_cast<int>(n-header));
                received_.fetch_add(1,std::memory_order_relaxed);
            }
            if(connected() && (remoteMode_.load(std::memory_order_acquire)&(Server?1u:2u))) {
                if(tx_.available()>txFrame*6) tx_.trim(txFrame*2);
                for(unsigned i=0;i<4 && tx_.available()>=txFrame;++i) {
                    if(tx_.pop(pcm.data(),txFrame)!=txFrame) break;
                    int n=opus_encode(enc_,pcm.data(),txFrame,encoded.data(),encoded.size());
                    if(n>0) send(Server?Speaker:Mic,txSeq_++,encoded.data(),static_cast<size_t>(n));
                }
            } else tx_.trim(0);
            std::this_thread::sleep_for(2ms);
        }
    }
public:
    Link()=default; Link(const Link&)=delete; Link& operator=(const Link&)=delete;
    ~Link(){stop();}
    // Call start/stop from a control thread, with audio callbacks stopped.
    bool start(const std::string& ip,uint64_t key,unsigned mode=3) {
        stop(); key_=key; localMode_=mode; remoteMode_=0; epoch_=0; renderEpoch_=0;
        if constexpr(!Server) receiveActive_.store((mode&1)!=0);
        tx_.trim(0);rx_.trim(0);primed_=false;
        sent_=0;received_=0;lost_=0;underrun_=0;haveSeq_=false;txSeq_=0;
        int err=0;enc_=opus_encoder_create(48000,TX,Server?OPUS_APPLICATION_AUDIO:OPUS_APPLICATION_VOIP,&err);
        if(!enc_||err!=OPUS_OK){stop();return false;}
        dec_=opus_decoder_create(48000,RX,&err);if(!dec_||err!=OPUS_OK){stop();return false;}
        opus_encoder_ctl(enc_,OPUS_SET_BITRATE(Server?128000:32000));
        opus_encoder_ctl(enc_,OPUS_SET_COMPLEXITY(5));
        opus_encoder_ctl(enc_,OPUS_SET_VBR(1));
        if constexpr(!Server) opus_encoder_ctl(enc_,OPUS_SET_DTX(1));
        fd_=::socket(AF_INET,SOCK_DGRAM,0);if(fd_<0){stop();return false;}
        auto flags=fcntl(fd_,F_GETFL,0);if(flags<0||fcntl(fd_,F_SETFL,flags|O_NONBLOCK)<0){stop();return false;}
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(port);
        if(inet_pton(AF_INET,ip.c_str(),&addr.sin_addr)!=1){stop();return false;}
        if constexpr(Server) {if(::bind(fd_,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0){stop();return false;}}
        else {peer_=addr;}
        running_.store(true,std::memory_order_release);
        try {worker_=std::thread([this]{run();});} catch(...) {stop();return false;}
        return true;
    }
    void stop() {
        running_.store(false,std::memory_order_release);if(worker_.joinable())worker_.join();
        connected_.store(false,std::memory_order_release);
        if(fd_>=0){::close(fd_);fd_=-1;}if(enc_){opus_encoder_destroy(enc_);enc_=nullptr;}if(dec_){opus_decoder_destroy(dec_);dec_=nullptr;}
    }
    bool connected() const {return connected_.load(std::memory_order_acquire);}
    void setReceiveActive(bool on) {if(receiveActive_.exchange(on,std::memory_order_relaxed)!=on) epoch_.fetch_add(1,std::memory_order_release);}
    void capture(const void* pcm,unsigned frames) {if(connected() && (remoteMode_.load(std::memory_order_acquire)&(Server?1u:2u)))tx_.push(pcm,frames);}
    void render(void* pcm,unsigned frames) {
        std::memset(pcm,0,static_cast<size_t>(frames)*RX*sizeof(int16_t));
        if(!connected()){rx_.trim(0);primed_=false;return;}
        const auto epoch=epoch_.load(std::memory_order_acquire);
        if(epoch!=renderEpoch_){rx_.trim(0);primed_=false;renderEpoch_=epoch;}
        // Keep queue latency bounded; re-prime after starvation. No blocking in callback.
        // Android speaker: conservative receive reserve while diagnosing starvation.
        // 48 frames/ms at 48 kHz. Leave Linux microphone behavior unchanged.
        const auto threshold=std::max<unsigned>(Server ? rxFrame*2 : 5760,frames);
        const auto highWater=std::max<unsigned>(Server ? rxFrame*6 : 14400,frames*3);
        if(rx_.available()>highWater)rx_.trim(Server ? threshold : std::max<unsigned>(11520,threshold));
        if(!primed_) {if(rx_.available()<threshold)return;primed_=true;}
        if(rx_.pop(pcm,frames)<frames){primed_=false;underrun_.fetch_add(1,std::memory_order_relaxed);}
    }
    uint32_t sent() const{return sent_.load(std::memory_order_relaxed);} uint32_t received() const{return received_.load(std::memory_order_relaxed);}
    uint32_t lost() const{return lost_.load(std::memory_order_relaxed);} uint32_t underruns() const{return underrun_.load(std::memory_order_relaxed);}
};
}

#pragma once
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <cassert>
static struct {
  uint32_t localIP(){return 0x0a000001;}
  uint32_t subnetMask(){return 0xffffff00;}
} WiFi;
static bool localPeer=true;
struct WiFiClient {
  int fd=-1;
  uint32_t localIP(){return WiFi.localIP();}
  uint32_t remoteIP(){return localPeer?0x0a000002:0xc0000202;}
  operator bool()const{return fd>=0;}
  bool connected(){
    if(fd<0)return false;
    char c;
    return recv(fd,&c,1,MSG_PEEK|MSG_DONTWAIT)!=0;
  }
  void stop(){if(fd>=0)close(fd);fd=-1;}
  int available(){int count=0;return ioctl(fd,FIONREAD,&count)==0?count:0;}
  int read(){uint8_t c;return recv(fd,&c,1,0)==1?int(c):-1;}
  size_t write(uint8_t *data,size_t n){return send(fd,data,n,MSG_NOSIGNAL);}
};
struct WiFiServer {
  int fd=-1;
  sockaddr_in addr{};
  explicit WiFiServer(int port){assert(port==502);}
  operator bool()const{return fd>=0;}
  void begin(){
    fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK,0);assert(fd>=0);
    addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=0;
    assert(bind(fd,(sockaddr*)&addr,sizeof addr)==0);
    socklen_t n=sizeof addr;assert(!getsockname(fd,(sockaddr*)&addr,&n));
    assert(listen(fd,1)==0);
  }
  void end(){if(fd>=0)close(fd);fd=-1;}
  WiFiClient accept(){return {::accept(fd,nullptr,nullptr)};}
  WiFiClient available(){return accept();}
  int connectPeer(){
    int peer=socket(AF_INET,SOCK_STREAM,0);assert(peer>=0);
    timeval limit{1,0};setsockopt(peer,SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof limit);
    assert(::connect(peer,(sockaddr*)&addr,sizeof addr)==0);return peer;
  }
};
